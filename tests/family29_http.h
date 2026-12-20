// A mock transport only. No listener or real sockets are opened.
#include <netinet/in.h>
typedef void *httpd_handle_t;
typedef int httpd_err_code_t;
enum { HTTP_GET, HTTP_POST, HTTPD_404_NOT_FOUND=404 };
typedef struct {
    const char *uri,*origin,*host,*body;
    int method;
    size_t content_len,offset;
} httpd_req_t;
typedef struct {
    const char *uri;
    int method;
    esp_err_t (*handler)(httpd_req_t *);
} httpd_uri_t;
typedef struct {
    int server_port,stack_size,recv_wait_timeout,send_wait_timeout,max_open_sockets;
    bool lru_purge_enable;
    esp_err_t (*open_fn)(httpd_handle_t,int);
} httpd_config_t;
#define HTTPD_DEFAULT_CONFIG() ((httpd_config_t){0})
static int registered;
static uint32_t transport_local,transport_peer;
static bool mapped;
uint16_t web_ui_port;
static uint16_t peer_port=4321;
static bool is_tls;
bool rb_access_tls(void){return is_tls;}
bool is_web_password_set(void){return true;}
char *ap_passwd="test-wpa";
static char response[32768];
static int mock_address(struct sockaddr *addr,uint32_t ip,uint16_t port)
{
    if (!mapped) {
        struct sockaddr_in *a=(struct sockaddr_in *)addr;
        a->sin_port=htons(port);a->sin_family=AF_INET;a->sin_addr.s_addr=ip;
    } else {
        struct sockaddr_in6 *a=(struct sockaddr_in6 *)addr;
        memset(a,0,sizeof(*a));
        a->sin6_port=htons(port);a->sin6_family=AF_INET6;
        a->sin6_addr.s6_addr[10]=a->sin6_addr.s6_addr[11]=255;
        memcpy(a->sin6_addr.s6_addr+12,&ip,4);
    }
    return 0;
}
#define getpeername(fd,addr,size) ((void)(size),mock_address(addr,transport_peer,peer_port))
#define getsockname(fd,addr,size) ((void)(size),mock_address(addr,transport_local,web_ui_port))
static int httpd_req_to_sockfd(httpd_req_t *r){return 3;}
static int httpd_start(httpd_handle_t *s,httpd_config_t *cfg){
    assert(cfg->server_port==80 && cfg->open_fn);
    *s=cfg->open_fn;return ESP_OK;
}
static int httpd_stop(httpd_handle_t s){return ESP_OK;}
static int httpd_register_uri_handler(httpd_handle_t s,httpd_uri_t *u){
    assert(!strcmp(u->uri,"/") && u->handler);
    registered|=1<<u->method;
    return ESP_OK;
}
static int httpd_register_err_handler(httpd_handle_t s,int code,esp_err_t (*handler)(httpd_req_t *,int)){
    assert(code==404);return ESP_OK;
}
static int httpd_resp_send_chunk(httpd_req_t *r,const char *s,size_t n){
    if (s) {
        assert(strlen(response)+n<sizeof(response));
        strncat(response,s,n);
    }
    return ESP_OK;
}
static int httpd_resp_sendstr_chunk(httpd_req_t *r,const char *s){return httpd_resp_send_chunk(r,s,strlen(s));}
static int httpd_resp_send(httpd_req_t *r,const char *s,size_t n){return httpd_resp_send_chunk(r,s,n);}
static int httpd_resp_set_status(httpd_req_t *r,const char *s){assert(!strcmp(s,"303 See Other") || !strcmp(s,"403 Forbidden"));return ESP_OK;}
static int httpd_resp_set_type(httpd_req_t *r,const char *s){return ESP_OK;}
static int httpd_resp_set_hdr(httpd_req_t *r,const char *key,const char *s){
    if(!strcmp(key,"Location"))assert(!strcmp(s,"http://192.168.4.1/"));
    return ESP_OK;
}
static int httpd_req_get_hdr_value_str(httpd_req_t *r,const char *key,char *v,size_t n){
    const char *s=!strcmp(key,"Host")?r->host:r->origin;
    if(!s||strlen(s)>=n)return ESP_FAIL;
    strcpy(v,s);return ESP_OK;
}
static int httpd_req_recv(httpd_req_t *r,char *v,size_t n){
    if(n>5)n=5;
    memcpy(v,r->body+r->offset,n);
    r->offset+=n;
    return n;
}
#include "guest29.h"

static void visit_portal(const char *code,uint32_t peer){
    assert(rb29_guest_server()!=NULL && registered==3 && web_ui_port==80);
    httpd_req_t req={.host="192.168.4.1",.uri="/",.method=HTTP_GET};
    transport_local=my_ap_ip;transport_peer=peer;
    assert(rb29_guest_page(&req)==ESP_OK && strstr(response,"<form") && strstr(response,"<svg"));
    assert(!strstr(response,"/router") && !strstr(response,code));
    response[0]=0;
    req.host="example.invalid";
    assert(rb29_guest_page(&req)==ESP_OK && !response[0]); // numeric AP redirect
    transport_local=0;
    assert(rb29_guest_open(NULL,3)==ESP_FAIL);
    transport_local=my_ap_ip;
    transport_peer=0;
    assert(rb29_guest_open(NULL,3)==ESP_FAIL);
    transport_peer=peer;
    mapped=true;
    assert(rb29_guest_open(NULL,3)==ESP_OK);
    req.host="192.168.4.1";req.method=HTTP_POST;
    char body[22];
    snprintf(body,sizeof(body),"code=%s",code);
    req.body=body;req.content_len=strlen(body);
    req.origin="http://example.invalid";
    assert(rb29_guest_page(&req)==ESP_FAIL && !req.offset);
    req.origin="http://192.168.4.1";
    assert(rb29_guest_page(&req)==ESP_OK && strstr(response,"Connected"));
    assert(!strstr(response,code));
}
