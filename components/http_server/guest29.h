#pragma once
#include "rb29_portal.h"
#include "rb27_access.h"
#include "rb_access_family.h"
#include "web_password.h"
#include "router_config.h"
#include "wifi_config.h"
#include "mbedtls/platform_util.h"

// This is a separate HTTP server for the temporary single-station WPA guest
// network. It has no admin endpoints, session parser or static panel assets.
static uint32_t rb30_endpoint(int fd,bool peer,uint16_t *port)
{
    struct sockaddr_in6 addr;
    socklen_t len=sizeof(addr);
    struct sockaddr *a=(struct sockaddr *)&addr;
    if ((peer ? getpeername(fd,a,&len) : getsockname(fd,a,&len))!=0) return 0;
    if (addr.sin6_family==AF_INET) {
        const struct sockaddr_in *v4=(struct sockaddr_in *)a;
        if (port) *port=ntohs(v4->sin_port);
        return v4->sin_addr.s_addr;
    }
    static const unsigned char mapped[12]={[10]=255,[11]=255};
    if (addr.sin6_family!=AF_INET6 || memcmp(addr.sin6_addr.s6_addr,mapped,sizeof(mapped))) return 0;
    if (port) *port=ntohs(addr.sin6_port);
    uint32_t ip;
    memcpy(&ip,addr.sin6_addr.s6_addr+12,4);
    return ip;
}

static uint32_t rb29_socket_ip(int fd,bool peer)
{
    return rb30_endpoint(fd,peer,NULL);
}

static esp_err_t rb29_guest_open(httpd_handle_t server,int fd)
{
    return my_ap_ip && rb29_socket_ip(fd,false)==my_ap_ip &&
        rb29_portal_peer(rb29_socket_ip(fd,true)) ? ESP_OK : ESP_FAIL;
}

static esp_err_t rb29_redirect(httpd_req_t *req,httpd_err_code_t error)
{
    char location[32];
    const uint8_t *ip=(const uint8_t *)&my_ap_ip;
    snprintf(location,sizeof(location),"http://%u.%u.%u.%u/",ip[0],ip[1],ip[2],ip[3]);
    httpd_resp_set_hdr(req,"Cache-Control","no-store");
    httpd_resp_set_hdr(req,"Location",location);
    httpd_resp_set_status(req,"303 See Other");
    return httpd_resp_send(req,NULL,0);
}

// The only configurable asset is a 40x40 monochrome bitmap. Emit geometry
// from numeric coordinates. No supplied text becomes part of the markup.
static esp_err_t rb29_guest_logo(httpd_req_t *req)
{
    const char *logo=rb29_portal_logo();
    if (!logo[0]) return ESP_OK;
    if (httpd_resp_sendstr_chunk(req,"<svg viewBox='0 0 40 40' width='88' height='88' fill='#115549'><path d='")!=ESP_OK)
        return ESP_FAIL;
    for (unsigned y=0;y<40;y++) {
        char row[720]={0};
        size_t n=0;
        for (unsigned x=0;x<40;x++) {
            char c=logo[y*10+x/4];
            unsigned nibble=c<='9' ? c-'0' : c-'a'+10;
            if (nibble&(8u>>(x%4)))
                n+=snprintf(row+n,sizeof(row)-n,"M%u %uh1v1h-1z",x,y);
        }
        if (n && httpd_resp_send_chunk(req,row,n)!=ESP_OK) return ESP_FAIL;
    }
    return httpd_resp_sendstr_chunk(req,"'/></svg>");
}

static esp_err_t rb29_guest_page(httpd_req_t *req)
{
    int fd=httpd_req_to_sockfd(req);
    if (rb29_guest_open(NULL,fd)!=ESP_OK) return ESP_FAIL;
    const uint8_t *ip=(const uint8_t *)&my_ap_ip;
    char host[32],origin[32],canonical[32];
    snprintf(canonical,sizeof(canonical),"http://%u.%u.%u.%u",ip[0],ip[1],ip[2],ip[3]);
    bool direct=httpd_req_get_hdr_value_str(req,"Host",host,sizeof(host))==ESP_OK &&
        !strcmp(host,canonical+7);
    bool post=req->method==HTTP_POST;
    if (!post && !direct) return rb29_redirect(req,HTTPD_404_NOT_FOUND);
    bool granted=false;
    if (post) {
        char body[22]={0};
        // Ordinary same-origin HTML form. Reject foreign hosts, origins,
        // query strings and extra fields. Never carry a code in a URL.
        if (!direct || req->content_len!=21 || strcmp(req->uri,"/") ||
            httpd_req_get_hdr_value_str(req,"Origin",origin,sizeof(origin))!=ESP_OK ||
            strcmp(origin,canonical)) return ESP_FAIL;
        size_t have=0;
        while (have<21) {
            int got=httpd_req_recv(req,body+have,21-have);
            if (got<=0) {
                mbedtls_platform_zeroize(body,sizeof(body));
                return ESP_FAIL;
            }
            have+=got;
        }
        for (unsigned i=5;i<21;i++) if (body[i]>='a' && body[i]<='z') body[i]-='a'-'A';
        granted=!memcmp(body,"code=",5) && rb29_redeem(body+5,rb29_socket_ip(fd,true));
        mbedtls_platform_zeroize(body,sizeof(body));
    }
    httpd_resp_set_hdr(req,"Cache-Control","no-store");
    httpd_resp_set_hdr(req,"Referrer-Policy","same-origin");
    httpd_resp_set_hdr(req,"Content-Security-Policy",
        "default-src 'none';style-src 'unsafe-inline';form-action 'self';base-uri 'none';frame-ancestors 'none'");
    httpd_resp_set_type(req,"text/html; charset=utf-8");
    if (httpd_resp_sendstr_chunk(req,
        "<!doctype html><meta name=viewport content='width=device-width,initial-scale=1'>"
        "<title>Wi-Fi</title><style>body{background:#eef5f3;color:#123933;font:17px system-ui;"
        "text-align:center;margin:12vh auto;max-width:24rem;padding:1rem}input,button{display:block;"
        "margin:1rem auto;width:100%;box-sizing:border-box;padding:1rem;font:inherit;border-radius:12px;"
        "border:1px solid #399}input{text-transform:uppercase;text-align:center}button{color:white;"
        "background:#115549}</style>")!=ESP_OK || rb29_guest_logo(req)!=ESP_OK) return ESP_FAIL;
    uint64_t remaining=0;
    bool capped=rb31_guest_balance(rb29_socket_ip(fd,true),&remaining);
    if (capped) {
        char text[128];
        if (remaining<RB31_GUEST_MIN_FRAME) {
            if (httpd_resp_sendstr_chunk(req,"<p>Трафик закончился · Data limit reached</p>")!=ESP_OK)
                return ESP_FAIL;
        } else {
            snprintf(text,sizeof(text),"<p>Осталось · Remaining %llu %s</p>",
                     (unsigned long long)(remaining<1024 ? remaining : remaining/1024),
                     remaining<1024 ? "B" : "KiB");
            if (httpd_resp_sendstr_chunk(req,text)!=ESP_OK) return ESP_FAIL;
        }
    }
    if (granted || (capped && remaining>=RB31_GUEST_FULL_FRAME && !post)) {
        if (httpd_resp_sendstr_chunk(req,"<h1>Готово</h1>Connected to guest Wi-Fi")!=ESP_OK) return ESP_FAIL;
        if (capped && httpd_resp_sendstr_chunk(req,"<p><a href='/'>Обновить · Refresh</a></p>")!=ESP_OK)
            return ESP_FAIL;
    } else {
        if (post && httpd_resp_sendstr_chunk(req,"<p>Нет доступа · Access denied</p>")!=ESP_OK) return ESP_FAIL;
        if (httpd_resp_sendstr_chunk(req,"<h1>Гостевой Wi-Fi</h1><form method=post action='/'>"
            "<label>Код доступа · Voucher<input required name=code minlength=16 maxlength=16 "
            "autocomplete=off autocapitalize=characters spellcheck=false pattern='[a-zA-Z2-9]{16}'></label>"
            "<button>Войти · Connect</button></form>")!=ESP_OK) return ESP_FAIL;
    }
    return httpd_resp_send_chunk(req,NULL,0);
}

static httpd_handle_t rb29_guest_server(void)
{
    if (!rb29_portal_enabled()) return NULL;
    httpd_config_t cfg=HTTPD_DEFAULT_CONFIG();
    cfg.open_fn=rb29_guest_open;
    cfg.server_port=80;
    cfg.stack_size=8192;
    cfg.recv_wait_timeout=cfg.send_wait_timeout=2;
    cfg.max_open_sockets=3;
    cfg.lru_purge_enable=true;
    httpd_handle_t server=NULL;
    if (httpd_start(&server,&cfg)!=ESP_OK) return NULL;
    httpd_uri_t page={.uri="/",.method=HTTP_GET,.handler=rb29_guest_page};
    esp_err_t err=httpd_register_uri_handler(server,&page);
    page.method=HTTP_POST;
    if (err!=ESP_OK || httpd_register_uri_handler(server,&page)!=ESP_OK ||
        httpd_register_err_handler(server,HTTPD_404_NOT_FOUND,rb29_redirect)!=ESP_OK) {
        httpd_stop(server);
        return NULL;
    }
    web_ui_port=80;
    return server;
}

// A separate home AP page. It never loads the dashboard, handles a cookie,
// selects a profile by form data or receives the administrative request id.
static const char *rb30_child_reason(const char *reason)
{
    if (!strcmp(reason,"weekly")) return "Минуты на неделю закончились · Weekly minutes used up";
    if (!strcmp(reason,"minutes")) return "Минуты закончились · Out of minutes";
    if (!strcmp(reason,"block")) return "Интернет заблокирован · Device blocked";
    if (!strcmp(reason,"hours") || !strcmp(reason,"holiday") || !strcmp(reason,"groupHours"))
        return "Сейчас время отдыха · Outside access hours";
    if (!strcmp(reason,"data") || !strcmp(reason,"daily") || !strcmp(reason,"monthly"))
        return "Трафик закончился · Data limit reached";
    if (!strcmp(reason,"dataLow")) return "Трафик почти закончился · Data nearly used up";
    if (!strcmp(reason,"clock")) return "Ждём настройки часов · Waiting for clock sync";
    if (!strcmp(reason,"speed") || !strcmp(reason,"groupSpeed"))
        return "Скорость ограничена · Speed limit active";
    if (!strcmp(reason,"dns")) return "Работает фильтр сайтов · Website filter active";
    if (!strcmp(reason,"none")) return "Доступ разрешён · Access allowed";
    return "Доступ ограничен · Access restricted";
}

static esp_err_t rb30_child_page(httpd_req_t *req)
{
    int fd=httpd_req_to_sockfd(req);
    uint16_t port=0,local=0;
    uint32_t peer=rb30_endpoint(fd,true,&port);
    bool tls=rb_access_tls(), post=req->method==HTTP_POST;
    char host[32],origin[40],canonical[40];
    const uint8_t *ip=(const uint8_t *)&my_ap_ip;
    int n=snprintf(canonical,sizeof(canonical),"%s://%u.%u.%u.%u",tls?"https":"http",ip[0],ip[1],ip[2],ip[3]);
    if (web_ui_port!=(tls?443:80))
        snprintf(canonical+n,sizeof(canonical)-n,":%u",web_ui_port);
    rb30_child_t child;
    httpd_resp_set_hdr(req,"Cache-Control","no-store");
    httpd_resp_set_hdr(req,"Referrer-Policy","same-origin");
    httpd_resp_set_hdr(req,"Content-Security-Policy",
        "default-src 'none';style-src 'unsafe-inline';form-action 'self';base-uri 'none';frame-ancestors 'none'");
    httpd_resp_set_type(req,"text/html; charset=utf-8");
    if (!my_ap_ip || rb30_endpoint(fd,false,&local)!=my_ap_ip || local!=web_ui_port ||
        strcmp(req->uri,"/child") || req->content_len || (!post && req->method!=HTTP_GET) ||
        httpd_req_get_hdr_value_str(req,"Host",host,sizeof(host))!=ESP_OK ||
        strcmp(host,canonical+(tls?8:7)) || (post &&
        (httpd_req_get_hdr_value_str(req,"Origin",origin,sizeof(origin))!=ESP_OK || strcmp(origin,canonical))) ||
        !ap_passwd || strlen(ap_passwd)<8 || !is_web_password_set() ||
        !rb30_child(peer,port,local,post,&child)) {
        httpd_resp_set_status(req,"403 Forbidden");
        httpd_resp_sendstr_chunk(req,"Нет доступа · Access denied");
        httpd_resp_send_chunk(req,NULL,0);
        return ESP_FAIL;
    }
    static const char *const result[]={
        "Запрос недоступен · Request unavailable",
        "<form method=post action=/child><button>Попросить ещё 30 минут<br>Ask for 30 more minutes</button></form>",
        "Ждём ответа до 10 минут · Waiting up to 10 minutes for a reply",
        "Добавлено 30 минут · 30 minutes added",
        "Запрос отклонён · Request declined"
    };
    if (httpd_resp_sendstr_chunk(req,
        "<!doctype html><meta name=viewport content='width=device-width,initial-scale=1'>"
        "<title>Моё время · My time</title><style>body{margin:12vh auto;max-width:24rem;"
        "background:#eef5f3;color:#123933;font:17px/1.5 system-ui;text-align:center;padding:1rem}"
        "button{background:#115549;color:white;padding:1rem;border:0;border-radius:12px;font:inherit}"
        "a{color:#115549}</style><h1>Моё время<br>My time</h1><p>")!=ESP_OK ||
        httpd_resp_sendstr_chunk(req,rb30_child_reason(child.reason))!=ESP_OK ||
        httpd_resp_sendstr_chunk(req,"</p>")!=ESP_OK ||
        httpd_resp_sendstr_chunk(req,result[child.state])!=ESP_OK ||
        httpd_resp_sendstr_chunk(req,"<p><a href=/child>Обновить · Refresh</a>")!=ESP_OK) return ESP_FAIL;
    return httpd_resp_send_chunk(req,NULL,0);
}
