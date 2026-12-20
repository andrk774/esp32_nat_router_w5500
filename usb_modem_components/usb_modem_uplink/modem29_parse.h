#pragma once
#include "modem27_parse.h"

// Only use an unambiguous, complete ICCID reply. The pointer never
// outlives the private AT buffer.
static inline const char *modem31_iccid(const char *reply)
{
    const char *a=strstr(reply,"+QCCID:"), *b=strstr(reply,"+CCID:");
    const char *p=a ? a : b;
    if (!p || (a && b) || (p!=reply && p[-1]!='\n') ||
        strstr(p+1,"+QCCID:") || strstr(p+1,"+CCID:")) return NULL;
    p+=a ? 7 : 6;
    p+=strspn(p," \t");
    size_t n=strspn(p,"0123456789");
    return n>=18 && n<=20 && !strncmp(p,"89",2) && !strncmp(p+n,"\r\n",2) ? p : NULL;
}

// Recognize only the zero-based Quectel dialect. Some modules number
// slots 1,2. A lone read of "1" cannot tell those conventions apart.
static inline const char *modem29_qdsim(const char *reply)
{
    const char *p=strstr(reply,"+QDSIM:");
    if (!p || (p!=reply && p[-1]!='\n') || strstr(p+1,"+QDSIM:")) return "";
    p+=7;
    return p+strspn(p," \t");
}

static inline bool modem29_dual(const char *reply)
{
    const char *s=modem29_qdsim(reply);
    return !strncmp(s,"(0,1)\r\n",7) || !strncmp(s,"(0-1)\r\n",7);
}

static inline unsigned modem29_slot(const char *reply)
{
    const char *s=modem29_qdsim(reply);
    return !strncmp(s,"0\r\n",3) ? 1 : !strncmp(s,"1\r\n",3) ? 2 : 0;
}

// Report the hottest valid sensor on multi-probe models.
static inline bool modem29_temperature(const char *reply, modem27_radio_t *r)
{
    r->temperature_valid=false;
    for (const char *p=reply; (p=strstr(p,"+QTEMP:")); p+=7) {
        if (p!=reply && p[-1]!='\n') continue;
        const char *end=strstr(p,"\r\n");
        if (!end) break;
        int prefix=0, size=0, value;
        sscanf(p,"+QTEMP: \"%*40[^\"\r\n]\" , %n",&prefix);
        const char *v=p+(prefix ? prefix : 7);
        v+=strspn(v," \t");
        if (sscanf(v,*v=='"' ? "\"%4d\"%n" : "%4d%n",&value,&size)!=1 ||
            !size || v+size!=end || value< -40 || value>125) continue;
        if (!r->temperature_valid || value>r->temperature) r->temperature=value;
        r->temperature_valid=true;
    }
    return r->temperature_valid;
}

// QCAINFO reports a configured but deactivated SCC as state 1.
// A PCC by itself is a valid report with no active aggregation.
static inline bool modem29_ca(const char *reply, modem27_radio_t *r)
{
    r->ca_count=0;
    for (const char *p=reply; (p=strstr(p,"+QCAINFO:")); p+=9) {
        if (p!=reply && p[-1]!='\n') continue;
        char role[4], tail;
        unsigned band, state;
        if (sscanf(p,"+QCAINFO: \"%3[A-Z]\" , %*6u , %*3u , \"LTE BAND %2u\" , %1u%c",
                   role,&band,&state,&tail)!=4 || !band || band>88 ||
            (tail!=',' && tail!='\r')) continue;
        if (!strcmp(role,"PCC")) {
            if (r->ca_count) { r->ca_count=0; return false; }
        } else if (strcmp(role,"SCC") || state!=2 || !r->ca_count) continue;
        if (r->ca_count<sizeof(r->ca)) r->ca[r->ca_count++]=band;
    }
    return r->ca_count!=0;
}

// An operator may list several unrelated packages in a single response.
// Never add these together or use arbitrary network text to switch SIMs.
static inline bool modem29_data(const char *text, uint64_t *bytes)
{
    static const char *const units[]={"MB","Mb","mb","МБ","Мб","мб","GB","Gb","gb","ГБ","Гб","гб"};
    const char *digits="0123456789";
    bool found=false;
    for (const char *p=text; *p;) {
        if (*p<'0' || *p>'9') { ++p; continue; }
        const char *start=p;
        size_t n=strspn(p,digits);
        p+=n;
        size_t fraction=0;
        if (*p=='.' || *p==',') fraction=strspn(++p,digits);
        p+=fraction;
        p+=strspn(p," \t");
        for (unsigned i=0;i<sizeof(units)/sizeof(units[0]);++i) {
            size_t len=strlen(units[i]);
            if (strncmp(p,units[i],len) || (p[len] && !strchr(" \t\r\n,.;:!?)",p[len]))) continue;
            if (found || n>6 || fraction>3 || (start>text && strchr("+-.,",start[-1])) ||
                (!fraction && (start[n]=='.' || start[n]==','))) return false;
            uint64_t value=0, scale=1;
            for (size_t j=0;j<n;j++) value=value*10+start[j]-'0';
            for (size_t j=0;j<fraction;j++) {
                value=value*10+start[n+1+j]-'0';
                scale*=10;
            }
            *bytes=(value<<(i<6 ? 20 : 30))/scale;
            found=true;
            break;
        }
    }
    return found;
}

static inline bool modem29_tariff(const char *text)
{
    // Basic case folding for Latin and Cyrillic SMS. This is only a prompt
    // for the reader to verify the notice with their provider.
    char line[MODEM27_TEXT];
    if (strlen(text)>=sizeof(line)) return false;
    strcpy(line,text);
    for (unsigned char *p=(unsigned char *)line;*p;++p) {
        if (*p>='A' && *p<='Z') *p+='a'-'A';
        if (*p==0xd0 && p[1]>=0x90 && p[1]<=0xaf) {
            if (p[1]>=0xa0) { *p=0xd1; p[1]-=0x20; }
            else p[1]+=0x20;
            ++p;
        }
    }
    return (strstr(line,"тариф") || strstr(line,"абонентск") || strstr(line,"абонплат") ||
            strstr(line,"plan") || strstr(line,"tariff")) &&
           (strstr(line,"измен") || strstr(line,"повыш") || strstr(line,"новые услов") ||
            strstr(line,"смен") || strstr(line,"составит") || strstr(line,"change") ||
            strstr(line,"increase"));
}
