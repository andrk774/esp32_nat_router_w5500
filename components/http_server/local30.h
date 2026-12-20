#pragma once

// Backend for the local Wi-Fi map. Associate the socket address with this
// AP's current DHCP lease only. Never accept a client-supplied device MAC.
static int peer_signal(httpd_req_t *req)
{
    char ip[16];
    ip4_addr_t peer;
    if (!ip4addr_aton(get_client_ip(req,ip,sizeof(ip)),&peer)) return 0;
    connected_client_t clients[8];
    const int count=get_connected_clients(clients,8);
    wifi_sta_list_t list;
    if (esp_wifi_ap_get_sta_list(&list)!=ESP_OK) return 0;
    for (int i=0;i<count;i++) {
        if (!clients[i].has_ip || clients[i].ip!=peer.addr) continue;
        for (int j=0;j<list.num;j++)
            if (memcmp(list.sta[j].mac,clients[i].mac,6)==0) return list.sta[j].rssi;
    }
    return 0;
}

// Short, fixed-size, opt-in LAN transfers. No WAN connection and no payload logs.
static esp_err_t local_sample(httpd_req_t *req)
{
    char header[4];
    if (!ap_request(req) || !password_required() ||
        httpd_req_get_hdr_value_str(req,"X-Router-Measure",header,sizeof(header))!=ESP_OK ||
        (strcmp(header,"1") && strcmp(header,"2")) || !check_csrf(req) || rb27_update_busy() || rb30_light())
        return api_error(req,"403 Forbidden","{\"error\":\"Local test unavailable\"}");
    enum { BLOCK=1024, UP=64*BLOCK, DOWN=128*BLOCK };
    bool upload=req->method==HTTP_POST;
    bool walk=header[0]=='2';
    if ((walk && !upload) || req->content_len!=(upload && !walk ? UP : 0))
        return api_error(req,"400 Bad Request","{\"error\":\"Invalid sample length\"}");
    int64_t deadline=esp_timer_get_time()+4000000;
    if (upload) {
        char data[BLOCK];
        for (int remaining=walk?0:UP; remaining>0;) {
            if (esp_timer_get_time()>deadline) return ESP_FAIL;
            int n=httpd_req_recv(req,data,remaining>BLOCK ? BLOCK : remaining);
            if (n<=0) return ESP_FAIL;
            remaining-=n;
        }
        char response[32];
        snprintf(response,sizeof(response),"{\"rssi\":%d}",peer_signal(req));
        httpd_resp_set_type(req,"application/json");
        return httpd_resp_sendstr(req,response);
    }
    static const char block[BLOCK]={0};
    httpd_resp_set_type(req,"application/octet-stream");
    for (int i=0;i<DOWN/BLOCK;i++) {
        if (esp_timer_get_time()>deadline) return ESP_FAIL;
        SEND_CHUNK(req,block,BLOCK);
    }
    return httpd_resp_send_chunk(req,NULL,0);
}
