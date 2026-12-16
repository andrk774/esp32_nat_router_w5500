#include <assert.h>
#include <string.h>
#include "../usb_modem_components/usb_modem_uplink/modem_status.h"

int main(void)
{
    assert(modem_csq_dbm(0) == -113);
    assert(modem_csq_dbm(17) == -79);
    assert(modem_csq_dbm(31) == -51);
    assert(modem_csq_dbm(-1) == -999);
    assert(modem_csq_dbm(32) == -999);
    assert(modem_csq_dbm(99) == -999);

    char carrier[32] = "", network[16] = "";
    modem_parse_cops("\r\n+COPS: 0,0,\"My Network\",7\r\nOK\r\n",
                     carrier, sizeof(carrier), network, sizeof(network));
    assert(!strcmp(carrier, "My Network") && !strcmp(network, "LTE"));

    modem_parse_cops("+COPS: 0, 2, \"25001\", 11", carrier, 4, network, sizeof(network));
    assert(!strcmp(carrier, "250") && !strcmp(network, "5G NR"));
    modem_parse_cops("+COPS: 0,0,\"Carrier\"", carrier, sizeof(carrier), network, sizeof(network));
    assert(!strcmp(carrier, "Carrier") && !network[0]);
    modem_parse_cops("+COPS: 0,0,\"Carrier\",99", NULL, 0, network, sizeof(network));
    assert(!network[0]);
    modem_parse_cops("+COPS: 0,0,\"truncated", carrier, sizeof(carrier), NULL, 0);
    assert(!carrier[0]);
    modem_parse_cops("+COPS: 2", carrier, sizeof(carrier), network, sizeof(network));
    assert(!carrier[0] && !network[0]);
    modem_parse_cops("ERROR", carrier, sizeof(carrier), network, sizeof(network));
    assert(!carrier[0] && !network[0]);
    return 0;
}
