/**
 * SPDX-License-Identifier: Apache-2.0
 *
 * @file network_manager.c
 * @brief Network interface and connectivity management.
 * @author Mehmet Cihangir
 * @date 2026-11-27
 *
 * @details Manages network initialization, DHCP configuration,
 *          network events and interface information.
 */

#include <zephyr/kernel.h>
#include <zephyr/net/net_if.h>
#include <zephyr/net/net_ip.h>
#include <zephyr/net/socket.h>
#include <zephyr/net/dhcpv4.h>
#include <zephyr/net/net_mgmt.h>
#include <zephyr/net/net_event.h>
#include <zephyr/sys/atomic.h>
#include <errno.h>
#include <zephyr/logging/log.h>

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/net/dns_resolve.h>
#include <string.h>
#include "config_manager.h"
#include "modem_manager.h"

#include "network_manager.h"

LOG_MODULE_REGISTER(network_manager, CONFIG_APP_LOG_LEVEL);

/* Network event callback instance */
static struct net_mgmt_event_callback dhcp_cb;
static struct net_mgmt_event_callback iface_cb;

/* Current network connectivity state */
static atomic_t current_state = ATOMIC_INIT(NETWORK_STATE_DISCONNECTED);

/* Network readiness event bit */
#define NETWORK_READY_BIT BIT(0)
/* Network event synchronization object */
K_EVENT_DEFINE(network_events);

/**
 * @brief Print IPv4 configuration of a network interface.
 *
 * @param iface Pointer to the network interface.
 */
static void network_print_info(struct net_if *iface)
{
    struct in_addr *ip_addr;
    struct in_addr netmask;
    struct in_addr gateway;

    char ip_str[NET_IPV4_ADDR_LEN];
    char mask_str[NET_IPV4_ADDR_LEN];
    char gw_str[NET_IPV4_ADDR_LEN];

    ip_addr = net_if_ipv4_get_global_addr(iface, NET_ADDR_PREFERRED);

    if (ip_addr == NULL) {
        LOG_ERR("No IPv4 address available");
        return;
    }

    /* Retrieve subnet mask and default gateway */
    netmask = net_if_ipv4_get_netmask_by_addr(iface, ip_addr);
    gateway = net_if_ipv4_get_gw(iface);

    /* Convert binary IPv4 addresses to printable strings */
    net_addr_ntop(AF_INET, ip_addr, ip_str, sizeof(ip_str));
    net_addr_ntop(AF_INET, &netmask, mask_str, sizeof(mask_str));
    net_addr_ntop(AF_INET, &gateway, gw_str, sizeof(gw_str));

    LOG_INF("Interface index: %d", net_if_get_by_iface(iface));
    LOG_INF("IPv4 address: %s", ip_str);
    LOG_INF("Subnet mask: %s", mask_str);
    LOG_INF("Gateway: %s", gw_str);
}

/**
 * @brief Atomically update the current network state.
 *
 * @param new_state New network connectivity state.
 */
static void network_set_state(enum network_state new_state)
{
    enum network_state old_state;

    old_state = (enum network_state)atomic_set(&current_state, new_state);

    if (old_state == new_state) {
        return;
    }

    switch (new_state) {

    case NETWORK_STATE_DISCONNECTED:
        k_event_clear(&network_events, NETWORK_READY_BIT);
        LOG_INF("State: DISCONNECTED");
        break;

    case NETWORK_STATE_CONNECTING:
        k_event_clear(&network_events, NETWORK_READY_BIT);
        LOG_INF("State: CONNECTING");
        break;

    case NETWORK_STATE_READY:
        k_event_post(&network_events, NETWORK_READY_BIT);
        LOG_INF("State: READY");
        break;

    default:
        break;
    }

}

#define CLOSE_TIMEOUT_MS 2000
#define LEASE_MS 25000
#define RETRY_MS 30000
#define DNS_COUNT 2

enum adapter_id { WIRED, CELL, ADAPTERS };

struct adapter {
    struct net_if *iface;
    bool owned;
    bool eligible;
    int priority;
    int64_t deadline;
    int64_t retry;
    atomic_t lost;
    atomic_t dns[DNS_COUNT];
};

static struct adapter links[ADAPTERS];
static struct adapter *selected;
static struct adapter *retiring;
static int64_t close_deadline;
static atomic_t active_clients;
static uint32_t selected_ip;
static atomic_t generation;
static atomic_t started;
static struct net_dhcpv4_option_callback dns_callback;
static uint32_t option_data[DNS_COUNT];
static uint32_t applied[DNS_COUNT];
static bool dns_dirty;
static int dns_iface;
static enum dns_server_source applied_source;
static void scan(struct k_work *work);
K_WORK_DELAYABLE_DEFINE(network_work, scan);
K_EVENT_DEFINE(route_changes);

uint32_t network_manager_generation(void)
{
    return (uint32_t)atomic_get(&generation);
}

void network_manager_client_changed(enum config_id client)
{
    if (client == CONFIG_MQTT_CLIENT || client == CONFIG_TCP_CLIENT) {
        k_event_post(&route_changes, BIT(client));
    }
}

uint32_t network_manager_begin_attempt(enum config_id client)
{
    uint32_t current = network_manager_generation();

    /* One consumer per bit. A concurrent loss changes generation, and a
     * concurrent configuration edit also sets the separate config event.
     */
    if (client == CONFIG_TCP_CLIENT || client == CONFIG_MQTT_CLIENT) {
        atomic_or(&active_clients, BIT(client));
        k_event_clear(&route_changes, BIT(client));
    }
    return current;
}

void network_manager_prepare_tcp_close(int fd, uint32_t previous)
{
    if (fd < 0 || previous == network_manager_generation()) {
        return;
    }

    /* A FIN may be retransmitted after DHCP removes the old gateway.
     * Discard queued bytes only for a session invalidated by a route change.
     */
    const struct net_linger option = { .l_onoff = 1, .l_linger = 0 };

    if (zsock_setsockopt(fd, ZSOCK_SOL_SOCKET, ZSOCK_SO_LINGER, &option, sizeof(option)) < 0) {
        LOG_WRN("Stale TCP socket will use normal close (errno %d)", errno);
    }
}

void network_manager_end_attempt(enum config_id client)
{
    if (client == CONFIG_TCP_CLIENT || client == CONFIG_MQTT_CLIENT) {
        atomic_and(&active_clients, ~BIT(client));
        if (network_manager_get_state() == NETWORK_STATE_DISCONNECTED) {
            network_manager_refresh();
        }
    }
}

void network_manager_wait_change(enum config_id client, uint32_t previous, k_timeout_t timeout)
{
    if (previous == network_manager_generation()) {
        k_event_wait_safe(&route_changes, BIT(client), false, timeout);
    } else {
        k_event_clear(&route_changes, BIT(client));
    }
}

void network_manager_refresh(void)
{
    if (atomic_get(&started)) {
        k_work_reschedule(&network_work, K_NO_WAIT);
    }
}

void network_manager_ecm_lost(void)
{
    atomic_or(&links[CELL].lost, 1);
    network_manager_refresh();
}

static struct adapter *lookup(struct net_if *iface)
{
    const struct device *dev = net_if_get_device(iface);

    if (dev == DEVICE_DT_GET(DT_COMPAT_GET_ANY_STATUS_OKAY(st_stm32_ethernet))) {
        return &links[WIRED];
    }
#if defined(CONFIG_USBH_CDC_ECM_CLASS)
    if (dev && !strcmp(dev->name, CONFIG_USBH_CDC_ECM_ETH_DRV_NAME "0")) {
        return &links[CELL];
    }
#endif
    return NULL;
}

static void discover(struct net_if *iface, void *data)
{
    struct adapter *link = lookup(iface);

    ARG_UNUSED(data);
    if (link) {
        link->iface = iface;
    }
}

static void network_event_handler(struct net_mgmt_event_callback *cb, uint64_t event, struct net_if *iface)
{
    ARG_UNUSED(cb);
    struct adapter *link = iface ? lookup(iface) : NULL;

    if (!link) {
        return;
    }
    switch (event) {
    case NET_EVENT_IF_DOWN:
        atomic_set(&link->lost, 1);
        break;
    case NET_EVENT_IPV4_ADDR_DEL:
        atomic_or(&link->lost, 2);
        break;
    case NET_EVENT_IPV4_ADDR_ADD:
    case NET_EVENT_IPV4_DHCP_BOUND:
    case NET_EVENT_IF_UP:
        break;
    default:
        return;
    }
    network_manager_refresh();
}

/** @brief Stage option 6 by interface. A candidate must not replace live DNS. */
static void capture_dns(struct net_dhcpv4_option_callback *cb, size_t length, enum net_dhcpv4_msg_type type, struct net_if *iface)
{
    struct adapter *link = lookup(iface);

    ARG_UNUSED(cb);
    if (!link || type != NET_DHCPV4_MSG_TYPE_ACK || length % 4) {
        return;
    }
    for (size_t i = 0; i < DNS_COUNT; ++i) {
        atomic_set(&link->dns[i], i < length / 4 ? option_data[i] : 0);
    }
    network_manager_refresh();
}

static void update_dns(struct adapter *link)
{
    uint32_t values[DNS_COUNT] = {0};
    struct net_sockaddr_in address[DNS_COUNT] = {0};
    const struct net_sockaddr *servers[DNS_COUNT + 1] = {0};
    int interfaces[DNS_COUNT] = {0};
    int index = link ? net_if_get_by_iface(link->iface) : 0;
    int ret = 0;
    size_t n = 0;

    enum dns_server_source source = DNS_SOURCE_DHCPV4;

#if defined(CONFIG_APP_MODEM_MANAGER)
    if (link == &links[CELL] && modem_manager_get_dns(values)) {
        source = DNS_SOURCE_MANUAL;
    }
#endif
    for (size_t i = 0; link && i < DNS_COUNT; ++i) {
        if (source == DNS_SOURCE_DHCPV4) {
            values[i] = (uint32_t)atomic_get(&link->dns[i]);
        }
        if (values[i]) {
            address[n].sin_family = NET_AF_INET;
            address[n].sin_addr.s_addr = values[i];
            interfaces[n] = index;
            servers[n] = (const struct net_sockaddr *)&address[n];
            ++n;
        }
    }
    if (!dns_dirty && source == applied_source && index == dns_iface && !memcmp(values, applied, sizeof(values))) {
        return;
    }

    /* Zephyr compares DNS addresses without comparing the interface.
     * Remove the previous binding even for a same-address failover.
     */
    if (dns_iface) {
        ret = dns_resolve_remove_source(dns_resolve_get_default(), dns_iface, applied_source);
        if (!ret) {
            dns_iface = 0;
        }
    }
    if (!ret && n) {
        dns_iface = index;
        applied_source = source;
        ret = dns_resolve_reconfigure_with_interfaces(dns_resolve_get_default(), NULL, servers,
                                                     interfaces, source);
    }
    dns_dirty = ret != 0;
    if (ret) {
        LOG_WRN("DNS configuration failed (%d)", ret);
    } else {
        dns_iface = index;
        applied_source = source;
        memcpy(applied, values, sizeof(values));
        LOG_INF("DNS interface %d: %u server(s) via %s", index, (unsigned int)n,
                !n ? "none" : source == DNS_SOURCE_MANUAL ? "CID1" : "DHCP");
    }
}

static uint32_t address_of(struct adapter *link)
{
    if (!link || !link->eligible) {
        return 0;
    }
    if (link->owned) {
        enum net_dhcpv4_state state = link->iface->config.dhcpv4.state;

        if (state != NET_DHCPV4_BOUND && state != NET_DHCPV4_RENEWING && state != NET_DHCPV4_REBINDING) {
            return 0;
        }
    }
    struct net_in_addr *addr = net_if_ipv4_get_global_addr(link->iface, NET_ADDR_PREFERRED);

    return addr ? addr->s_addr : 0;
}

static void stop_lease(struct adapter *link)
{
    if (link->owned) {
        link->owned = false;
        net_dhcpv4_stop(link->iface);
    }
    link->deadline = 0;
    for (size_t i = 0; i < DNS_COUNT; ++i) {
        atomic_clear(&link->dns[i]);
    }
}

static void invalidate(void)
{
    if (selected) {
        network_set_state(NETWORK_STATE_DISCONNECTED);
        selected = NULL;
        selected_ip = 0;
        atomic_inc(&generation);
        k_event_post(&route_changes, BIT(CONFIG_TCP_CLIENT) | BIT(CONFIG_MQTT_CLIENT));
        dns_dirty = true;
    }
}

static void scan(struct k_work *work)
{
    struct network_config policy;
    struct adapter *best = NULL;
    struct adapter *probe = NULL;
    int64_t now = k_uptime_get();
    int64_t wake = INT64_MAX;

    ARG_UNUSED(work);
    if (config_get(CONFIG_NETWORK_POLICY, &policy, sizeof(policy))) {
        k_work_schedule(&network_work, K_SECONDS(1));
        return;
    }
    links[WIRED].priority = policy.ethernet.priority;
    links[CELL].priority = policy.cellular.priority;
    for (size_t i = 0; i < ADAPTERS; i++) {
        struct adapter *link = &links[i];
        bool allowed = i == WIRED ? policy.ethernet.enabled : policy.cellular.enabled;
        atomic_val_t lost = atomic_set(&link->lost, 0);

#if defined(CONFIG_APP_MODEM_MANAGER)
        if (i == CELL) {
            allowed = allowed && modem_manager_ecm_active();
        }
#endif
        link->eligible = allowed && link->iface && net_if_is_up(link->iface);
        if (selected == link && (lost || !link->eligible || address_of(link) != selected_ip)) {
            invalidate();
        }
        if ((lost & 1) || !link->eligible) {
            stop_lease(link);
            link->retry = 0;
        }
        if (lost && link->iface) {
            net_if_ipv4_nbr_flush(link->iface);
        }
        if (!link->eligible) {
            continue;
        }
        if (address_of(link)) {
            link->deadline = link->retry = 0;
            if (!best || link->priority < best->priority) {
                best = link;
            }
            continue;
        }
        if (link->deadline && now >= link->deadline) {
            LOG_WRN("DHCP timeout on interface %d", net_if_get_by_iface(link->iface));
            stop_lease(link);
            link->retry = now + RETRY_MS;
        }
        if (link->retry > now) {
            wake = MIN(wake, link->retry);
        } else if (!probe || link->priority < probe->priority) {
            probe = link;
        }
    }
    /* A LAN-only DHCP offer must not displace an active cellular route. */
    struct adapter *previous = selected ? selected : retiring;

    if (best == &links[WIRED] && previous == &links[CELL] && address_of(previous)) {
        bool has_dns = atomic_get(&best->dns[0]) || atomic_get(&best->dns[1]);

        if (!net_if_ipv4_get_gw(best->iface).s_addr || !has_dns) {
            if (best->owned) {
                LOG_WRN("Ethernet missing gateway or DNS, keeping cellular");
                stop_lease(best);
                best->retry = now + RETRY_MS;
                wake = MIN(wake, best->retry);
            }
            best = previous;
        }
    }
    if (best && probe && probe->priority >= best->priority) {
        probe = NULL;
    }
    if (selected && best != selected) {
        /* Only a planned change can keep the old route usable during close.
         * A lost link was already invalidated in the eligibility pass.
         */
        retiring = selected;
        close_deadline = now + CLOSE_TIMEOUT_MS;
        invalidate();
    }
    if (retiring) {
        if (best != retiring && address_of(retiring) && atomic_get(&active_clients)) {
            if (now < close_deadline) {
                k_work_schedule(&network_work, K_MSEC(close_deadline - now));
                return;
            }
            LOG_WRN("Route switch proceeding after client close timeout");
        }
        retiring = NULL;
    }
    if (best || probe) {
        struct net_if *target = (best ? best : probe)->iface;

        if (net_if_get_default() != target) {
            net_if_set_default(target);
        }
    }
    for (size_t i = 0; i < ADAPTERS; ++i) {
        struct adapter *link = &links[i];

        if (link != best && link != probe && link->owned) {
            stop_lease(link);
        }
    }
    update_dns(best);
    if (dns_dirty) {
        wake = MIN(wake, now + 5000);
    }
    if (best && !selected) {
        selected_ip = address_of(best);
        if (!selected_ip || atomic_get(&best->lost)) {
            network_manager_refresh();
            return;
        }
        selected = best;
        network_print_info(best->iface);
        LOG_INF("Route generation %u", (unsigned int)network_manager_generation());
        network_set_state(NETWORK_STATE_READY);
    } else if (!best) {
        network_set_state(probe ? NETWORK_STATE_CONNECTING : NETWORK_STATE_DISCONNECTED);
    }
    if (probe) {
        if (!probe->owned && probe->iface->config.dhcpv4.state == NET_DHCPV4_DISABLED) {
            probe->owned = true;
            LOG_INF("Starting DHCP on interface %d", net_if_get_by_iface(probe->iface));
            net_dhcpv4_start(probe->iface);
        }
        if (!probe->deadline) {
            probe->deadline = now + LEASE_MS;
        }
        wake = MIN(wake, probe->deadline);
    }
    if (wake != INT64_MAX) {
        /* Preserve immediate work submitted during DHCP or DNS processing. */
        k_work_schedule(&network_work, K_MSEC(MAX(1, wake - k_uptime_get())));
    }
}

int network_manager_init(void)
{
    net_mgmt_init_event_callback(&dhcp_cb, network_event_handler,
                                 NET_EVENT_IPV4_DHCP_BOUND | NET_EVENT_IPV4_ADDR_ADD | NET_EVENT_IPV4_ADDR_DEL);
    net_mgmt_init_event_callback(&iface_cb, network_event_handler, NET_EVENT_IF_UP | NET_EVENT_IF_DOWN);
    net_mgmt_add_event_callback(&dhcp_cb);
    net_mgmt_add_event_callback(&iface_cb);
    net_dhcpv4_init_option_callback(&dns_callback, capture_dns, 6, option_data, sizeof(option_data));
    int ret = net_dhcpv4_add_option_callback(&dns_callback);

    if (ret < 0) {
        LOG_ERR("DHCP DNS callback registration failed: %d", ret);
        return ret;
    }
    net_if_foreach(discover, NULL);
    atomic_set(&started, 1);
    network_manager_refresh();
    return 0;
}

/**
 * @brief Get the current network connectivity state.
 *
 * @return Current network state.
 */
enum network_state network_manager_get_state(void)
{
    return (enum network_state)atomic_get(&current_state);
}

/**
 * @brief Wait until the network is ready.
 *
 * @param timeout Maximum waiting time.
 *
 * @return 0 if the network is ready.
 * @return -EAGAIN if the waiting time expires.
 */
int network_manager_wait_ready(k_timeout_t timeout)
{
    uint32_t events;

    events = k_event_wait(&network_events,
                          NETWORK_READY_BIT,
                          false,
                          timeout);

    if (events & NETWORK_READY_BIT) {
        return 0;
    }

    return -EAGAIN;
}