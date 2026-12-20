/* Host integration with the existing mock NVS and a disposable certificate. */
static char notice[160];
static bool signed_allowed,access_trial;
bool rb_trial_pending(void) { return access_trial; }
bool rb28_update_permitted(bool plain) { assert(!plain); return signed_allowed; }
void rb_notice(const char *message) { snprintf(notice,sizeof(notice),"%s",message); }

static esp_err_t change(const char *op,const char *json)
{
    cJSON *in=cJSON_Parse(json), *out=cJSON_CreateObject();
    assert(in);
    esp_err_t err=rb27_access_action(op,in,out);
    cJSON_Delete(in);
    cJSON_Delete(out);
    return err;
}
static char *access_json(void)
{
    cJSON *obj=cJSON_CreateObject();
    rb27_access_status(obj);
    char *s=cJSON_PrintUnformatted(obj);
    cJSON_Delete(obj);
    return s;
}
static void access29(void)
{
    const char *admin="test-only-admin", *ip="192.0.2.8";
    char one[33],two[33],employee[33];
    /* Simulate the v1 NVS size. Migration preserves the previous role. */
    assert(!change("observer","{\"password\":\"test-only-observer\"}"));
    find_key("roles")->len=112;
    find_key("roles")->data[0]=1;
    rb27_access_init();
    assert(rb_access_ready() && rb_access_observer());
    assert(!change("observerOff","{}"));
    assert(find_key("roles")->len==112); /* older firmware can still read it */
    assert(!change("observer","{\"password\":\"test-only-observer\"}"));
    assert(rb_access_signin("admin",ip,admin,NULL,one)==RB_ADMIN);
    assert(rb_access_signin("admin","192.0.2.9",admin,NULL,two)==RB_ADMIN);
    assert(strcmp(one,two));
    assert(rb_access_resume(one,"192.0.2.9",true)==RB_NONE);
    assert(rb_access_resume(one,ip,true)==RB_ADMIN);
    char *s=access_json();
    assert(strstr(s,"192.0.2.9") && strstr(s,"\"current\":true") && !strstr(s,one));
    cJSON_free(s);
    assert(change("security","{\"idle\":0,\"allow\":[]}"));
    assert(change("security","{\"idle\":1,\"allow\":[\"192.0.2.9\"]}"));
    assert(change("security","{\"idle\":1,\"allow\":[\"192.0.2.8\",\"192.0.2.02\"]}"));
    assert(!change("security","{\"idle\":1,\"allow\":[\"192.0.2.8\"]}"));
    assert(rb_access_resume(two,"192.0.2.9",true)==RB_NONE);
    assert(rb_access_signin("admin","192.0.2.9",admin,NULL,two)==RB_NONE);
    now+=59000000;
    assert(rb_access_resume(one,ip,false)==RB_ADMIN);
    now+=1000000;
    assert(rb_access_resume(one,ip,true)==RB_NONE);
    assert(rb_access_signin("admin",ip,admin,NULL,one)==RB_ADMIN);
    now+=59000000;
    assert(rb_access_resume(one,ip,true)==RB_ADMIN);
    now+=59000000;
    assert(rb_access_resume(one,ip,true)==RB_ADMIN);
    assert(change("staff","{\"id\":1,\"grants\":8,\"password\":\"test-only-staff\"}"));
    assert(change("staff","{\"id\":1,\"grants\":1,\"password\":\"test-only-admin\"}"));
    assert(!change("staff","{\"id\":1,\"grants\":1,\"password\":\"test-only-staff\"}"));
    assert(change("staff","{\"id\":2,\"grants\":1,\"password\":\"test-only-staff\"}"));
    assert(rb_access_signin("staff1",ip,"test-only-staff",NULL,employee)==RB_STAFF1);
    assert(rb_access_resume(employee,ip,true)==RB_STAFF1);
    assert(rb_access_granted(RB_STAFF1,"diagnose"));
    assert(!rb_access_granted(RB_STAFF1,"restartModem"));
    assert(!rb_access_granted(RB_STAFF1,"save"));
    assert(rb_access_resume(one,ip,true)==RB_ADMIN);
    assert(!change("staffOff","{\"id\":1}"));
    assert(rb_access_resume(employee,ip,true)==RB_NONE);
    assert(rb_access_signin("observer",ip,"test-only-observer",NULL,two)==RB_OBSERVER);
    assert(rb_access_resume(one,ip,true)==RB_ADMIN);
    assert(!change("logoutAll","{}"));
    assert(rb_access_resume(one,ip,true)==RB_NONE);
    assert(rb_access_resume(two,ip,true)==RB_NONE);
    rb27_access_init();
    assert(!rb_access_peer("192.0.2.9"));
    assert(rb_access_signin("admin",ip,admin,NULL,one)==RB_ADMIN);
    epoch=2000000000;
    cJSON *in=cJSON_Parse("{\"code\":\"279037\"}"), *out=cJSON_CreateObject();
    assert(!rb27_access_action("begin",in,out));
    assert(rb_access_signin("admin",ip,admin,NULL,two)==RB_ADMIN);
    assert(rb27_access_action("totp",in,out)==ESP_ERR_INVALID_STATE);
    assert(rb_access_resume(one,ip,true)==RB_ADMIN);
    assert(!rb27_access_action("totp",in,out));
    assert(rb_access_resume(two,ip,true)==RB_NONE);
    assert(rb_access_resume(one,ip,true)==RB_ADMIN);
    const char *codes=field(out,"codes");
    assert(codes && strlen(codes)==8*21-1);
    char first[21]={0}, second[21]={0};
    memcpy(first,codes,20);
    memcpy(second,codes+21,20);
    assert(strcmp(first,second));
    cJSON_Delete(in);
    cJSON_Delete(out);
    s=access_json();
    assert(strstr(s,"\"remaining\":8") && !strstr(s,first));
    cJSON_free(s);
    epoch=0;
    assert(rb_access_signin("admin",ip,"wrong",first,one)==RB_NONE);
    write_error=true;
    assert(rb_access_signin("admin",ip,admin,first,one)==RB_NONE);
    write_error=false;
    assert(rb_access_signin("admin",ip,admin,first,one)==RB_ADMIN);
    rb27_access_init();
    assert(rb_access_signin("admin",ip,admin,first,one)==RB_NONE);
    assert(rb_access_signin("admin",ip,admin,second,one)==RB_ADMIN);
    write_error=true;
    in=cJSON_CreateObject();
    out=cJSON_CreateObject();
    assert(rb27_access_action("recovery",in,out)!=ESP_OK);
    assert(!field(out,"codes"));
    write_error=false;
    assert(!rb27_access_action("recovery",in,out));
    memcpy(first,field(out,"codes"),20);
    cJSON_Delete(in);
    cJSON_Delete(out);
    assert(change("totpOff","{}"));
    assert(rb_access_signin("admin",ip,admin,second,one)==RB_NONE);
    for (int i=0;i<20;i++) if (first[i]>='a' && first[i]<='f') first[i]-=32;
    assert(rb_access_signin("admin",ip,admin,first,one)==RB_ADMIN);
    assert(!change("totpOff","{}"));
    assert(!rb_access_totp());
    assert(!change("security","{\"idle\":30,\"allow\":[]}"));
    rb_access_audit(ip,"admin","access","security");
    assert(strstr(notice,"access.security") && !strstr(notice,admin));
    access_trial=true;
    notice[0]=0;
    rb_access_audit(ip,"admin","router","save");
    assert(!notice[0] && find_key("pending")->len);
    rb_access_flush_notice();
    assert(!notice[0]);
    access_trial=false;
    rb_access_flush_notice();
    assert(strstr(notice,"router.save") && !find_key("pending")->len);
    notice[0]=0;
    rb_access_flush_notice();
    assert(!notice[0]);
    assert(!change("security","{\"idle\":120,\"allow\":[]}"));
    assert(rb_access_signin("admin",ip,admin,NULL,two)==RB_ADMIN);
    rb_access_logout(false);
    assert(rb_access_resume(two,ip,true)==RB_NONE);
    for (int i=1;i<=12;i++) {
        now+=3600000000LL;
        assert(rb_access_resume(one,ip,true)==(i<12 ? RB_ADMIN : RB_NONE));
    }
    rb27_access_reset();
    rb27_access_init();
    epoch=2000000000;
    now=0;
    puts("Single-use recovery, migration, concurrent sessions, idle timeout, peers and grants passed");
}
static void service29(void)
{
    const char *reply="{\"module\":\"family\",\"op\":\"answer\",\"id\":\"0123456789abcdef\",\"approve\":true}";
    assert(!allowed(true,reply));
    // A v2 record can contain nonzero tail padding, which must never become consent.
    test_record_t *legacy=find_key("roles");
    assert(legacy->len==656 && legacy->data[0]==2);
    legacy->data[650]=1;
    for (int grant=0;grant<2;grant++) {
        if (grant) assert(!change("family","{\"enabled\":true}"));
        rb27_access_init();
        assert(allowed(true,reply)==grant);
        cJSON *status=cJSON_Parse("{\"family\":{\"profiles\":[\"private\"],\"requests\":["
            "{\"id\":\"0123456789abcdef\",\"profile\":1,\"minutes\":30,\"left\":60,\"mac\":\"private\"}]}}");
        rb_access_limit_status(true,status);
        char *limited=cJSON_PrintUnformatted(status);
        assert(!strstr(limited,"private") && !!strstr(limited,"family")==grant &&
               !!strstr(limited,"0123456789abcdef")==grant);
        cJSON_free(limited);
        cJSON_Delete(status);
    }
    assert(!allowed(true,"{\"module\":\"family\",\"op\":\"bonus\",\"id\":1}"));
    assert(!allowed(true,"{\"module\":\"family\",\"op\":\"answer\",\"id\":\"0123456789abcdef\",\"approve\":0}"));
    assert(!allowed(true,"{\"module\":\"family\",\"op\":\"answer\",\"id\":\"0123456789abcdef\",\"approve\":true,\"profile\":1}"));
    assert(!allowed(true,"{\"module\":\"family\",\"op\":\"answer\",\"id\":\"0123456789abcdeX\",\"approve\":true}"));
    assert(!change("token","{}") && !allowed(true,reply)); // rotation clears grant
    assert(!change("family","{\"enabled\":true}"));
    assert(!change("family","{\"enabled\":false}") && !allowed(true,reply));
    rb_tls_pair_t pair;
    assert(!rb_access_pair(&pair));
    const char *install="{\"module\":\"update\",\"op\":\"install\",\"tag\":\"v2.9.0\",\"allowUnsigned\":false}";
    assert(!allowed(true,install));
    assert(change("fleet","{\"enabled\":true}"));
    signed_allowed=true;
    assert(!allowed(true,install));
    assert(!change("fleet","{\"enabled\":true}"));
    assert(allowed(true,install));
    assert(!allowed(true,"{\"module\":\"update\",\"op\":\"enroll\"}"));
    assert(!allowed(true,"{\"module\":\"update\",\"op\":\"install\",\"tag\":\"\",\"allowUnsigned\":false}"));
    assert(!allowed(true,"{\"module\":\"update\",\"op\":\"install\",\"tag\":\"v2.9.0\",\"allowUnsigned\":true}"));
    signed_allowed=false;
    assert(!allowed(true,install));
    for (int share=0;share<=1;share++) {
        cJSON *status=cJSON_Parse("{\"update\":{\"version\":\"2.8.0\",\"forbidden\":1},"
              "\"health\":{\"heapMin\":23000,\"forbidden\":1},"
              "\"sensors\":{\"lat\":52,\"lon\":6,\"caseOpen\":false,\"forbidden\":1}}");
        cJSON_AddBoolToObject(cJSON_GetObjectItem(status,"sensors"),"shareGps",share);
        rb_access_limit_status(true,status);
        char *s=cJSON_PrintUnformatted(status);
        assert(strstr(s,"version") && strstr(s,"heapMin") && strstr(s,"caseOpen"));
        assert(!strstr(s,"forbidden") && !!strstr(s,"lat")==share && !!strstr(s,"lon")==share);
        cJSON_free(s);
        cJSON_Delete(status);
    }
    char *s=access_json();
    assert(strstr(s,"\"certWarning\":true"));
    cJSON_free(s);
    assert(expiry_epoch(&(mbedtls_x509_time){2024,3,1,0,0,0})==1709251200);
    int64_t before=epoch;
    epoch=cert_expires-30*86400-1;
    assert(!cert_warning());
    epoch++;
    assert(cert_warning());
    epoch=0;
    assert(!cert_warning());
    epoch=before;
    cJSON *state=cJSON_Parse("{\"quality\":[{\"mode\":\"eth\",\"latency\":20,\"forbidden\":1}],\"ota\":\"valid\",\"wanVerified\":true}");
    rb_access_limit_status(false,state);
    s=cJSON_PrintUnformatted(state);
    assert(strstr(s,"latency") && strstr(s,"ota") && !strstr(s,"forbidden"));
    assert(cJSON_IsTrue(cJSON_GetObjectItem(state,"wanVerified")));
    cJSON_Delete(state);
    state=cJSON_Parse("{\"health\":{\"boots\":13,\"forbidden\":42}}");
    rb_access_limit_status(true,state);
    cJSON *telemetry=cJSON_GetObjectItem(state,"health");
    assert(cJSON_GetNumberValue(cJSON_GetObjectItem(telemetry,"boots"))==13);
    assert(!cJSON_GetObjectItem(telemetry,"forbidden"));
    cJSON_free(s);
    cJSON_Delete(state);
    puts("Signed-only opt-in service scope, telemetry redaction and certificate warning passed");
}
