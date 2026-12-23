/**
 * SPDX-License-Identifier: Apache-2.0
 * @file checks.c
 * @brief Loopback transfer harness with a simulated flash area and boot state.
 * @author Mehmet Cihangir
 * @date 2026-12-21
 */
#include <arpa/inet.h>
#include <netdb.h>
#include <poll.h>
#include <fcntl.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <setjmp.h>
#include <signal.h>
#define UPDATE_TEST
#define main old_dfu_checks
#include "../dfu/checks.c"
#undef main
#define MIN(x,y) ((x)<(y)?(x):(y))
#define ROUND_UP(x,y) (((x)+(y)-1)/(y)*(y))
#define ARRAY_SIZE(a) (sizeof(a)/sizeof((a)[0]))
#define __aligned(n) __attribute__((aligned(n)))
#define LOG_INF(...) ((void)0)
#define LOG_MODULE_REGISTER(...)
#define K_SEM_DEFINE(name,a,b) int name
#define K_FOREVER -1
#define K_THREAD_DEFINE(name,size,fn,...) static __typeof__(&fn) name=fn
static const char *mode;
static int zsock_getaddrinfo(const char *h, const char *p, const struct addrinfo *a, struct addrinfo **b)
{
    if (!strcmp(mode, "dns")) return EAI_AGAIN;
    return getaddrinfo(h, p, a, b);
}
#define zsock_freeaddrinfo freeaddrinfo
#define zsock_addrinfo addrinfo
#define zsock_pollfd pollfd
#define zsock_socket socket
#define zsock_close close
#define zsock_fcntl fcntl
#define zsock_send send
#define zsock_recv recv
static int zsock_connect(int fd, const struct sockaddr *sa, socklen_t n)
{
    if (!strcmp(mode, "refused")) { errno = ECONNREFUSED; return -1; }
    return connect(fd, sa, n);
}
#define zsock_getsockopt getsockopt
#define ZSOCK_MSG_DONTWAIT MSG_DONTWAIT
#define ZSOCK_POLLIN POLLIN
#define ZSOCK_POLLOUT POLLOUT
#define ZVFS_F_SETFL F_SETFL
#define ZVFS_O_NONBLOCK O_NONBLOCK
typedef int k_timeout_t;
#include "network_manager.h"
static int64_t now;
static int pins, attempts, releases, polls, erases, open_count, retry_count, progress;
#define IS(m) (!strcmp(mode, m))
static jmp_buf done;
static int64_t k_uptime_get(void) { return now; }
#include "update_health.h"
static bool health_test;
static void sys_reboot(int type)
{
    assert(type==SYS_REBOOT_COLD);
    resets++;
    if (!health_test) longjmp(done, 2);
}
static void k_msleep(int ms)
{
    if (health_test) {
        assert(ms==500);
        now+=ms;
        struct update_outcome out;
        if (!IS("unhealthy") && (!IS("late") || now>=60000)) {
            if (IS("flap") && now==27500) update_health_bind(10,123);
            assert(!update_health_poll(IS("flap") && now>=27500 ? 10 : 9, &out));
        }
        return;
    }
    assert(ms == 2000 || ms == (attempts == 1 ? 5000 : 15000));
    now += ms;
}
static void k_sem_give(int *s) { assert(!(*s)++); }
static int k_sem_take(int *s, int t)
{
    assert(t == -1 || t == 120000);
    if (!*s) { longjmp(done, 1); }
    (*s)--;
    return 0;
}
uint32_t network_manager_route_acquire(void) { assert(!pins++); attempts++; return 1; }
uint32_t network_manager_generation(void) { return IS("route") && polls ? 2 : 1; }
void network_manager_route_release(void) { assert(pins-- == 1); releases++; }
enum network_state network_manager_get_state(void) { return IS("offline") ? NETWORK_STATE_DISCONNECTED : NETWORK_STATE_READY; }
static int zsock_poll(struct pollfd *p, int n, int ms)
{
    polls++;
    if (IS("deadline")) { now += 300001; return 0; }
    if (IS("timeout") && p->events == POLLIN) { now += ms; return 0; }
    return poll(p,n,ms);
}
static uint16_t sys_get_le16(const uint8_t *p) { return p[0] | p[1]<<8; }
static uint32_t sys_get_le32(const uint8_t *p) { return sys_get_le16(p) | (uint32_t)sys_get_le16(p+2)<<16; }
static uint32_t sys_get_be32(const uint8_t *p) { return (uint32_t)p[0]<<24 | p[1]<<16 | p[2]<<8 | p[3]; }
static void sys_put_be32(uint32_t x, uint8_t *p) { for (int i=3;i>=0;i--,x>>=8) p[i]=x; }
static void sys_put_be64(uint64_t x, uint8_t *p) { for (int i=7;i>=0;i--,x>>=8) p[i]=x; }
static uint8_t flash[960 * 1024];
struct flash_area { size_t fa_size; };
static struct flash_area slot = {sizeof(flash)};
static int flash_area_open(int id, const struct flash_area **a)
{
    assert(id == slot1_partition && !open_count++);
    *a = &slot;
    return 0;
}
static void flash_area_close(const struct flash_area *a) { assert(a==&slot && open_count--==1); }
static int flash_area_align(const struct flash_area *a) { assert(a==&slot); return 16; }
static int flash_area_erase(const struct flash_area *a, size_t off, size_t n)
{
    assert(a==&slot && !(off%8192) && !(n%8192) && off+n<=sizeof(flash));
    erases++;
    memset(flash+off,0xff,n);
    return 0;
}
static int flash_area_write(const struct flash_area *a, size_t off, const void *p, size_t n)
{
    assert(a==&slot && off>=8192 && !(off%16) && !(n%16) && off+n<=sizeof(flash)-24576);
    for (size_t i=0;i<n;i++) assert(flash[off+i]==0xff);
    if (IS("flash")) return -EIO;
    memcpy(flash+off,p,n);
    return 0;
}
static int flash_area_read(const struct flash_area *a, size_t off, void *p, size_t n)
{
    assert(a==&slot && off+n<=sizeof(flash));
    memcpy(p,flash+off,n);
    if (IS("readback")) ((uint8_t *)p)[0]^=1;
    return 0;
}
#include "services/download.c"
#include "services/http/http_client.c"
#include "services/ftp/ftp_client.c"
#include "dfu/image_hash.c"
#include "dfu/staging.c"
#define atomic_set(p,v) ((void)(*(p)=(int)(v)))
#define LOG_ERR(...) ((void)0)
#define LOG_WRN(...) ((void)0)
#define K_MSEC(x) (x)
typedef ssize_t (*settings_read_cb)(void *,void *,size_t);
static unsigned char record[128];
static size_t record_size;
static int settings_subsys_init(void) {return 0;}
static int settings_save_one(const char *key,const void *buf,size_t n)
{
    assert(!strcmp(key,"fota/pending") && n<=sizeof(record));
    if (IS("nvs")) return -EIO;
    memcpy(record,buf,n);
    record_size=n;
    return 0;
}
static int settings_delete(const char *key)
{
    assert(!strcmp(key,"fota/pending"));
    record_size=0;
    return 0;
}
static ssize_t load_bytes(void *ctx,void *p,size_t n)
{
    assert(ctx==record && n==record_size);
    memcpy(p,record,n);
    return n;
}
static int settings_load_subtree_direct(const char *key,int (*cb)(const char *,size_t,settings_read_cb,void *,void *),void *param)
{
    assert(!strcmp(key,"fota"));
    return record_size ? cb("pending",record_size,load_bytes,record,param) : 0;
}
#include "dfu/trial.c"
#include "dfu/firmware_update.c"

static struct update_event last;
static void listener(const struct update_event *e)
{
    assert(e->id == 14 && e->session == 9 && dfu_busy());
    assert(dfu_manager_reboot() == -EBUSY && dfu_manager_request_test() == -EBUSY);
    if (!strcmp(e->status,"retry")) retry_count++;
    if (!strcmp(e->status,"downloading")) progress++;
    last = *e;
}

/** @brief Model a reset by clearing volatile state while retaining only simulated NVS. */
static void simulate_boot(bool trial, bool io_ok, uint32_t route)
{
    ticket = (struct trial_record){0};
    initialized = outcome_pending = heartbeat = 0;
    storage_ok = false;
    now = 0;
    swap = trial ? BOOT_SWAP_TYPE_REVERT : BOOT_SWAP_TYPE_NONE;
    confirmed = !trial;
    offset = trial ? 0 : 8192;
    update_health_bind(9, route);
    update_health_started(io_ok);
    trial_monitor();
}

/** @brief Exercise success, interruption, rejection and recovery across boots. */
static void boot_cases(void)
{
    unsigned char saved[128];
    struct trial_record pending;
    struct update_outcome o;
    assert(record_size==sizeof(pending));
    memcpy(saved,record,record_size);
    memcpy(&pending,saved,sizeof(pending));
    health_test=true;
    const char *cases[]={"normal","late","flap","unhealthy","io","wrong_route","confirm_error","mismatch","rejected","corrupt_record","manual","confirmed_reset"};
    for (size_t i=0;i<ARRAY_SIZE(cases);i++) {
        mode=cases[i];
        record_size=IS("manual") ? 0 : sizeof(pending);
        memcpy(record,saved,record_size);
        if (IS("corrupt_record")) record[0]^=1;
        active_minor=IS("rejected") ? 2 : pending.target.minor;
        active_size=pending.size + (IS("mismatch") ? 1 : 0);
        resets=writes=0;
        write_error=IS("confirm_error") ? -EIO : 0;
        simulate_boot(!IS("rejected") && !IS("confirmed_reset"),!IS("io"),IS("wrong_route") ? 987 : 123);
        if (IS("manual")) {
            assert(!resets && !writes && !confirmed && !outcome_pending);
        } else if (IS("rejected")) {
            assert(!resets && !writes && update_health_poll(9,&o) && !strcmp(o.status,"not_applied"));
        } else if (IS("normal") || IS("late") || IS("flap") || IS("confirmed_reset")) {
            assert(!resets && confirmed && swap==BOOT_SWAP_TYPE_NONE && !record_size);
            assert(writes==(IS("confirmed_reset") ? 0 : 1));
            if (IS("late")) assert(now>=70000);
            if (IS("flap")) assert(now>=37500);
            if (IS("normal")) assert(now==30000);
            update_health_bind(11,321);
            assert(!update_health_poll(11,&o));
            update_health_bind(12,123);
            assert(update_health_poll(12,&o) && !strcmp(o.status,"confirmed") && o.id==14 && !o.result);
            assert(!update_health_poll(12,&o));
            simulate_boot(false,true,123);
            assert(!resets && !outcome_pending);
        } else {
            assert(resets==1 && !confirmed && swap==BOOT_SWAP_TYPE_REVERT);
            if (IS("unhealthy") || IS("wrong_route")) assert(now==120000);
            if (IS("io") || IS("unhealthy") || IS("wrong_route") || IS("confirm_error")) {
                active_minor=2;
                simulate_boot(false,true,123);
                assert(resets==1 && update_health_poll(9,&o) && !strcmp(o.status,"rolled_back") && o.id==14);
                assert(!record_size);
            }
        }
        printf("PASS boot %s\n",mode);
    }
}

int main(int argc, char **argv)
{
    assert(argc==6);
    signal(SIGPIPE,SIG_IGN);
    mode = argv[1];
    if (IS("good")) {
        static const uint8_t known[][32] = {
#include "known.inc"
        };
        for (unsigned n=0; n<ARRAY_SIZE(known); n++) {
            struct image_hash ctx;
            uint8_t digest[32];
            image_hash_init(&ctx);
            for (uint8_t i=0; i<n; i++) image_hash_add(&ctx,&i,1);
            image_hash_end(&ctx,digest);
            assert(!memcmp(digest,known[n],32));
        }
    }
    memset(flash,0xa5,sizeof(flash));
    assert(download_parse(&transfer,"http://host:99999/a") == -EINVAL);
    assert(download_parse(&transfer,"ftp://user:pass@host/a") == -EINVAL);
    assert(download_parse(&transfer,"ftp://host/a\r\nDELE b") == -EINVAL);
    assert(download_parse(&transfer,"mqtt://host/file") == -ENOTSUP);
    update_health_started(true);
    update_health_bind(9,123);
    if (!setjmp(done)) firmware_tid(NULL,NULL,NULL);
    assert(atomic_get(&initialized));
    confirmed = false;
    assert(firmware_update_prepare(argv[2],14,9,listener)==-EPERM);
    confirmed = true;
    swap = BOOT_SWAP_TYPE_TEST;
    assert(firmware_update_prepare(argv[2],14,9,listener)==-EPERM);
    swap = BOOT_SWAP_TYPE_NONE;
    assert(!firmware_update_prepare(argv[2],14,9,listener));
    firmware_update_start(false);
    assert(!dfu_busy());
    assert(!firmware_update_prepare(argv[2],14,9,listener));
    assert(firmware_update_prepare(argv[2],14,9,listener)==-EBUSY);
    firmware_update_start(true);
    assert(!k_sem_take(&update_start,K_FOREVER));
    if (!setjmp(done)) process_update();
    if (resets) dfu_release();
    printf("%s result=%d protocol=%d attempts=%d\n",mode,last.result,last.protocol_code,attempts);
    fflush(stdout);
    assert(!dfu_busy() && !pins && !open_count && releases==attempts);
    assert(attempts==atoi(argv[3]) && retry_count==attempts-1 && last.result==atoi(argv[4]));
    if (last.result) {
        assert(!strcmp(last.status,"failed") && !writes && swap==BOOT_SWAP_TYPE_NONE);
        assert(!resets);
        if (!IS("nvs")) assert(!erases || sys_get_le32(flash+8192)==UINT32_MAX);
        if (IS("same") || IS("older")) assert(!erases);
    } else {
        assert(resets==1 && record_size && !strcmp(last.status,"rebooting") && last.progress==100 && progress>=1);
        assert(writes==1 && swap==BOOT_SWAP_TYPE_TEST);
        FILE *f=fopen(argv[5],"rb");
        assert(f);
        int c;
        size_t i=8192;
        while ((c=fgetc(f))!=EOF) assert(flash[i++]==c);
        fclose(f);
        if (i%16) assert(flash[i]==0xff);
        assert(flash[sizeof(flash)-1]==0xff);
    }
    if (IS("good") && !getenv("IOT_EDGE_SIGNED_BIN")) boot_cases();
    if (IS("timeout")) assert(now==65000);
    if (IS("404") || IS("oversize") || IS("missing")) assert(!erases);
    return 0;
}
