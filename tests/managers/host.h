/* SPDX-License-Identifier: Apache-2.0 */
/* Single-thread test doubles. No Zephyr scheduling, USB or sockets. */
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <assert.h>
#include <stdio.h>
#include <errno.h>
#include "config_types.h"
typedef int atomic_t, atomic_val_t, k_spinlock_key_t;
typedef int64_t k_timeout_t;
static int64_t now_ms;
static struct network_config settings;
static int config_get(enum config_id id, void *out, size_t n)
{
    assert(id == CONFIG_NETWORK_POLICY && n == sizeof(settings));
    memcpy(out, &settings, n);
    return 0;
}
#define CONFIG_APP_NETWORKING 1
#define CONFIG_APP_MODEM_MANAGER 1
#define CONFIG_USBH_CDC_ECM_CLASS 1
#define CONFIG_USBH_CDC_ECM_ETH_DRV_NAME "usbh_cdc_ecm_eth"
#define ARG_UNUSED(x) ((void)(x))
#define LOG_MODULE_REGISTER(...)
#define LOG_INF(...) do { if (0) printf(__VA_ARGS__); } while (0)
#define LOG_WRN LOG_INF
#define LOG_ERR LOG_INF
#define BIT(n) (1U<<(n))
#define MIN(x,y) ((x)<(y)?(x):(y))
#define MAX(x,y) ((x)>(y)?(x):(y))
#define ATOMIC_INIT(n) (n)
#define atomic_get(p) (*(p))
static int config_busy;
int config_try_get(enum config_id id, void *out, size_t n) { return config_busy ? -EAGAIN : config_get(id,out,n); }
#define atomic_dec(p) ((*(p))--)
#define atomic_inc(p) ((void)++*(p))
#define atomic_and(p,n) ((void)(*(p)&=(n)))
#define atomic_or(p,n) ((void)(*(p)|=(n)))
static int atomic_set(int *p,int v){int old=*p; *p=v; return old;}
#define atomic_clear(p) atomic_set(p,0)
#define atomic_cas(p,x,y) (*(p)==(x)?(*(p)=(y),1):0)
#define K_MSEC(n) (n)
#define K_SECONDS(n) ((n)*1000)
#define K_FOREVER -1
#define K_NO_WAIT 0
#define k_uptime_get() now_ms
#define k_sleep(n) (now_ms+=(n))
#define K_MUTEX_DEFINE(n) int n
#define K_EVENT_DEFINE(n) unsigned n
#define K_SEM_DEFINE(n,a,b) int n
#define k_mutex_unlock(p) ((void)(p))
static int lock_busy;
static int k_mutex_lock(int *p,int t){(void)p;return t==K_NO_WAIT && lock_busy ? -EBUSY : 0;}
#define k_event_wait(p,b,c,t) ((void)(t),*(p)&(b))
#define k_event_clear(p,b) (*(p)&=~(b))
#define k_event_wait_safe k_event_wait
#define k_event_set(p,b) (*(p)=(b))
#define k_event_post(p,b) (*(p)|=(b))
#define k_sem_give(p) (*(p)=1)
#define k_sem_take(p,t) do {if(!*(p))now_ms+=(t);*(p)=0;}while(0)
struct k_spinlock {int v;};
#define k_spin_lock(p) ((void)(p),0)
#define k_spin_unlock(p,k) ((void)(p),(void)(k))
struct k_thread {int v;};
#define K_THREAD_STACK_DEFINE(n,s) char n[s]
#define k_thread_create(t,s,l,f,...) ((void)(t),(void)(s),(void)(f))
#define k_thread_name_set(t,n) 0
struct device {const char *name;};
static struct device onboard={"stm32"}, usb={"usbh_cdc_ecm_eth0"};
#define DEVICE_DT_GET(n) (&onboard)
#define device_get_binding(n) (&usb)
#define device_is_ready(d) ((d)!=NULL)
#define USBH_CONTROLLER_DEFINE(n,d) static struct {const struct device *dev;} n={d}
#define usbh_init(p) ((void)(p),0)
#define usbh_enable(p) ((void)(p),0)
struct modem_backend_uart {int v;};
struct modem_backend_uart_config {
    const struct device *uart;
    uint8_t *receive_buf,*transmit_buf;
    size_t receive_buf_size,transmit_buf_size;
};
struct modem_pipe {int v;};
enum modem_pipe_event {MODEM_PIPE_EVENT_OPENED, MODEM_PIPE_EVENT_RECEIVE_READY, MODEM_PIPE_EVENT_CLOSED};
static struct modem_pipe port;
#define modem_backend_uart_init(b,c) ((void)(b),(void)(c),&port)
#define modem_pipe_attach(p,f,u) ((void)(p),(void)(f))
#define modem_pipe_open_async(p) ((void)(p),0)
int usbh_vs_wait_ready(const struct device *d){(void)d;return 0;}
static int modem_pipe_transmit(struct modem_pipe *,const uint8_t *,size_t);
static int modem_pipe_receive(struct modem_pipe *,uint8_t *,size_t);
struct k_work {int v;};
#define K_WORK_DELAYABLE_DEFINE(n,f) int n
#define k_work_reschedule(p,t) (*(p)=(t))
#define k_work_schedule(p,t) (*(p)=(t))
#define NET_IPV4_ADDR_LEN 16
#define NET_ADDR_PREFERRED 0
#define AF_INET 2
#define NET_AF_INET 2
#define ZSOCK_SOL_SOCKET 1
#define ZSOCK_SO_LINGER 13
struct net_linger { int l_onoff, l_linger; };
static int linger_calls;
static int zsock_setsockopt(int fd, int level, int key, const void *p, size_t n)
{
    const struct net_linger *o = p;
    assert(fd==17 && level==ZSOCK_SOL_SOCKET && key==ZSOCK_SO_LINGER);
    assert(n==sizeof(*o) && o->l_onoff==1 && o->l_linger==0);
    ++linger_calls;
    return 0;
}
struct net_in_addr {uint32_t s_addr;};
#define in_addr net_in_addr
struct net_sockaddr_in {int sin_family;struct net_in_addr sin_addr;};
struct net_sockaddr {int family;};
enum net_dhcpv4_state {NET_DHCPV4_DISABLED, NET_DHCPV4_SELECTING, NET_DHCPV4_BOUND, NET_DHCPV4_RENEWING, NET_DHCPV4_REBINDING};
struct net_if {
    struct device *dev;
    int id;
    bool up;
    struct net_in_addr ip;
    struct net_in_addr gw;
    struct {struct {enum net_dhcpv4_state state;} dhcpv4;} config;
};
static struct net_if lan={.dev=&onboard,.id=8},ecm={.dev=&usb,.id=4};
static struct net_if *route=&lan;
#define net_if_get_device(p) ((p)->dev)
#define net_if_is_up(p) ((p)->up)
#define net_if_get_default() route
#define net_if_set_default(p) (route=(p))
#define net_if_get_by_iface(p) ((p)->id)
#define net_if_ipv4_get_global_addr(p,t) ((p)->ip.s_addr?&(p)->ip:NULL)
#define net_if_ipv4_get_gw(p) ((p)->gw)
#define net_if_ipv4_get_netmask_by_addr(p,a) (*(a))
#define net_addr_ntop(f,a,s,n) ((void)(a),strcpy(s,"test"))
#define net_if_ipv4_nbr_flush(p) ((void)(p))
#define net_if_foreach(f,p) do{f(&ecm,p);f(&lan,p);}while(0)
struct net_mgmt_event_callback {int v;};
struct net_dhcpv4_option_callback {int v;};
enum net_dhcpv4_msg_type {NET_DHCPV4_MSG_TYPE_ACK=5};
enum {NET_EVENT_IF_DOWN=1,NET_EVENT_IF_UP=2,NET_EVENT_IPV4_ADDR_DEL=4,
      NET_EVENT_IPV4_ADDR_ADD=8,NET_EVENT_IPV4_DHCP_BOUND=16};
#define net_mgmt_init_event_callback(p,f,m) ((void)(p),(void)(f),(void)(m))
static int registrations, registration_error;
#define net_mgmt_add_event_callback(p) ((void)(p), ++registrations)
#define net_dhcpv4_init_option_callback(p,f,...) ((void)(p),(void)(f))
#define net_dhcpv4_add_option_callback(p) registration_error
#define net_dhcpv4_start(p) do {assert(route==(p)||route->ip.s_addr);(p)->config.dhcpv4.state=NET_DHCPV4_SELECTING;}while(0)
#define net_dhcpv4_stop(p) do {(p)->config.dhcpv4.state=NET_DHCPV4_DISABLED;(p)->ip.s_addr=0;}while(0)
enum dns_server_source { DNS_SOURCE_UNKNOWN, DNS_SOURCE_DHCPV4, DNS_SOURCE_MANUAL };
static enum dns_server_source bound_source;
static int resolver;
#define dns_resolve_remove_source(c,i,s) (assert((i)==resolver && (s)==bound_source),resolver=0)
#define dns_resolve_reconfigure_with_interfaces(c,z,a,i,s) ((void)(a),bound_source=(s),resolver=(i)[0],0)
