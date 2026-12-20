// Run the local transfer handler with a simulated HTTP channel and two leases.
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

enum {ESP_OK,ESP_FAIL,HTTP_POST,HTTP_GET};
typedef int esp_err_t;
typedef struct { uint32_t addr; } ip4_addr_t;
typedef struct {
    bool ap,header,csrf,password,light,busy,disconnected,walk;
    int method,clock;
    size_t content_len,chunk,received,sent;
    char result[64];
} httpd_req_t;
typedef struct { bool has_ip; uint32_t ip; unsigned char mac[6]; } connected_client_t;
typedef struct { int num;struct { unsigned char mac[6]; int rssi; } sta[2]; } wifi_sta_list_t;
static httpd_req_t r;
static int64_t esp_timer_get_time(void){return r.clock;}
static bool password_required(void){return r.password;}
static bool rb30_light(void){return r.light;}
static bool rb27_update_busy(void){return r.busy;}
static bool ap_request(httpd_req_t *req){return req->ap;}
static bool check_csrf(httpd_req_t *req){return req->csrf;}
static const char *get_client_ip(httpd_req_t *req,char *buf,size_t n){return "2";}
static int ip4addr_aton(const char* p,ip4_addr_t *out){out->addr=*p-'0';return 1;}
static int get_connected_clients(connected_client_t *list,int max){
    assert(max>=2);
    list[0]=(connected_client_t){true,1,{0,1}};
    list[1]=(connected_client_t){true,2,{0,2}};
    return 2;
}
static int esp_wifi_ap_get_sta_list(wifi_sta_list_t *list){
    *list=(wifi_sta_list_t){2,{{{0,2},-63},{{0,1},-44}}};return ESP_OK;
}
static int httpd_req_get_hdr_value_str(httpd_req_t *req,const char *name,char *value,size_t n){
    assert(!strcmp(name,"X-Router-Measure")&&n>1);
    if(!req->header)return ESP_FAIL;
    strcpy(value,req->walk?"2":"1");return ESP_OK;
}
static int httpd_req_recv(httpd_req_t *req,char *data,size_t n){
    if(req->disconnected)return -1;
    if(n>req->chunk)n=req->chunk;
    req->clock+=1000;
    memset(data,1,n);
    req->received+=n;
    return n;
}
static int api_error(httpd_req_t *req,const char *status,const char *detail){return 400;}
static void httpd_resp_set_type(httpd_req_t *req,const char *type){}
static int httpd_resp_sendstr(httpd_req_t *req,const char *body){
    assert(strlen(body)<sizeof(req->result));strcpy(req->result,body);return ESP_OK;
}
static int httpd_resp_send_chunk(httpd_req_t *req,const char *data,size_t len){
    if(req->disconnected)return ESP_FAIL;
    req->sent+=len;return ESP_OK;
}
#define SEND_CHUNK(req,data,len) do {if(httpd_resp_send_chunk(req,data,len))return ESP_FAIL;}while(0)
#include "../components/http_server/local30.h"

int main(void){
    const httpd_req_t base={.method=HTTP_POST,.content_len=65536,.header=true,.password=true,.csrf=true,.ap=true,.chunk=853};
    r=base;
    assert(local_sample(&r)==ESP_OK && r.received==65536 && !strcmp(r.result,"{\"rssi\":-63}"));
    r=base;r.method=HTTP_GET;r.content_len=0;
    assert(local_sample(&r)==ESP_OK && r.sent==131072);
    r=base;r.content_len=0;r.walk=true;
    assert(local_sample(&r)==ESP_OK && !r.received && !strcmp(r.result,"{\"rssi\":-63}"));
    r.csrf=false;assert(local_sample(&r)==400);
    r=base;r.walk=true;assert(local_sample(&r)==400);
    r=base;r.disconnected=true;assert(local_sample(&r)==ESP_FAIL);
    r=base;r.chunk=2;assert(local_sample(&r)==ESP_FAIL && r.received<65536);
    r=base;r.ap=false;assert(local_sample(&r)==400);
    r=base;r.csrf=false;assert(local_sample(&r)==400);
    r=base;r.password=false;assert(local_sample(&r)==400);
    r=base;r.header=false;assert(local_sample(&r)==400);
    r=base;r.content_len++;assert(local_sample(&r)==400);
    r=base;r.light=true;assert(local_sample(&r)==400);
    r=base;r.busy=true;assert(local_sample(&r)==400);
    puts("Local transfers, RSSI peer mapping, permissions and timeouts passed");
}
