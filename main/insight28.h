/* Bounded SoftAP history and trusted MAC labels. All storage is caller-owned. */
#pragma once
#include "policy_core.h"

enum { CLIENT_EVENTS = 128, CLIENT_LABELS = 16, CLIENT_ICONS = 9,
       CLIENT_EPOCH = 1704067200, CLIENT_WINDOW = 30*86400 };
typedef struct {
    uint32_t time; // Seconds since boot until first synchronization, then UTC.
    uint8_t mac[6], joined, alerted;
} client_event_t;
typedef struct { uint32_t count; client_event_t rows[CLIENT_EVENTS]; } client_book_t;
typedef struct { uint8_t mac[6], icon; char name[49]; } client_label_t;
typedef struct { client_label_t entries[CLIENT_LABELS]; } client_labels_t;

// Keep UTC records private while the clock is unavailable. Unsynchronized
// records are never checkpointed because their boot reference would be lost.
static inline bool client_sync(client_book_t *book,uint32_t now,uint32_t uptime)
{
    unsigned count=0;
    bool dirty=false;
    for(unsigned i=0;i<book->count;i++) {
        client_event_t e=book->rows[i];
        if(e.time<CLIENT_EPOCH) {
            if(e.time>uptime || uptime-e.time>=CLIENT_WINDOW) continue;
            if(now>=CLIENT_EPOCH) {
                e.time=now-(uptime-e.time);
                if(e.time<CLIENT_EPOCH) continue;
                dirty=true;
            }
        }
        if(now>=CLIENT_EPOCH && (now<e.time || now-e.time>=CLIENT_WINDOW)) continue;
        if(count!=i || dirty) book->rows[count]=e;
        count++;
    }
    if(book->count!=count) {
        dirty=true;
        memset(book->rows+count,0,(book->count-count)*sizeof(client_event_t));
        book->count=count;
    }
    return dirty;
}

static inline bool client_append(client_book_t *book,const uint8_t mac[6],bool joined,
                                 bool known,uint32_t now,uint32_t uptime)
{
    client_sync(book,now,uptime);
    uint32_t when=now>=CLIENT_EPOCH ? now : uptime;
    bool alert=joined && !known;
    for(unsigned i=book->count;alert && i>0;i--) {
        const client_event_t *prev=&book->rows[i-1];
        if(prev->alerted && when>=prev->time && when-prev->time<900 &&
           !memcmp(mac,prev->mac,6)) alert=false;
    }
    if(book->count==CLIENT_EVENTS) {
        memmove(book->rows,book->rows+1,(CLIENT_EVENTS-1)*sizeof(client_event_t));
        book->count--;
    }
    client_event_t *e=&book->rows[book->count++];
    *e=(client_event_t){.time=when,.joined=joined,.alerted=alert};
    memcpy(e->mac,mac,6);
    return alert;
}

static inline bool client_known(const client_labels_t *labels,const uint8_t mac[6])
{
    for(unsigned i=0;i<CLIENT_LABELS;i++)
        if(!memcmp(labels->entries[i].mac,mac,6)) return true;
    return false;
}

// Validate the complete UTF-8 string before storage and JSON serialization.
static inline bool client_label_valid(const char *name)
{
    if(!name || strlen(name)>=sizeof(((client_label_t *)0)->name)) return false;
    const uint8_t *s=(const uint8_t *)name;
    while(*s) {
        uint8_t c=*s++;
        if(c<32 || c==127) return false;
        if(c<128) continue;
        if(c<194 || c>244 || (c==224 && *s<160) || (c==237 && *s>=160) ||
           (c==240 && *s<144) || (c==244 && *s>=144)) return false;
        for(unsigned n=c>=240?3:c>=224?2:1;n;n--)
            if((*s++ & 192)!=128) return false;
    }
    return true;
}

static inline bool client_set_label(client_labels_t *labels,const uint8_t mac[6],
                                    const char *name,unsigned icon,bool remove)
{
    if(!policy_valid_mac(mac) || icon>=CLIENT_ICONS || !client_label_valid(name)) return false;
    client_label_t *slot=NULL;
    for(unsigned i=0;i<CLIENT_LABELS;i++) {
        client_label_t *item=&labels->entries[i];
        if(!memcmp(item->mac,mac,6)) {slot=item;break;}
        if(!slot && !policy_valid_mac(item->mac)) slot=item;
    }
    if(!slot) return false;
    memset(slot,0,sizeof(*slot));
    if(!remove) {
        memcpy(slot->mac,mac,6);
        slot->icon=icon;
        memcpy(slot->name,name,strlen(name));
    }
    return true;
}
