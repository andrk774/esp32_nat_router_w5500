// The 2.9 radio fixture provides the real policy, a fake clock and a serialized AT worker.
#define FIXED31(period,anchor) "{\"confirm\":true,\"cycleDays\":" period ",\"anchor\":" anchor "," PLANS "}"
#define QUALITY31 "{\"qualitySim\":true,\"simWatch\":true," COMMON30 ",\"plans\":[{\"day\":1024,\"night\":128,\"rate\":10000},{\"day\":512,\"night\":128,\"rate\":5000}]}"
static void cycles31(void)
{
    stats_len=config_len=0;
    rb27_radio_init();
    epoch=1735732800; // 1 Jan 2025 noon
    mock.session=11; mock.slot=1;
    assert(action("save","{\"confirm\":true,\"qualitySim\":1," PLANS "}")==ESP_ERR_INVALID_ARG);
    assert(action("save","{\"confirm\":true,\"simWatch\":null," PLANS "}")==ESP_ERR_INVALID_ARG);
    assert(action("save",FIXED31("29","20250101"))==ESP_ERR_INVALID_ARG);
    assert(action("save",FIXED31("28","20250229"))==ESP_ERR_INVALID_ARG);
    assert(action("save",FIXED31("30","20250101"))==ESP_OK);
    rb27_radio_init();
    tick(64*MIB,false); report();
    assert(ITEM("daysLeft")->valueint==30 && ITEM("anchor")->valueint==20250101);
    assert(PLAN(0,"dayDaily")==32*MIB && PLAN(0,"nightDaily")==512*MIB/30);
    epoch+=29*86400; tick(0,false); report();
    assert(ITEM("daysLeft")->valueint==1 && PLAN(0,"dayDaily")==960*MIB);
    epoch+=86400; tick(0,false); report();
    assert(ITEM("daysLeft")->valueint==30 && PLAN(0,"dayCarry")==960*MIB);
    tick(16*MIB,false);
    rb29_radio_checkpoint();
    assert(action("save",FIXED31("28","20250131"))==ESP_OK);
    rb27_radio_init();
    tick(0,false); report();
    assert(ITEM("daysLeft")->valueint==28 && PLAN(0,"dayUsed")==16*MIB);
    epoch-=86400; tick(MIB,false); report();
    assert(cJSON_IsFalse(ITEM("synced")) && !FIELD(ROW("plans",0),"dayDaily"));
    epoch+=86400; tick(0,false); report();
    assert(PLAN(0,"dayUsed")==17*MIB);
    assert(action("@package","{\"preset\":13,\"session\":11,\"confirm\":true}")==ESP_OK);
    run_worker();
    assert(action("@result","{\"ticket\":41}")==ESP_OK);
    assert(ITEM("localBytes")->valuedouble==(1024+960-17)*MIB);
    assert(ITEM("difference")->valuedouble==(1280.-1024-960+17)*MIB);
    assert(ITEM("planSlot")->valueint==1 && cJSON_IsFalse(ITEM("night")));
    report();
    assert(!ITEM("difference") && PLAN(0,"dayUsed")==17*MIB);
    assert(action("@package","{\"preset\":13,\"session\":11,\"confirm\":true}")==ESP_OK);
    run_worker(); mock.slot=2;
    assert(action("@result","{\"ticket\":41}")==ESP_OK && cJSON_IsFalse(ITEM("success")));
    assert(!ITEM("text") && !ITEM("difference"));
    mock.slot=1;
    // Slot binding applies even if the private request predates clock sync.
    time_t saved_epoch=epoch;
    epoch=0;
    assert(action("@package","{\"preset\":13,\"session\":11,\"confirm\":true}")==ESP_OK);
    run_worker(); mock.slot=2;
    assert(action("@result","{\"ticket\":41}")==ESP_OK && !ITEM("text"));
    mock.slot=1; epoch=saved_epoch;
    // Old clients preserve new options. Returning to calendar mode retains current usage.
    assert(action("save","{\"confirm\":true," PLANS "}")==ESP_OK);
    rb29_radio_checkpoint(); rb27_radio_init(); tick(0,false); report();
    assert(ITEM("cycleDays")->valueint==28);
    assert(action("save",FIXED31("0","0"))==ESP_OK);
    rb29_radio_checkpoint(); rb27_radio_init(); tick(0,false); report();
    assert(ITEM("daysLeft")->valueint==1 && PLAN(0,"dayUsed")==17*MIB);
    // Read the genuine 3.0 settings and account lengths without resetting usage.
    rb29_radio_checkpoint();
    assert(config_len==184 && config_bytes[0]==2);
    assert(stats_len==208 && ((uint8_t *)stats_bytes)[0]==2);
    rb27_radio_init(); tick(0,false); report();
    assert(!config_error && !invalid_record && !ITEM("cycleDays")->valueint);
    assert(!options.watch && !options.quality && PLAN(0,"dayUsed")==17*MIB);
}

static void quality31(void)
{
    stats_len=config_len=0;
    rb27_radio_init();
    epoch=1735732800;
    assert(action("save",QUALITY31)==ESP_OK);
    rb27_radio_init();
    assert(watch_salt && watch_salt[0]);
    rb27_modem_link(true,1,1);
    mock.slot=2; mock.card=21001; mock.rsrp=-89;
    for(int i=0;i<3;i++) tick(MIB,false);
    mock.slot=1; mock.card=11001; mock.rsrp=-118;
    tick(0,false); tick(0,false);
    for(int i=0;i<30;i++) rb29_radio_tick(0,false); // one cached sample
    assert(!worker);
    mock.rsrp=-90; tick(0,false);
    mock.rsrp=-117; tick(0,false); tick(0,false);
    assert(!worker);
    unsigned before=sim_count;
    tick(0,false); assert(worker);
    home=false; run_worker(); assert(sim_count==before);
    home=true;
    for(int i=0;i<4 && !worker;i++) tick(0,false);
    run_worker();
    assert(sim_count==before+1 && accounts.last_auto);
    epoch+=3600; // SNTP jumped ahead while uptime is still in the cooldown
    assert(!cooled(telemetry_clock(epoch)));
    epoch-=3600;
    mock.slot=2; mock.card=21001; mock.rsrp=-89;
    rb27_radio_init();
    for(int i=0;i<3;i++) tick(0,false);
    mock.slot=1; mock.card=11001; mock.rsrp=-120;
    for(int i=0;i<6;i++) tick(0,false);
    assert(!worker); // cooldown survived reboot
    epoch+=1900; uptime+=1900;
    for(int i=0;i<4 && !worker;i++) tick(0,false);
    storage_full=true; run_worker(); storage_full=false;
    assert(sim_count==before+1); // no switch after failed reservation
    rb27_radio_init();
    mock.slot=2; mock.card=21001; mock.rsrp=-90;
    for(int i=0;i<3;i++) tick(0,false);
    mock.slot=1; mock.card=11001; mock.rsrp=-120;
    epoch+=8*3600; uptime+=8*3600;
    for(int i=0;i<5;i++) tick(0,false);
    assert(!worker); // target evidence too old
}

static void replacement31(void)
{
    const char *prefix="+QCCID: 8900000000000000001\r\nOK\r\n";
    assert(modem31_iccid(prefix));
    assert(!modem31_iccid("+QCCID: 123\r\n"));
    assert(!modem31_iccid("+CCID: 8900000000000000001X\r\n"));
    assert(!modem31_iccid("+QCCID: 8900000000000000001\r\n+QCCID: 8900000000000000001\r\n"));
    mock.card=0; tick(0,false);
    reset_output(); rb27_radio_status(out);
    assert(!ITEM("review"));
    mock.card=accounts.card[1]; tick(0,false);
    reset_output(); rb27_radio_status(out);
    assert(ITEM("matchSlot") && ITEM("matchSlot")->valueint==2);
    mock.card=12345678901234ULL; tick(22*MIB,false);
    reset_output(); rb27_radio_status(out);
    assert(ITEM("review") && ITEM("review")->valueint && !ITEM("matchSlot"));
    char *json=cJSON_PrintUnformatted(out);
    assert(!strstr(json,"12345678901234") && !strstr(json,"11001"));
    free(json);
    char request[128];
    snprintf(request,sizeof(request),"{\"session\":11,\"slot\":1,\"confirm\":true,\"review\":%d}",ITEM("review")->valueint);
    assert(action("review","{\"session\":11,\"slot\":1,\"confirm\":true}")!=ESP_OK);
    mock.card++;
    assert(action("review",request)!=ESP_OK); // face another swap between prompt and click
    mock.card--;
    uint64_t used=accounts.sim[0].total;
    storage_full=true;
    assert(action("review",request)!=ESP_OK);
    assert(accounts.card[0]!=mock.card);
    storage_full=false;
    rb29_radio_checkpoint();
    assert(action("review",request)==ESP_OK);
    rb27_radio_init(); tick(0,false);
    reset_output(); rb27_radio_status(out);
    assert(!ITEM("review") && accounts.sim[0].total==used);
}

static void limits31(void)
{
    stats_len=config_len=0;
    rb27_radio_init();
    epoch=1735732800;
    assert(action("save","{\"confirm\":true,\"budget\":3775,\"cycleDays\":28,\"anchor\":20250101," PLANS "}")==ESP_OK);
    rb27_radio_init();
    assert(!watch_salt);
    tick(512*MIB,false);
    assert(rb30_spend_denied());
    assert(action("save",FIXED31("30","20250101"))==ESP_OK);
    rb27_radio_init(); tick(0,false);
    assert(rb30_spend_denied());
    rb29_radio_checkpoint();
    config_bytes[0]=99;
    rb27_radio_init(); tick(0,false); rb29_radio_checkpoint();
    assert(config_error && accounts.days==30 && rb30_spend_denied());
    config_bytes[0]=3;
    rb27_radio_init();
    epoch+=29*86400; tick(0,false);
    assert(rb30_spend_denied() && !worker);
    epoch+=86400; tick(0,false);
    assert(!rb30_spend_blocked());
    epoch+=60*86400; tick(0,false); report();
    assert(!PLAN(0,"dayCarry")); // skipped a complete cycle

    stats_len=config_len=0;
    rb27_radio_init();
    assert(action("save",QUALITY31)==ESP_OK);
    rb27_radio_init();
    mock.slot=2; mock.card=777; mock.rsrp=-104;
    for(int i=0;i<3;i++) tick(MIB,false);
    mock.slot=1; mock.card=888; mock.rsrp=-115;
    for(int i=0;i<5;i++) tick(MIB,false);
    assert(!worker); // only an 11 dB advantage
    mock.rsrp=-94; rb27_modem_link(true,0,1);
    options.reserve[0]=100;
    for(int i=0;i<4;i++) tick(MIB,false);
    assert(!worker); // active reserve cannot trigger a quality switch
    options.reserve[0]=0;
    trial=true;
    for(int i=0;i<3;i++) tick(MIB,false);
    assert(!worker);
    trial=false;
    tick(0,false);
    assert(worker); // stable signal but repeated failed probes
    mock.session++;
    unsigned before=sim_count;
    run_worker();
    assert(sim_count==before); // interrupted session
}

static void radio31(void)
{
    cycles31();
    quality31();
    replacement31();
    limits31();
}
