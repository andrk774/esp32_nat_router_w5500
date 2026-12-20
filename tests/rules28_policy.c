/* Exercise the actual SoftAP policy entry point with synthetic buffers.
 * The binary links no network stack, radio or flash implementation. */
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include "esp_err.h"
#include "nvs.h"
#define ESP_ERR_INVALID_STATE 4
#define ESP_ERR_NO_MEM 5
#define portMUX_TYPE int
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(x) ((void)(x))
#define portEXIT_CRITICAL(x) ((void)(x))
#define pdTRUE 1
#define portMAX_DELAY UINT32_MAX
#define pdMS_TO_TICKS(x) (x)
typedef int StaticSemaphore_t;
typedef int *SemaphoreHandle_t;
int xSemaphoreTake(SemaphoreHandle_t m,unsigned timeout);
int xSemaphoreGive(SemaphoreHandle_t m);
int *xSemaphoreCreateMutexStatic(StaticSemaphore_t *m);
int esp_register_shutdown_handler(void (*fn)(void));
int nvs_erase_key(nvs_handle_t h,const char *key);
static uint64_t us=1;
static int64_t esp_timer_get_time(void){return us;}
struct pbuf { uint16_t tot_len; uint8_t frame[1536]; };
static const void *pbuf_get_contiguous(const struct pbuf *p,void *copy,size_t capacity,uint16_t len,uint16_t off)
{
    assert(len<=capacity && len+off<=p->tot_len && p->tot_len<=sizeof(p->frame));
    memcpy(copy,p->frame+off,len);
    return copy;
}
#include "client_policy.c"
rb28_settings_t rb28_settings;
atomic_bool rb28_paused, rb30_reserving;
router_profile_t router_profile={.backup=WAN_PPP};
bool ap_connect=true;
uint32_t my_ap_ip;
static bool mobile,guest;
bool router_guest_active(void){return guest;}
bool rb27_mobile_only(void){return mobile;}
bool rb27_mobile_blocked(void){return false;}
bool rb27_priority_enabled(void){return false;}
uint32_t rb27_background_rate(const uint8_t mac[6],bool *priority)
{ *priority=false; return 0; }

#ifndef FAMILY29_MOCK
// Legacy scenarios exercise the no-family fast path.
bool rb29_family_active(void){return false;}
bool rb29_local_frame(const uint8_t *frame,unsigned len){assert(false);return false;}
bool rb29_prepare(rb29_ticket_t *t,const uint8_t m[6],bool down,uint16_t bytes,uint64_t now)
{assert(false);return false;}
void rb29_commit(const rb29_ticket_t *t){assert(false);}
#endif

int main(void)
{
    const uint8_t ap[4]={192,168,4,1};
    memcpy(&my_ap_ip,ap,4);
    struct pbuf p={.tot_len=1500,.frame={[0]=2,[6]=2,[12]=8,[14]=0x45,[23]=17,[26]=8,[30]=8}};
    uint8_t *f=p.frame;
    rb28_settings=(rb28_settings_t){.backup_only=1,.mac_count=1,.mac={{2,1,2,3,4,5}}};
    assert(client_policy_allow(&p,false));
    mobile=true;
    assert(!client_policy_allow(&p,false) && !client_policy_allow(&p,true));
    memcpy(f+6,rb28_settings.mac[0],6);
    assert(client_policy_allow(&p,false) && !client_policy_allow(&p,true));
    memcpy(f,rb28_settings.mac[0],6);
    assert(client_policy_allow(&p,true));
    router_profile.backup=WAN_NONE;
    f[11]=9;
    assert(client_policy_allow(&p,false)); // primary cellular uplink
    rb28_settings.backup_only=0;
    atomic_store(&rb30_reserving,true);
    assert(!client_policy_allow(&p,false) && client_policy_allow(&p,true));
    f[5]=9;
    assert(!client_policy_allow(&p,true));
    mobile=false;
    assert(client_policy_allow(&p,false) && client_policy_allow(&p,true));
    mobile=true;
    memcpy(f+30,ap,4);
    f[37]=53;
    assert(!client_policy_allow(&p,false));
    f[37]=67;
    assert(client_policy_allow(&p,false));
    atomic_store(&rb30_reserving,false);
    rb28_settings.backup_only=1;
    router_profile.backup=WAN_PPP;
    memcpy(f+30,ap,4);
    f[37]=53;
    assert(!client_policy_allow(&p,false));
    mobile=false;ap_connect=false;
    assert(client_policy_allow(&p,false)); // offline .home.arpa for all home clients
    f[30]=8;
    assert(!client_policy_allow(&p,false)); // forwarding stays restricted
    memcpy(f+30,ap,4);
    mobile=true;ap_connect=true;
    f[37]=67;
    assert(client_policy_allow(&p,false)); // DHCP renewal
    atomic_store(&rb28_paused,true);
    memcpy(f+6,rb28_settings.mac[0],6);
    f[37]=53;
    assert(client_policy_allow(&p,false)); // local DNS remains available to approved clients
    f[23]=6; f[37]=80;
    assert(client_policy_allow(&p,false)); // dashboard
    memset(f+30,255,4); f[23]=17;f[37]=67;
    assert(client_policy_allow(&p,false)); // DHCP broadcast
    f[30]=8;
    mobile=false;
    assert(!client_policy_allow(&p,false) && !client_policy_allow(&p,true));
    atomic_store(&rb28_paused,false);

    guest=true;
    rb28_settings=(rb28_settings_t){.guest_down=8,.guest_up=16};
    assert(client_policy_allow(&p,false) && client_policy_allow(&p,true));
    assert(!client_policy_allow(&p,false) && !client_policy_allow(&p,true));
    us+=750000;
    assert(client_policy_allow(&p,false) && !client_policy_allow(&p,true));
    us+=750000;
    assert(client_policy_allow(&p,true));
    guest=false;
    assert(client_policy_allow(&p,true)); // no guest limit on the home AP

    rb28_settings=(rb28_settings_t){.background=1,.port_count=1,.ports={{3478,3481,17}}};
    dns_write16(f+36,3478);
    assert(client_policy_allow(&p,false) && client_policy_allow(&p,false));
    dns_write16(f+36,53);
    assert(client_policy_allow(&p,false) && !client_policy_allow(&p,false));
    us+=2000001;
    assert(client_policy_allow(&p,false)); // 2 seconds without priority activity
    puts("Rules 2.8 client admission tests passed");
    return 0;
}
