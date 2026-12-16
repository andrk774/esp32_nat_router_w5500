/* Decode the 3GPP TS 27.007 replies returned by modem_at. */
#pragma once

#include <stdio.h>
#include <string.h>

static inline int modem_csq_dbm(int rssi)
{
    return rssi >= 0 && rssi <= 31 ? -113 + 2 * rssi : -999;
}

static inline void modem_parse_cops(const char *response, char *operator_name, size_t op_len,
                                    char *network, size_t net_len)
{
    static const char *const technology[] = {
        "GSM", "GSM Compact", "UMTS", "EDGE", "HSDPA", "HSUPA", "HSPA", "LTE",
        "EC-GSM-IoT", "NB-IoT", "LTE (5GC)", "5G NR", "NG-RAN", "LTE + NR",
    };
    if (operator_name && op_len) operator_name[0] = '\0';
    if (network && net_len) network[0] = '\0';

    /* +COPS: <mode>[,<format>,"<oper>"[,<AcT>]] */
    const char *line = strstr(response, "+COPS:");
    if (!line) return;
    char name[64], quote;
    unsigned act;
    int fields = sscanf(line, "+COPS: %*1u , %*1u , \"%63[^\"\r\n]%c , %3u", name, &quote, &act);
    if (fields < 2 || quote != '"') return;
    if (operator_name && op_len) snprintf(operator_name, op_len, "%s", name);
    if (network && net_len && fields == 3 && act < sizeof(technology) / sizeof(technology[0])) {
        snprintf(network, net_len, "%s", technology[act]);
    }
}
