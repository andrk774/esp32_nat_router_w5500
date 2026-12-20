// Simulate AP ingress, two clients, rollover and the local child form.
static void ask30(httpd_req_t *req,char *answer,bool approve)
{
    response[0]=0;
    assert(!rb30_child_page(req) && strstr(response,"Waiting"));
    char *text=report();
    cJSON *data=cJSON_Parse(text);
    free(text);
    cJSON *rows=cJSON_GetObjectItem(data,"requests");
    assert(cJSON_GetArraySize(rows)==1);
    cJSON *row=cJSON_GetArrayItem(rows,0);
    assert(cJSON_GetArraySize(row)==4 && cJSON_GetObjectItem(row,"profile")->valueint==1 &&
           cJSON_GetObjectItem(row,"minutes")->valueint==30 && cJSON_GetObjectItem(row,"left")->valueint==600);
    const char *id=cJSON_GetStringValue(cJSON_GetObjectItem(row,"id"));
    assert(strlen(id)==16 && strspn(id,"0123456789abcdef")==16 && !strstr(response,id));
    snprintf(answer,100,"{\"module\":\"family\",\"op\":\"answer\",\"id\":\"%s\",\"approve\":%s}",id,approve?"true":"false");
    cJSON_Delete(data);
}
static void family30(void)
{
    // Read a v1 record without losing any MACs or changing its original size.
    size_t n;
    assert(!nvs_get_blob(1,FAMILY_KEY,NULL,&n) && n==1340);
    rb27_family_init();
    tick(20260511,0,1381);
    assert(!strcmp(family.profile[0].name,"Family") && family.profile[0].count==2);
    assert(act("save","{\"id\":1," RULE "\"ask\":1," DEVICES));
    assert(act("save","{\"id\":1," RULE "\"vacation\":{\"first\":20260229,\"last\":20260301,\"start\":0,\"end\":0}," DEVICES));
    assert(act("save","{\"id\":1," RULE "\"vacation\":{\"first\":20260517,\"last\":20260515,\"start\":0,\"end\":0}," DEVICES));
    assert(!act("save","{\"id\":1," RULE "\"ask\":true,\"vacation\":{\"first\":20260512,\"last\":20260513,\"start\":480,\"end\":720}," DEVICES));
    rb27_family_init();
    uint8_t *f=pkt.frame;
    memcpy(f+6,a,6); f[23]=6;f[30]=8;
    tick(0,0,0);
    assert(!client_policy_allow(&pkt,false));
    tick(20260512,1,479);
    assert(!client_policy_allow(&pkt,false));
    assert(!strcmp(rb30_restriction(a),"holiday"));
    tick(20260512,1,480);
    assert(client_policy_allow(&pkt,false));
    assert(!strcmp(rb30_restriction(a),"dns"));
    slots[0].record.rule.daily=1;
    slots[0].record.day_bytes=POLICY_MIB;
    assert(!strcmp(rb30_restriction(a),"daily"));
    slots[0].record.day_bytes-=10;
    assert(!strcmp(rb30_restriction(a),"dataLow"));
    slots[0].record.rule.daily=0;
    slots[0].record.day_bytes=0;
    tick(20260513,2,720);
    assert(!client_policy_allow(&pkt,false));
    tick(20260514,3,500);
    assert(!client_policy_allow(&pkt,false)); // normal schedule restored
    tick(20260518,0,1381);
    assert(client_policy_allow(&pkt,false));
    us+=61000000;
    assert(!client_policy_allow(&pkt,false));
    assert(!strcmp(rb30_restriction(a),"minutes"));
    slots[0].record.rule.blocked=1;
    assert(!strcmp(rb30_restriction(a),"block"));
    assert(!strcmp(rb30_restriction(b),"minutes"));
    slots[0].record.rule.blocked=0;
    transport_local=my_ap_ip;
    memcpy(f+30,ap,4);memcpy(&transport_peer,f+26,4);
    web_ui_port=8443;is_tls=true;
    dns_write16(f+34,peer_port);dns_write16(f+36,web_ui_port);
    httpd_req_t req={.host="192.168.4.1:8443",.uri="/child",.method=HTTP_GET};
    assert(rb30_child_page(&req)!=ESP_OK);
    assert(client_policy_allow(&pkt,false));
    peer_port++;
    assert(rb30_child_page(&req)!=ESP_OK);
    peer_port--;
    assert(!rb30_child_page(&req) && strstr(response,"<form") && !strstr(response,"Family") &&
           !strstr(response,"02:11") && !strstr(response,"/router"));
    transport_local++;
    assert(rb30_child_page(&req)!=ESP_OK);
    transport_local--;
    req.method=HTTP_POST;
    req.origin="http://example.invalid";
    assert(rb30_child_page(&req)!=ESP_OK);
    req.origin="https://192.168.4.1:8443";req.content_len=1;
    assert(rb30_child_page(&req)!=ESP_OK);
    req.content_len=0;
    char answer[100],repeat[100];
    ask30(&req,answer,true);
    ask30(&req,repeat,true);
    assert(!strcmp(answer,repeat));
    write_failure=true;
    assert(act("answer",answer) && !usage[0].bonus);
    write_failure=false;
    assert(!act("answer",answer) && usage[0].bonus==30);
    assert(act("answer",answer) && usage[0].bonus==30);
    assert(!rb30_child_page(&req));
    char *text=report();
    assert(strstr(text,"\"requests\":[]"));free(text);
    us+=601000000;
    assert(rb30_child_page(&req)!=ESP_OK); // no fresh AP ingress
    assert(client_policy_allow(&pkt,false));
    ask30(&req,answer,false);
    assert(!act("answer",answer) && usage[0].bonus==30 && act("answer",answer));
    us+=601000000;
    assert(client_policy_allow(&pkt,false));
    ask30(&req,answer,true);
    us+=600000000;
    assert(act("answer",answer));
    assert(client_policy_allow(&pkt,false));
    ask30(&req,answer,true);
    tick(20260519,1,0);
    assert(act("answer",answer) && !usage[0].bonus);
    // No automation can grant twice, even if an admin used the manual button.
    ask30(&req,answer,true);
    assert(!act("bonus","{\"id\":1}") && act("answer",answer));
    assert(usage[0].bonus==30);
    req.method=HTTP_GET;
    for(int j=0;j<12;j++){ response[0]=0; rb30_child_page(&req); }
    assert(rb30_child_page(&req)!=ESP_OK);
    us+=61000000;
    assert(client_policy_allow(&pkt,false) && !rb30_child_page(&req));
    rb29_family_event(a,false);
    assert(rb30_child_page(&req)!=ESP_OK);
    f[11]=1;
    assert(client_policy_allow(&pkt,false));
    assert(rb30_child_page(&req)!=ESP_OK);
    memcpy(f+6,a,6);dns_write16(f+36,80);
    response[0]=0;is_tls=false;
}
static void batch30(void)
{
    // Same synthetic voucher as the browser test. Decoded independently with ZXing.
    char qr[QR_HEX+1];
    assert(code_qr("23456789ABCDEFGH",qr));
    assert(!strcmp(qr,"fe3bfc16d06ea8bb75a5dba3aec11507faafe0130082ee71c575eaf51e3b42e8b240804513f82a10457dba6dadd2632e84cf041bdfeafa0"));
    safe=false;rb27_family_init();
    assert(act("issue","{\"minutes\":30,\"count\":0}"));
    assert(act("issue","{\"minutes\":30,\"count\":9}"));
    write_failure=true;
    assert(act("issue","{\"minutes\":30,\"count\":2}") && !cJSON_GetObjectItem(out,"batch"));
    write_failure=false;
    assert(!act("issue","{\"minutes\":30,\"count\":7}"));
    const char *batch=cJSON_GetStringValue(cJSON_GetObjectItem(out,"batch"));
    char code[17]={0};
    for (int i=0;i<7;i++) {
        assert(*batch=='1'+i && batch[1]==':' && batch[18]==':');
        assert(i==0 || memcmp(batch+2,code,16));
        memcpy(code,batch+2,16);
        assert(strspn(batch+19,"0123456789abcdef")==111);
        batch+=130;
        if (i<6)assert(*batch++=='\n');
    }
    assert(!*batch);
    char *text=report();assert(!strstr(text,code));free(text);
    assert(act("issue","{\"minutes\":30,\"count\":2}"));
    assert(!act("issue","{\"minutes\":30}"));
    assert(cJSON_GetObjectItem(out,"id")->valueint==8);
}
