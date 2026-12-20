// The preview must run the same checks as ingress without consuming quota.
static void preview31(uint32_t date,unsigned minute,unsigned week,const char *a_reason,const char *b_reason)
{
    char body[100];
    snprintf(body,sizeof(body),"{\"id\":1,\"date\":%u,\"minute\":%u}",date,minute);
    assert(!act("preview",body));
    assert(cJSON_GetObjectItem(out,"week")->valueint==week);
    cJSON *r=cJSON_GetObjectItem(out,"reasons");
    assert(cJSON_GetArraySize(r)==2);
    assert(!strcmp(cJSON_GetStringValue(cJSON_GetArrayItem(r,0)),a_reason));
    assert(!strcmp(cJSON_GetStringValue(cJSON_GetArrayItem(r,1)),b_reason));
}

#define BASE31 "{\"id\":1,\"name\":\"Shared\",\"child\":true,\"daily\":0," \
    "\"days\":127,\"start\":1380,\"end\":120,\"categories\":0,\"from\":0,\"until\":0," \
    "\"up\":0,\"down\":0,\"arrivals\":false,\"notify\":false,"
#define PROFILE31 BASE31 "\"minutes\":1,"
#define TASK31 "{\"id\":1,\"date\":20261227,\"task\":\"Read\",\"approve\":true}"
static void calendar31(void)
{
    // Compare every supported day against the host ISO calendar in UTC.
    for (int64_t epoch=1704067200;epoch<4102444800LL;epoch+=86400) {
        time_t stamp=epoch;
        if (stamp!=epoch) break; // 32-bit host time_t
        struct tm day;
        char iso[4];
        assert(gmtime_r(&stamp,&day) && strftime(iso,sizeof(iso),"%V",&day)==2);
        int date=(1900+day.tm_year)*10000+(1+day.tm_mon)*100+day.tm_mday;
        period31_t d=period(date,0);
        assert(d.week==atoi(iso) && d.time.weekday==(day.tm_wday+6)%7);
        time_t prev=stamp-7*86400;
        assert(gmtime_r(&prev,&day) && strftime(iso,sizeof(iso),"%V",&day)==2);
        assert(d.previous==atoi(iso));
    }
}

static void family31(void)
{
    calendar31();
    size_t n;
    assert(!nvs_get_blob(1,FAMILY_KEY,NULL,&n) && n==1468);
    assert(act("save",PROFILE31 "\"weekly\":10081," DEVICES));
    assert(act("save",PROFILE31 "\"even\":{\"days\":1,\"start\":1440,\"end\":5}," DEVICES));
    assert(act("save",PROFILE31 "\"task\":\"\\n\"," DEVICES));
    assert(!act("save",PROFILE31 "\"weekly\":3,\"task\":\"Read\","
        "\"even\":{\"days\":64,\"start\":1200,\"end\":180},"
        "\"vacation\":{\"first\":20270101,\"last\":20270101,\"start\":600,\"end\":700}," DEVICES));
    rb27_family_init();
    assert(!bad_config && !bad_usage && usage[0].bonus==30); // 3.0 migration
    uint8_t *f=pkt.frame;
    memcpy(f+6,a,6);memcpy(f,b,6);f[26]=f[30]=8;
    assert(!client_policy_allow(&pkt,false));
    tick(20261227,6,1200); // ISO week 52
    assert(client_policy_allow(&pkt,false) && client_policy_allow(&pkt,true));
    us+=60000000;
    assert(!client_policy_allow(&pkt,true));
    assert(act("task","{\"id\":1,\"date\":20261227,\"task\":\"Read\",\"approve\":false}"));
    assert(act("task","{\"id\":1,\"date\":20261226,\"task\":\"Read\",\"approve\":true}"));
    assert(act("task","{\"id\":1,\"date\":20261227,\"task\":\"Other\",\"approve\":true}"));
    write_failure=true;
    assert(act("task",TASK31) && !usage[0].bonus);
    write_failure=false;
    assert(!act("task",TASK31) && usage[0].bonus==30);
    rb27_family_init();tick(20261227,6,1201);
    assert(act("task",TASK31) && usage[0].bonus==30);
    assert(client_policy_allow(&pkt,true));
    char *text=report();
    assert(strstr(text,"\"weekUsed\":2") && strstr(text,"\"done\":true"));
    free(text);
    us+=60000000;
    assert(client_policy_allow(&pkt,false));
    us+=60000000;
    assert(!client_policy_allow(&pkt,false) && !strcmp(rb30_restriction(a),"weekly"));
    assert(act("preview","{\"id\":1,\"date\":20270229,\"minute\":5}"));
    assert(act("preview","{\"id\":1,\"date\":20261228,\"minute\":1440}"));
    preview31(20261227,1210,52,"weekly","weekly");
    slots[0].record.rule.blocked=1;
    preview31(20261228,179,53,"block","none"); // previous Sunday spans both weeks
    slots[0].record.rule.blocked=0;
    policy_record_t saved=slots[0].record;
    slots[0].record.date=20261227;
    slots[0].record.rule.daily=slots[0].record.rule.monthly=1;
    slots[0].record.day_bytes=slots[0].record.month_bytes=POLICY_MIB;
    preview31(20261227,1210,52,"daily","weekly");
    preview31(20261228,179,53,"monthly","none");
    preview31(20270101,600,53,"none","none");
    assert(slots[0].record.day_bytes==POLICY_MIB && slots[0].record.month_bytes==POLICY_MIB);
    slots[0].record=saved;
    preview31(20261228,180,53,"groupHours","groupHours");
    preview31(20270101,599,53,"holiday","holiday");
    preview31(20270101,600,53,"none","none");
    preview31(20270104,1379,1,"groupHours","groupHours");
    preview31(20270104,1380,1,"none","none");
    preview31(20270111,119,2,"none","none");
    preview31(20270111,120,2,"groupHours","groupHours");
    preview31(20270111,1380,2,"groupHours","groupHours");
    assert(!client_policy_allow(&pkt,false) && usage[0].date==20261227);
    tick(20261228,0,179);
    assert(client_policy_allow(&pkt,false));
    assert(!usage[0].bonus && act("task",TASK31));
    tick(20261228,0,180);
    assert(!client_policy_allow(&pkt,false));
    tick(20261229,1,1380);
    assert(client_policy_allow(&pkt,false));
    rb29_family_checkpoint();
    rb27_family_init();
    tick(20261230,2,1380);
    assert(client_policy_allow(&pkt,true));
    tick(20270101,4,600);
    assert(!client_policy_allow(&pkt,false)); // Jan 1 still week 53
    tick(20270104,0,1380);
    assert(client_policy_allow(&pkt,false));
    tick(20270103,6,1380);
    assert(!client_policy_allow(&pkt,false)); // no clock rollback reset
    assert(!act("save",PROFILE31 "\"weekly\":1," DEVICES));
    rb27_family_init();tick(20270105,1,1380);
    assert(!client_policy_allow(&pkt,false)); // edits keep usage
    assert(family.plan[0].alternate && !strcmp(family.plan[0].task,"Read")); // old client
    assert(act("save",BASE31 "\"minutes\":0,\"task\":\"Read\"," DEVICES));
    assert(!act("save",BASE31 "\"minutes\":0,\"task\":\"\",\"even\":null,\"weekly\":1," DEVICES));
    rb27_family_init();tick(20270111,0,1380);
    assert(client_policy_allow(&pkt,false) && client_policy_allow(&pkt,true));
    us+=60000000;
    assert(!client_policy_allow(&pkt,false) && !strcmp(rb30_restriction(a),"weekly"));
    assert(!act("save",PROFILE31 "\"weekly\":0," DEVICES));
    rb27_family_init();tick(20270112,1,1380);
    assert(!nvs_get_blob(1,FAMILY_KEY,NULL,&n) && n==1340);
    assert(!nvs_get_blob(1,USAGE_KEY,NULL,&n) && n==sizeof(usage));
    assert(client_policy_allow(&pkt,false));
    // Restore the portal fixture.
    memcpy(f+30,ap,4);f[26]=ap[0];f[23]=6;
}

static void caps31(void)
{
    rb29_vouchers_reset();
    assert(!act("issue","{\"minutes\":5}"));
    char first[17],second[17];
    strcpy(first,cJSON_GetStringValue(cJSON_GetObjectItem(out,"code")));
    assert(act("issue","{\"minutes\":5,\"cap\":-1}"));
    assert(act("issue","{\"minutes\":5,\"cap\":1.5}"));
    assert(!act("issue","{\"minutes\":5,\"cap\":1}"));
    strcpy(second,cJSON_GetStringValue(cJSON_GetObjectItem(out,"code")));
    char *text=report();
    assert(strstr(text,"\"cap\":1") && !strstr(text,first) && !strstr(text,second));
    free(text);
    guest=true;
    rb27_family_init();rb29_family_event(a,true);
    uint8_t *f=pkt.frame;
    memcpy(f+6,a,6);memcpy(f,a,6);memcpy(f+30,ap,4);f[23]=6;f[37]=80;
    uint32_t peer;
    memcpy(&peer,f+26,4);
    assert(client_policy_allow(&pkt,false) && rb29_redeem(second,peer));
    httpd_req_t req={.host="192.168.4.1",.uri="/",.method=HTTP_GET};
    transport_local=my_ap_ip;transport_peer=peer;
    response[0]=0;
    assert(!rb29_guest_page(&req) && strstr(response,"1024 KiB") && !strstr(response,second));
    uint64_t left=0;
    assert(!rb31_guest_balance(peer+1,&left) && !left);
    assert(rb31_guest_balance(peer,&left) && left==POLICY_MIB);
    assert(!rb29_redeem(first,peer)); // another pass cannot displace a full balance
    f[26]=f[30]=8;pkt.tot_len=1024;
    slots[0].record.rule.blocked=1;
    assert(!client_policy_allow(&pkt,true));
    slots[0].record.rule.blocked=0;
    for(int i=0;i<1023;i++)assert(client_policy_allow(&pkt,i%2));
    pkt.tot_len=1025;
    assert(!client_policy_allow(&pkt,true));
    rb29_family_event(a,false);rb29_family_event(b,true);
    memcpy(f+6,b,6);
    f[26]=f[30]=ap[0];
    assert(client_policy_allow(&pkt,false) && !rb31_guest_balance(peer,&left));
    rb29_family_event(b,false);rb29_family_event(a,true);
    memcpy(f+6,a,6);
    assert(client_policy_allow(&pkt,false));
    pkt.tot_len=1024;f[26]=f[30]=8;
    assert(client_policy_allow(&pkt,true));
    assert(!client_policy_allow(&pkt,false) && rb29_family_dns(peer)==RB29_CAPTIVE);
    response[0]=0;
    assert(!rb29_guest_page(&req) && strstr(response,"limit reached") && strstr(response,"<form"));
    assert(!rb29_redeem(second,peer) && rb29_redeem(first,peer)); // legacy uncapped
    for(int i=0;i<1025;i++)assert(client_policy_allow(&pkt,i%2));
    rb27_family_init();
    assert(!client_policy_allow(&pkt,false));
    guest=false;
    rb27_family_init();
    assert(!act("save",PROFILE31 "\"weekly\":30," DEVICES));
    rb27_family_init();tick(20270113,2,1380);
    assert(client_policy_allow(&pkt,false));
    assert(!act("remove","{\"id\":1}"));
    rb27_family_init();
    size_t n;
    assert(!rb29_family_active() && !nvs_get_blob(1,USAGE_KEY,NULL,&n) && n==sizeof(usage));
}
