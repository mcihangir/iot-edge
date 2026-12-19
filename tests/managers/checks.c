/* SPDX-License-Identifier: Apache-2.0 */
#include "host.h"
#include "connectivity/cellular/at_client.c"
#include "connectivity/cellular/modem_manager.c"
#undef started
#define started network_started
#include "network/network_manager.c"
#undef started

static uint32_t session_generation;
static bool reload_config;
static int changed;
#define CONFIG_APP_CONFIG_RUNTIME 1
static bool test_wait(enum config_id id, int64_t timeout)
{
    if (changed == (int)id) {
        return true;
    }
    now_ms += timeout;
    return false;
}
#define config_wait_changed(id,t) test_wait(id,t)
#include "service_session.h"
#include "guards.inc"

static const char *rx;
static int context_reads;
static const char *context_reply =
    "+CGCONTRDP: 1,5,internet,\"10.217.48.126.255.255.255.252\",\"10.217.48.125\","
    "\"213.74.0.4\",\"213.74.1.4\"\r\nOK\r\n";
static const char *pin="+CPIN: READY\r\nOK\r\n";
static const char *registration="+CEREG: 2,5,\"1234\",\"aa\"\r\nOK\r\n";
static bool drop, unplug, online, correct_apn, cancel_start;
static int close_after;
static int calls, edits, stops, auth, manual_lines;

static int modem_pipe_transmit(struct modem_pipe *p,const uint8_t *b,size_t n)
{
    char cmd[192];
    assert(p == &port && n <= sizeof(cmd) && b[n-1]=='\r');
    memcpy(cmd,b,n);
    cmd[n-1]=0;
    rx="OK\r\n";
    if (drop) {
        rx="";
        return n;
    }
    if (!strcmp(cmd,"AT+CPIN?")) {
        rx=pin;
    } else if (!strcmp(cmd,"AT+CEREG?")) {
        rx=registration;
    } else if (!strcmp(cmd,"AT+CGREG?")) {
        rx="+CGREG: 0,2\r\nOK\r\n";
    } else if (!strcmp(cmd,"AT+CGCONTRDP=1")) {
        assert(online);
        ++context_reads;
        rx=context_reply;
    } else if (!strcmp(cmd,"AT+CGDCONT?")) {
        rx=correct_apn ? "+CGDCONT: 1,\"IPV4V6\",\"internet\",\"\",0,0\r\n+CGDCONT: 2,\"IP\",\"ims\"\r\nOK\r\n"
                       : "+CGDCONT: 1,\"IP\",\"wrong\"\r\nOK\r\n";
    } else if (!strcmp(cmd,"AT+CGDCONT=1,\"IP\",\"internet\"")) {
        assert(!online);
        edits++;
        correct_apn=true;
    } else if (!strcmp(cmd,"AT#PDPAUTH?")) {
        rx=auth ? "#PDPAUTH: 1,2,\"demo\"\r\nOK\r\n" : "#PDPAUTH: 1,0,\"\"\r\nOK\r\n";
    } else if (!strcmp(cmd,"AT#PDPAUTH=1,2,\"demo\",\"test\"")) {
        assert(!online);
        ++auth;
    } else if (!strcmp(cmd,"AT#ECM?")) {
        if (cancel_start) {
            modem_manager_refresh();
        }
        rx=online ? "#ECM: 0,1\r\nOK\r\n" : "#ECM: 0,0\r\nOK\r\n";
    } else if (!strcmp(cmd,"AT#ECMD=0")) {
        ++stops;
        online=false;
    } else if (!strcmp(cmd,"AT#ECM=1,0")) {
        assert(correct_apn && !online && atomic_get(&state)==STARTING);
        ++calls;
        online=true;
    } else {
        assert(!strcmp(cmd,"AT") || !strcmp(cmd,"ATE0") || !strcmp(cmd,"AT+CMEE=1"));
    }
    if (*rx) {
        pipe_event_handler(p,MODEM_PIPE_EVENT_RECEIVE_READY,NULL);
    }
    return n;
}

static int modem_pipe_receive(struct modem_pipe *p,uint8_t *b,size_t n)
{
    if (unplug || (close_after && !--close_after)) {
        pipe_event_handler(p,MODEM_PIPE_EVENT_CLOSED,NULL);
        return 0;
    }
    size_t count=MIN(strlen(rx),MIN(n,3U));
    memcpy(b,rx,count);
    rx+=count;
    return count;
}

static void raw(const uint8_t *b,size_t n,void *user)
{
    (void)user;
    if (n==2 && !memcmp(b,"OK",2)) {
        ++manual_lines;
    }
}

static void bind_ip(struct net_if *iface,uint32_t ip)
{
    iface->ip.s_addr=ip;
    iface->config.dhcpv4.state=NET_DHCPV4_BOUND;
    option_data[0]=1234;
    capture_dns(&dns_callback,4,NET_DHCPV4_MSG_TYPE_ACK,iface);
    network_event_handler(&dhcp_cb,NET_EVENT_IPV4_DHCP_BOUND,iface);
    scan(NULL);
}

int main(void)
{
    at_client_attach(&port);
    pipe_event_handler(&port,MODEM_PIPE_EVENT_OPENED,NULL);
    profile=(struct cellular_config){.enabled=true,.priority=3,.apn="internet",.authentication="none"};
    drop=true;
    assert(reconcile()<0 && resync && !calls);
    drop=resync=false;
    pin="+CME ERROR: 10\r\n";
    assert(reconcile()<0 && state==SIM_ABSENT && !calls);
    pin="+CPIN: SIM PIN\r\nOK\r\n";
    assert(reconcile()<0 && state==SIM_LOCKED && !calls);
    pin="+CPIN: READY\r\nOK\r\n";
    registration="+CEREG: 0,2\r\nOK\r\n";
    assert(reconcile()<0 && state==REGISTERING && !calls);
    registration="+CEREG: 2,5,\"1234\",\"aa\"\r\nOK\r\n";
    cancel_start=true;
    assert(reconcile()<0 && !calls);
    cancel_start=false;
    snapshot=revision;
    assert(!reconcile() && state==ACTIVE && calls==1 && edits==1);
    assert(!reconcile() && calls==1 && !stops && edits==1);
    assert(context_reads==1);
    assert(!dns_ipv4("300.2.1.4") && !dns_ipv4("10.2.3") && !dns_ipv4("::1"));
    assert(!dns_ipv4("0.0.0.0") && !dns_ipv4("224.0.0.1") && !dns_ipv4("1.2.3.4x"));
    strcpy(profile.authentication,"chap");
    assert(reconcile()<0 && state==PROFILE_ERROR);
    strcpy(profile.username,"demo");
    strcpy(profile.password,"test");
    assert(!reconcile() && calls==2 && stops==1 && auth==1);
    assert(!reconcile() && calls==2 && auth==1);
    assert(!modem_manager_send_at("AT",raw,NULL));
    assert(modem_manager_send_at("AT",raw,NULL)==-EBUSY);
    assert(!exchange(manual.command,500,&manual) && manual_lines==1);
    pending=false;
    assert(!query("AT") && manual_lines==1);
    puts("PASS fragmented AT, timeout, SIM, registration, APN, CHAP, ECM reuse and manual ownership");

    settings.ethernet=(struct network_interface_config){true,1};
    settings.cellular=profile;
    ecm.up=true;
    registration_error=-ENOMEM;
    assert(!network_manager_init() && !network_started && !registrations);
    for (int retry=0; retry<3; ++retry) {
        network_work=-1;
        scan(NULL);
        assert(!registrations && !network_started && network_work==30000);
        assert(network_manager_get_state()==NETWORK_STATE_DISCONNECTED && !links[CELL].owned);
        network_manager_refresh();
        assert(network_work==30000);
        now_ms+=network_work;
    }
    registration_error=0;
    scan(NULL);
    assert(network_started && registrations==2);
    assert(!network_manager_init() && registrations==2);
    puts("PASS three deferred retries, automatic recovery and single registration");
    assert(route==&ecm && network_manager_get_state()==NETWORK_STATE_CONNECTING);
    bind_ip(&ecm,20);
    assert(resolver==4 && network_manager_get_state()==NETWORK_STATE_READY);
    network_work=-1;
    scan(NULL);
    assert(network_work==HEALTH_CHECK_MS);
    lock_busy=1;
    scan(NULL);
    assert(network_work==1000 && resolver==4 && bound_source==DNS_SOURCE_MANUAL);
    lock_busy=0;
    config_busy=1;
    scan(NULL);
    assert(network_work==1000 && selected==&links[CELL]);
    config_busy=0;
    puts("PASS periodic reconciliation and nonblocking config retry");
    const uint8_t expected[]={213,74,0,4,213,74,1,4};
    assert(bound_source==DNS_SOURCE_MANUAL && !memcmp(applied,expected,sizeof(expected)));
    assert(context_reads==2);
    session_generation=network_manager_generation();
    assert(session_valid() && !client_check());
    changed=CONFIG_MQTT_CLIENT;
    assert(!session_valid() && reload_config && !client_check());
    changed=CONFIG_TCP_CLIENT;
    reload_config=false;
    assert(session_valid() && client_check()==-ECANCELED);
    changed=0;
    lan.up=true;
    scan(NULL);
    assert(route==&ecm && resolver==4 && links[WIRED].owned);
    now_ms+=LEASE_MS;
    scan(NULL);
    assert(route==&ecm && resolver==4 && !links[WIRED].owned);
    now_ms+=RETRY_MS;
    scan(NULL);
    assert(links[WIRED].owned);
    bind_ip(&lan,10);
    assert(route==&ecm && generation==0 && !links[WIRED].owned && session_valid());
    now_ms+=RETRY_MS;
    scan(NULL);
    lan.gw.s_addr=1;
    lan.ip.s_addr=10;
    lan.config.dhcpv4.state=NET_DHCPV4_BOUND;
    scan(NULL);
    assert(route==&ecm && generation==0 && !links[WIRED].owned && session_valid());
    now_ms+=RETRY_MS;
    scan(NULL);
    assert(network_manager_route_acquire()==0);
    assert(network_manager_route_acquire()==0);
    bind_ip(&lan,10);
    assert(retiring==&links[CELL] && !selected && route==&ecm && resolver==4);
    assert(links[CELL].owned && network_manager_get_state()==NETWORK_STATE_DISCONNECTED);
    network_manager_route_release();
    scan(NULL);
    assert(route==&ecm && links[CELL].owned && generation==1);
    network_manager_route_release();
    scan(NULL);
    assert(!retiring && !route_pins);
    puts("PASS missing gateway/DNS and ordered client shutdown before lease release");
    assert(!session_valid() && client_check()==-ENETDOWN);
    session_generation=network_manager_generation();
    int32_t delay=0;
    for (int i=0; i<5; ++i) {
        int64_t start=now_ms;
        service_retry(CONFIG_TCP_CLIENT,session_generation,5000,&delay);
        assert(now_ms-start==MIN(5000<<i,60000));
    }
    delay=0;
    assert(service_delay(3600000,&delay)==3600000 && delay==3600000);
    changed=CONFIG_MQTT_CLIENT;
    service_retry(CONFIG_MQTT_CLIENT,session_generation,5000,&delay);
    assert(delay==0);
    changed=0;
    int64_t before=now_ms;
    service_retry(CONFIG_TCP_CLIENT,session_generation-1,5000,&delay);
    assert(delay==0 && before==now_ms);
    puts("PASS retry cap, long configured interval, config and stale route cancellation");
    puts("PASS MQTT and TCP stale generation and config guards");
    assert(bound_source==DNS_SOURCE_DHCPV4 && applied[0]==1234 && !applied[1]);
    assert(route==&lan && resolver==8 && !links[CELL].owned && generation==1);
    bind_ip(&lan,10);
    assert(generation==1);
    network_event_handler(&iface_cb,NET_EVENT_IF_DOWN,&ecm);
    scan(NULL);
    assert(generation==1);
    lan.up=false;
    network_event_handler(&iface_cb,NET_EVENT_IF_DOWN,&lan);
    scan(NULL);
    assert(generation==2 && route==&ecm && !resolver);
    bind_ip(&ecm,20);
    assert(resolver==4);
    network_event_handler(&iface_cb,NET_EVENT_IF_DOWN,&ecm);
    network_event_handler(&iface_cb,NET_EVENT_IF_UP,&ecm);
    scan(NULL);
    bind_ip(&ecm,20);
    assert(generation==3 && resolver==4);
    settings.cellular.enabled=settings.ethernet.enabled=false;
    scan(NULL);
    assert(!resolver && !selected && !links[CELL].owned && network_manager_get_state()==NETWORK_STATE_DISCONNECTED);
    profile.enabled=false;
    assert(!reconcile() && state==DISABLED && !online);
    unplug=true;
    assert(query("AT")==-ENOTCONN && !at_client_is_ready());
    unplug=false;
    pipe_event_handler(&port,MODEM_PIPE_EVENT_OPENED,NULL);
    settings.cellular.enabled=true;
    close_after=7;
    run_session();
    assert(state==OFFLINE && !pending && !at_client_is_ready());
    pipe_event_handler(&port,MODEM_PIPE_EVENT_OPENED,NULL);
    initialized=false;
    assert(!reconcile() && state==ACTIVE);
    for (int i=0; i<100; ++i) {
        pipe_event_handler(&port,MODEM_PIPE_EVENT_CLOSED,NULL);
        transition(OFFLINE);
        scan(NULL);
        assert(!selected && !resolver);
        pipe_event_handler(&port,MODEM_PIPE_EVENT_OPENED,NULL);
        initialized=false;
        assert(!reconcile());
        scan(NULL);
        bind_ip(&ecm,20);
        assert(selected==&links[CELL] && resolver==4);
    }
    transition(OFFLINE);
    scan(NULL);
    context_reply="";
    assert(!reconcile() && initialized && resync && state==ACTIVE);
    resync=false;
    context_reply="ERROR\r\n";
    assert(!reconcile());
    scan(NULL);
    bind_ip(&ecm,20);
    assert(bound_source==DNS_SOURCE_DHCPV4 && applied[0]==1234 && !applied[1]);
    context_reply="+CGCONTRDP: 2,5,ims,ip,gw,1.1.1.1,2.2.2.2\r\nOK\r\n";
    assert(!reconcile() && !session_dns[0]);
    context_reply="+CGCONTRDP: 1,5,internet,ip,gw,0.0.0.0,10.0.0.9\r\nOK\r\n";
    assert(!reconcile());
    scan(NULL);
    assert(bound_source==DNS_SOURCE_MANUAL && applied[0]==dns_ipv4("10.0.0.9") && !applied[1]);
    transition(OFFLINE);
    scan(NULL);
    context_reply="+CGCONTRDP: 1,5,internet,ip,gw,10.1.2.3,10.1.2.3\r\nOK\r\n";
    assert(!reconcile() && session_dns[0]==dns_ipv4("10.1.2.3") && !session_dns[1]);
    scan(NULL);
    bind_ip(&ecm,20);
    settings.ethernet.enabled=true;
    lan.up=true;
    scan(NULL);
    network_manager_route_acquire();
    bind_ip(&lan,10);
    assert(retiring && route==&ecm);
    lan.up=false;
    network_event_handler(&iface_cb,NET_EVENT_IF_DOWN,&lan);
    scan(NULL);
    assert(!retiring && route==&ecm && selected==&links[CELL] && resolver==4);
    assert(network_manager_get_state()==NETWORK_STATE_READY && links[CELL].owned);
    network_manager_route_release();
    puts("PASS Ethernet removed during a planned switch");
    lan.up=true;
    scan(NULL);
    network_manager_route_acquire();
    bind_ip(&lan,10);
    assert(retiring && route==&ecm);
    now_ms+=CLOSE_TIMEOUT_MS;
    scan(NULL);
    assert(!retiring && route==&lan && !links[CELL].owned);
    lan.up=false;
    network_event_handler(&iface_cb,NET_EVENT_IF_DOWN,&lan);
    scan(NULL);
    assert(!retiring && route==&ecm && !links[WIRED].owned);
    network_manager_route_release();
    /* Repeated promotion and physical fallback must neither leak a client
     * reference nor restart a session for an unchanged lease.
     */
    bind_ip(&ecm,20);
    for (int cycle=0; cycle<100; ++cycle) {
        uint32_t previous=network_manager_generation();
        assert(network_manager_route_acquire()==previous);
        assert(network_manager_route_acquire()==previous);
        lan.up=true;
        scan(NULL);
        assert(selected==&links[CELL] && route==&ecm && resolver==4);
        bind_ip(&lan,10);
        assert(retiring==&links[CELL] && route==&ecm && links[CELL].owned);
        service_prepare_close(-1,previous);
        service_prepare_close(17,network_manager_generation());
        assert(linger_calls==cycle);
        service_prepare_close(17,previous);
        assert(linger_calls==cycle+1);
        network_manager_route_release();
        scan(NULL);
        assert(retiring && route==&ecm && resolver==4);
        network_manager_route_release();
        scan(NULL);
        assert(selected==&links[WIRED] && !route_pins && !retiring);
        assert(resolver==8 && bound_source==DNS_SOURCE_DHCPV4 && !links[CELL].owned);
        bind_ip(&lan,10);
        assert(network_manager_generation()==previous+1);
        lan.up=false;
        network_event_handler(&iface_cb,NET_EVENT_IF_DOWN,&lan);
        scan(NULL);
        assert(!selected && resolver==0 && route==&ecm);
        bind_ip(&ecm,20);
        assert(network_manager_generation()==previous+2 && selected==&links[CELL]);
        assert(resolver==4 && bound_source==DNS_SOURCE_MANUAL);
    }
    scan(NULL);
    assert(network_work==HEALTH_CHECK_MS);
    ecm.up=false; /* Intentionally omit the IF_DOWN event. */
    now_ms+=network_work;
    scan(NULL);
    assert(!selected && network_manager_get_state()==NETWORK_STATE_DISCONNECTED);
    puts("PASS missed IF_DOWN recovered by scheduled reconciliation");
    puts("PASS 100 ECM to Ethernet to ECM cycles with overlapping anonymous pins");
    puts("PASS bounded handover and immediate physical loss");
    puts("PASS dynamic CID1 DNS, source removal, fallback, late secondary and deduplication");
    puts("PASS config revision cancellation, mid-command close and 100 simulated session cycles");
    puts("PASS DHCP timeout, priority, failback, DNS rebinding, same-IP reconnect, disabled links and USB loss");
}
