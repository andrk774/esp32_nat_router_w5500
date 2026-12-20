#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../usb_modem_components/usb_modem_uplink/modem27_parse.h"

static void registration(void)
{
    modem27_radio_t r = {0};
    assert(modem28_registration("\r\n+CEREG: 2,1,\"0A12\",\"01ADCDEF\",7\r\nOK\r\n", &r)==1);
    assert(r.cell && r.cell_id==0x1adcdef);
    assert(modem28_registration("+CEREG: 0,5\r\n", &r)==5 && !r.cell);
    assert(modem28_registration("+CEREG: 0,3\r\n", &r)==3);
    // URCs, malformed and ambiguous replies never unlock the home-only gate.
    const char *bad[]={"OK\r\n","+CEREG: 1\r\n","+CEREG: 5,\"0123\"\r\n","+CEREG: 0,11\r\n",
        "+CEREG: 0,1", "+CEREG: 0,1X\r\n","X+CEREG: 0,1\r\n",
        "+CEREG: 0,1\r\n+CEREG: 5\r\n"};
    for(unsigned i=0;i<sizeof(bad)/sizeof(*bad);++i) assert(modem28_registration(bad[i], &r)<0);
    assert(modem28_qeng("+QENG: \"servingcell\",\"NOCONN\",\"LTE\",\"FDD\",250,01,01ABCDEF,0,1850,3,5,5,1DA0,-84,-12,-60,8\r\n",&r));
    assert(r.sector && r.cell_id==0x1abcdef && !r.pci && r.earfcn==1850);
    assert(!strcmp(r.plmn,"25001"));
    assert(!modem28_qeng("+QENG: \"servingcell\",\"SEARCH\"\r\n",&r));
    assert(!modem28_qeng("+QENG: \"servingcell\",\"NOCONN\",\"LTE\",\"FDD\",250,01,01ABCDEF,504,1850,3\r\n",&r));
    assert(!modem28_qeng("+QENG: \"servingcell\",\"NOCONN\",\"LTE\",\"FDD\",250,01,1ABCDEF0,1,1850,3\r\n",&r));
    assert(!modem28_qeng("+QENG: \"servingcell\",\"NOCONN\",\"LTE\",\"FDD\",250,01,01ABCDEF,1,999999,3\r\n",&r));
    assert(!strcmp(modem28_apn("25001"),"internet.mts.ru"));
    assert(!strcmp(modem28_apn("MeGaFon"),"internet"));
    assert(!strcmp(modem28_apn("25099"),"internet.beeline.ru"));
    assert(!strcmp(modem28_apn("t2"),"internet.tele2.ru"));
    r.registration=5;
    assert(!modem28_detect(&r)); // visited MNC is never a home APN source
    r.registration=1;
    strcpy(r.carrier,"YOTA");
    assert(!strcmp(modem28_detect(&r),"internet.yota"));
    assert(!modem28_apn("250011") && !modem28_apn("") && !modem28_apn("MTS foreign"));
}

static void mvno(void)
{
    modem27_radio_t r={.registration=1,.carrier="25020",.plmn="25020"};
    assert(!modem30_mvno(&r));
    strcpy(r.carrier,"Tinkoff Mobile Plus");
    assert(!modem30_mvno(&r));
    strcpy(r.carrier,"tinkoff mobile");
    assert(modem30_mvno(&r) && !strcmp(modem28_detect(&r),"m.tinkoff"));
    strcpy(r.carrier,"t2");
    r.spn=modem30_spn("+CRSM: 144,0,\"0054696E6B6F6666204D6F62696C65FFFF\"\r\nOK\r\n");
    assert(r.spn && modem30_mvno(&r) && !strcmp(modem28_detect(&r),"m.tinkoff"));
    r.registration=5;
    assert(!modem28_detect(&r));
    assert(!modem30_spn("+CRSM: 144,0,\"0054696E6B6F6666204D6F62696C65\"\r\n"));
    assert(!modem30_spn("+CRSM: 144,0,\"0054696E6B6F6666204D6F62696C65FF11\"\r\n"));
    assert(!modem30_spn("+CRSM: 144,0,\"0054696E6B6F6666204D6F62696C65FFFF\"\r\n+CRSM: 0\r\n"));
    assert(!modem30_spn("+CRSM: 145,0,\"0054696E6B6F6666204D6F62696C65FFFF\"\r\n"));
}
static void sms(void)
{
    char pdu[MODEM28_PDU];
    // SMSC default, SMS-SUBMIT, signed E.164 BCD destination, UCS2. CMGS excludes SMSC length.
    assert(modem28_submit("+12345678901","Я!",pdu)==17);
    assert(!strcmp(pdu,"0001000B912143658709F1000804042F0021\032"));
    assert(modem28_submit("+12345678","A",pdu)==13);
    assert(!strcmp(pdu,"0001000891214365870008020041\032"));
    char msg[72];
    memset(msg,'X',71);
    msg[71]=0;
    assert(!modem28_submit("+123456789012345",msg,pdu));
    msg[70]=0;
    assert(modem28_submit("+123456789012345",msg,pdu)==155);
    assert(strlen(pdu)==313);
    const char *bad[]={"","\r\n","\x1a","\033","😀","\xc0\x80","\xc2","\xed\xa0\x80","\xe0\x80\xb1"};
    for(unsigned i=0;i<sizeof(bad)/sizeof(*bad);++i) assert(!modem28_submit("+1234567890",bad[i],pdu));
    const char *phones[]={"12345678901","+1234","+01234567890","+1234567890123456","+12345678\rATD",NULL};
    for(unsigned i=0;i<sizeof(phones)/sizeof(*phones);++i) assert(!modem28_submit(phones[i],"test",pdu));
    assert(!modem28_submit("+1234567890",NULL,pdu));
}

int main(void)
{
    registration();
    mvno();
    sms();
    puts("Modem 2.8 LTE registration, APN and UCS2 SMS tests passed");
}
