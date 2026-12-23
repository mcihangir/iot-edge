/* SPDX-License-Identifier: Apache-2.0 */
/** @file Linux loopback with single-threaded kernel and broker adapters. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <arpa/inet.h>
#include <netinet/tcp.h>
#include <sys/time.h>
#include <setjmp.h>
typedef int k_timeout_t;
typedef int atomic_t;
#define ATOMIC_INIT(x) (x)
#define atomic_get(p) (*(p))
#define atomic_set(p,v) ((void)(*(p)=(v)))
#define LOG_MODULE_REGISTER(...)
#define LOG_INF(...) do { if (0) printf(__VA_ARGS__); } while (0)
#define LOG_DBG LOG_INF
#define LOG_ERR LOG_INF
#define LOG_WRN LOG_INF
#define ARG_UNUSED(x) (void)(x)
#define MIN(a,b) ((a)<(b)?(a):(b))
#define MAX(a,b) ((a)>(b)?(a):(b))
#define K_MSEC(t) (t)
#define K_SECONDS(t) ((t)*1000)
#define K_FOREVER -1
#define K_NO_WAIT 0
static int64_t mock_ms;
#define k_uptime_get() mock_ms
#define k_sleep(t) (mock_ms+=(t))
#define K_THREAD_DEFINE(n,s,f,...) static void (*n)(void *,void *,void *) = f
#define k_thread_start(n) n(NULL,NULL,NULL)
#define CONFIG_NET_TCP_KEEPALIVE 1
#define zsock_addrinfo addrinfo
#define zsock_getaddrinfo getaddrinfo
#define zsock_freeaddrinfo freeaddrinfo
#define zsock_timeval timeval
#define zsock_setsockopt setsockopt
#define zsock_getsockopt getsockopt
#define zsock_socket socket
#define zsock_fcntl fcntl
#define zsock_connect connect
#define zsock_close close
#define zsock_inet_pton inet_pton
#define zsock_poll poll
#define zsock_pollfd pollfd
#define zsock_recv recv
#define zsock_send send
#define net_linger linger
#define ZSOCK_POLLIN POLLIN
#define ZSOCK_POLLOUT POLLOUT
#define ZSOCK_POLLERR POLLERR
#define ZSOCK_POLLHUP POLLHUP
#define ZSOCK_POLLNVAL POLLNVAL
#define ZSOCK_MSG_DONTWAIT MSG_DONTWAIT
#define ZSOCK_SOL_SOCKET SOL_SOCKET
#define ZSOCK_SO_KEEPALIVE SO_KEEPALIVE
#define ZSOCK_TCP_KEEPIDLE TCP_KEEPIDLE
#define ZSOCK_TCP_KEEPINTVL TCP_KEEPINTVL
#define ZSOCK_TCP_KEEPCNT TCP_KEEPCNT
#define ZSOCK_SO_LINGER SO_LINGER
#define ZSOCK_SO_SNDTIMEO SO_SNDTIMEO
#define ZVFS_F_SETFL F_SETFL
#define ZVFS_O_NONBLOCK O_NONBLOCK
struct zbus_channel { int busy; };
#define ZBUS_CHAN_DECLARE(n) struct zbus_channel n
#define ZBUS_MSG_SUBSCRIBER_DEFINE_WITH_ENABLE(n,v) static int n = v
#define ZBUS_CHAN_ADD_OBS(...)
#include "app_zbus.h"
#include "config_manager.h"
#include "network_manager.h"
static jmp_buf done;
static int sent, pins, watch, feeds;
static uint32_t gen=4;
static int listener, peer, port;
#ifdef CONFIG_TASK_WDT
static int task_wdt_add(int ms, void *cb, void *data)
{ assert(ms==180000 && !cb && !data && !watch); return ++watch; }
static void task_wdt_feed(int id) { assert(id==watch); feeds++; }
static void task_wdt_delete(int id) { assert(id==watch); watch--; }
#endif
static int zbus_obs_set_enable(int *sub, int enabled)
{ if (enabled) assert(outbound_data_chan.busy); *sub=enabled; return 0; }
static int zbus_chan_claim(struct zbus_channel *chan, int t)
{ assert(!chan->busy && t==500); chan->busy=1; return 0; }
static void zbus_chan_finish(struct zbus_channel *chan)
{ assert(chan->busy); chan->busy=0; }
static int zbus_sub_wait_msg(int *sub,const struct zbus_channel **chan,struct outbound_data_msg *msg,int t)
{
    assert(!t);
    if (!*sub || sent) return -ENOMSG;
    *chan=&outbound_data_chan;
    msg->len=2;
    memcpy(msg->payload,"ok",2);
    sent=1;
    return 0;
}
enum network_state network_manager_get_state(void) { return NETWORK_STATE_READY; }
uint32_t network_manager_generation(void) { return gen; }
uint32_t network_manager_route_acquire(void) { assert(!pins); pins++; return gen; }
void network_manager_route_release(void) { assert(pins==1 && !watch); --pins; }
int network_manager_wait_ready(int t) { assert(t>0); return 0; }
#ifdef CONFIG_APP_CONFIG_RUNTIME
bool config_wait_changed(enum config_id id, int t) { (void)id; mock_ms+=t; return false; }
#endif
int config_get(enum config_id id,void *value,size_t n)
{
    if (sent) longjmp(done,1);
    memset(value,0,n);
    static int attempts; assert(++attempts < 3);
#ifdef TEST_TCP
    struct tcp_client_config *cfg=value;
    assert(id==CONFIG_TCP_CLIENT);
    cfg->connect_timeout_ms=2000;
#else
    struct mqtt_client_config *cfg=value;
    assert(id==CONFIG_MQTT_CLIENT);
    cfg->keepalive_sec=60;
#endif
    assert(n==sizeof(*cfg));
    cfg->enabled=true;
    cfg->port=port;
    cfg->reconnect_interval_ms=100;
    strcpy(cfg->host,"127.0.0.1");
    return 0;
}
#ifdef TEST_TCP
static ssize_t send_then_switch(int fd,const void *buf,size_t len,int flags)
{
    ssize_t result=send(fd,buf,len,flags);
    assert(result==3);
    gen++;
    return result;
}
#undef zsock_send
#define zsock_send send_then_switch
#include "services/tcp/tcp_client.c"
#else
enum { MQTT_EVT_CONNACK, MQTT_EVT_SUBACK, MQTT_EVT_PUBLISH, MQTT_EVT_DISCONNECT, MQTT_EVT_PINGRESP,
       MQTT_TRANSPORT_NON_SECURE, MQTT_VERSION_3_1_1 };
#define MQTT_QOS_0_AT_MOST_ONCE 0
struct mqtt_utf8 { const uint8_t *utf8; size_t size; };
struct mqtt_binstr { uint8_t *data; size_t len; };
struct mqtt_topic { struct mqtt_utf8 topic; int qos; };
struct mqtt_subscription_list { struct mqtt_topic *list; int list_count,message_id; };
struct mqtt_suback_param { int message_id; struct mqtt_binstr return_codes; };
struct mqtt_publish_param {
    struct { struct mqtt_topic topic; struct mqtt_binstr payload; } message;
    int message_id, dup_flag, retain_flag;
};
struct mqtt_evt { int type,result; union { struct mqtt_suback_param suback; struct mqtt_publish_param publish; } param; };
struct mqtt_client {
    struct { struct { int sock; } tcp; int type; } transport;
    struct mqtt_utf8 client_id,*user_name,*password;
    void (*evt_cb)(struct mqtt_client *,const struct mqtt_evt *);
    struct sockaddr_storage *broker;
    int protocol_version,keepalive,clean_session,unacked_ping;
    uint8_t *rx_buf,*tx_buf;
    size_t rx_buf_size,tx_buf_size;
};
static void mqtt_client_init(struct mqtt_client *c) { memset(c,0,sizeof(*c)); }
static int mqtt_connect(struct mqtt_client *c)
{
    int fd=c->transport.tcp.sock=socket(AF_INET,SOCK_STREAM,0);
    assert(!connect(fd,(struct sockaddr *)c->broker,sizeof(struct sockaddr_in)));
    peer=accept(listener,NULL,NULL);
    assert(peer>=0);
    assert(write(peer,"C",1)==1);
    return 0;
}
static int mqtt_subscribe(struct mqtt_client *c,struct mqtt_subscription_list *s)
{ (void)c; assert(s->message_id==1 && write(peer,"S",1)==1); return 0; }
static int mqtt_input(struct mqtt_client *c)
{
    char ch;
    uint8_t code=0;
    assert(read(c->transport.tcp.sock,&ch,1)==1);
    struct mqtt_evt e={.type=ch=='C'?MQTT_EVT_CONNACK:MQTT_EVT_SUBACK,.param.suback={1,{&code,1}}};
    c->evt_cb(c,&e);
    return 0;
}
static int mqtt_live(struct mqtt_client *c) { (void)c; return -EAGAIN; }
static int mqtt_publish(struct mqtt_client *c,struct mqtt_publish_param *p)
{
    assert(send(c->transport.tcp.sock,p->message.payload.data,p->message.payload.len,0)==2);
    gen++;
    return 0;
}
static void mqtt_abort(struct mqtt_client *c) { assert(!close(c->transport.tcp.sock)); }
static int mqtt_read_publish_payload(struct mqtt_client *c,uint8_t *p,size_t n)
{ return recv(c->transport.tcp.sock,p,n,MSG_DONTWAIT); }
#include "command_manager.h"
#define K_MSGQ_DEFINE(name, size, depth, align) static int name
#define k_msgq_purge(q) ((void)(q))
#define k_msgq_get(q, data, wait) (-ENOMSG)
#define k_msgq_put(q, data, wait) ((void)(data), -ENOMSG)
int command_manager_submit(const void *data, size_t len, uint32_t session, command_sink_t sink)
{
    (void)data;
    (void)len;
    (void)session;
    (void)sink;
    assert(0 && "unexpected command in telemetry test");
    return -EINVAL;
}
#include "services/mqtt/mqtt_client.c"
#endif
int main(void)
{
    struct sockaddr_in addr={.sin_family=AF_INET,.sin_addr.s_addr=htonl(INADDR_LOOPBACK)};
    socklen_t n=sizeof(addr);
    listener=socket(AF_INET,SOCK_STREAM,0);
    assert(!bind(listener,(struct sockaddr *)&addr,n) && !listen(listener,1));
    assert(!getsockname(listener,(struct sockaddr *)&addr,&n));
    port=ntohs(addr.sin_port);
    if (!setjmp(done)) {
#ifdef TEST_TCP
        tcp_client_init();
#else
        mqtt_service_init();
#endif
        assert(0);
    }
    assert(!pins && !watch && !outbound_data_chan.busy && sent && gen==5);
    char buf[4]={0};
#ifdef TEST_TCP
    peer=accept(listener,NULL,NULL);
    assert(peer>=0);
    assert(!tcp_subscriber && read(peer,buf,3)==3 && !strcmp(buf,"ok\n"));
    printf("PASS TCP loopback worker");
#else
    assert(!mqtt_subscriber && read(peer,buf,2)==2 && !strcmp(buf,"ok"));
    printf("PASS MQTT worker with simulated broker");
#endif
#ifdef CONFIG_TASK_WDT
    assert(feeds);
#endif
    printf(", route switch, cleanup, progress feeds %d\n",feeds);
    close(listener);
    close(peer);
}
