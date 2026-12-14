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
#include <zephyr/net/dhcpv4.h>
#include <zephyr/net/net_mgmt.h>
#include <zephyr/net/net_event.h>
#include <zephyr/sys/atomic.h>
#include <errno.h>
#include <zephyr/logging/log.h>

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

/**
 * @brief Handle registered network management events.
 *
 * @param cb Pointer to the registered callback instance.
 * @param mgmt_event Network management event identifier.
 * @param iface Pointer to the interface associated with the event.
 */
static void network_event_handler(
    struct net_mgmt_event_callback *cb,
    uint64_t mgmt_event,
    struct net_if *iface)
{
    ARG_UNUSED(cb);

    if (iface != net_if_get_default()) {
        return;
    }

    switch (mgmt_event) {

    case NET_EVENT_IPV4_DHCP_BOUND:
        LOG_INF("DHCP bound");
        network_print_info(iface);

        if (net_if_is_up(iface)) {
            network_set_state(NETWORK_STATE_READY);
        }
        break;

    case NET_EVENT_IF_UP:
        LOG_INF("Interface %d UP", net_if_get_by_iface(iface));

        network_set_state(NETWORK_STATE_CONNECTING);
        break;

    case NET_EVENT_IF_DOWN:
        LOG_INF("Interface %d DOWN", net_if_get_by_iface(iface));

        network_set_state(NETWORK_STATE_DISCONNECTED);

        net_if_ipv4_nbr_flush(iface);

        LOG_INF("Interface %d ARP cache cleared", net_if_get_by_iface(iface));
        break;

    default:
        break;
    }
}

/**
 * @brief Initialize the network manager.
 *
 * @details Retrieves the default network interface, registers
 *          network event callbacks and starts the DHCPv4 client.
 *
 * @return 0 on successful initialization.
 * @return -ENODEV if no default network interface is available.
 */
int network_manager_init(void)
{
    struct net_if *iface;

    /* Retrieve the default network interface */
    iface = net_if_get_default();

    if (iface == NULL) {
        LOG_ERR("No network interface found");
        return -ENODEV;
    }

    /* Initialize network event callback */
    net_mgmt_init_event_callback(
        &dhcp_cb,
        network_event_handler,
        NET_EVENT_IPV4_DHCP_BOUND
    );
    /* Register network event callback */
    net_mgmt_add_event_callback(&dhcp_cb);

    /* Initialize interface event callback */
    net_mgmt_init_event_callback(
        &iface_cb,
        network_event_handler,
        NET_EVENT_IF_UP |
        NET_EVENT_IF_DOWN
    );
    /* Register interface event callback */
    net_mgmt_add_event_callback(&iface_cb);

    /* Start asynchronous DHCPv4 address acquisition */
    LOG_INF("Starting DHCPv4 client");
    net_dhcpv4_start(iface);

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