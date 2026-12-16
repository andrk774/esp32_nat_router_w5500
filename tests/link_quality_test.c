#include <assert.h>
#include <stdio.h>
#include "../main/link_quality.h"

static void measurements(void)
{
    link_history_t history = {0};
    link_quality_t q = quality_read(&history, false);
    assert(!q.up && q.samples == 0);
    assert(q.latency == -1 && q.loss == -1 && q.stability == -1);

    /* No local resources for a probe is not a failed connection. */
    quality_probe(&history, -1, -1, 0);
    quality_observe(&history, -1);
    q = quality_read(&history, true);
    assert(q.up && q.samples == 0 && q.stability == -1);

    quality_probe(&history, 0, 0, 950);
    quality_observe(&history, 0);
    q = quality_read(&history, true);
    assert(q.latency == -1 && q.loss == 100 && q.stability == 0);

    quality_probe(&history, 1, 0, 19);
    quality_probe(&history, 1, 1, 22);
    quality_observe(&history, 1);
    q = quality_read(&history, true);
    assert(q.samples == 3 && q.loss == 33 && q.latency == 21);
    assert(q.stability == 50 && q.service.success == 1);

    for (unsigned i = 0; i < 10; i++) quality_probe(&history, 1, 1, 80);
    q = quality_read(&history, true);
    assert(q.samples == 12 && q.loss == 0 && q.latency == 70);

    /* Never switch based on probes for an old lease. Keep recent downtime. */
    quality_reconnect(&history);
    q = quality_read(&history, true);
    assert(!q.samples && q.loss == -1 && q.latency == -1);
    assert(!q.service.success && q.stability == 50);
    for (unsigned i = 0; i < 59; i++) quality_observe(&history, 1);
    assert(quality_read(&history, true).stability == 100);
}

static void smart_selection(void)
{
    link_history_t a = {0}, b = {0};
    link_quality_t q[2];
    for (int i = 1; i <= 3; i++) {
        quality_probe(&a, 1, 1, 220);
        quality_probe(&b, 1, 1, 45);
        q[0] = quality_read(&a, true);
        q[1] = quality_read(&b, true);
        assert(smart_link(0, q, 90) == (i == 3 ? 1 : 0));
    }
    assert(smart_link(0, q, 59) == 0);
    assert(smart_link(1, q, 90) == 1);

    /* A modest improvement on mobile is not worth changing the default route. */
    q[0].latency = 60;
    assert(smart_link(0, q, 90) == 0);
    assert(smart_link(1, q, 90) == 0);
    assert(smart_link(1, q, 20) == 1);

    q[0].loss = 30;
    assert(smart_link(0, q, 90) == 1);
    q[0].loss = 0;
    q[0].stability = 60;
    q[1].stability = 100;
    assert(smart_link(0, q, 90) == 1);

    /* A fast standby with a broken DNS resolver is not usable. */
    quality_probe(&b, 1, 0, 5);
    q[1] = quality_read(&b, true);
    assert(smart_link(0, q, 90) == 0);
    for (int i = 1; i <= 3; i++) {
        quality_probe(&a, 0, 0, 0);
        q[0] = quality_read(&a, true);
        assert(smart_link(0, q, 90) == 0);
    }
    quality_probe(&b, 1, 1, 45);
    q[1] = quality_read(&b, true);
    assert(smart_link(0, q, 5) == 1);

    q[0].up = false;
    assert(smart_link(0, q, 0) == 1);
    q[1].up = false;
    assert(smart_link(1, q, 0) == -1);
    q[0].up = true;
    assert(smart_link(1, q, 0) == 0);
}

static void intermittent_outages(void)
{
    link_history_t a = {0}, b = {0};
    link_quality_t q[2];
    for (int i = 0; i < 3; i++) {
        quality_probe(&a, 1, 1, 110);
        quality_probe(&b, 1, 1, 55);
    }
    q[0] = quality_read(&a, true);
    q[1] = quality_read(&b, true);
    assert(smart_link(0, q, 70) == 0);
    assert(smart_link(1, q, 70) == 1);

    /* A single failure must not defeat the hold-down. A sustained DNS
     * outage must fail over even when TCP probes still succeed. */
    quality_probe(&a, 0, 0, 0);
    q[0] = quality_read(&a, true);
    assert(smart_link(0, q, 70) == 0);
    quality_probe(&a, 1, 1, 10);
    for (int i = 1; i <= 3; i++) {
        quality_probe(&a, 1, 0, 10);
        q[0] = quality_read(&a, true);
        assert(smart_link(0, q, 5) == (i == 3 ? 1 : 0));
    }
    quality_probe(&b, -1, -1, 0);
    q[1] = quality_read(&b, true);
    assert(smart_link(0, q, 70) == 0);
}

static void channel_advice(void)
{
    char ssid[33];
    uint8_t name[33] = "Сеть 🔒";
    scan_ssid(ssid, name);
    assert(!strcmp(ssid, "Сеть 🔒"));
    memset(name, 'a', sizeof(name));
    scan_ssid(ssid, name);
    assert(strlen(ssid) == 32);
    /* Arbitrary SSID bytes must not corrupt the dashboard JSON document. */
    name[2] = 0xff;
    name[31] = 0xe3;
    scan_ssid(ssid, name);
    assert(ssid[2] == '?' && ssid[31] == '?' && !ssid[32]);

    channel_load_t load = {0};
    /* Avoid a disruptive channel change if all candidates are equivalent. */
    assert(best_channel(&load, 1, 11, 6) == 6);
    channel_observe(&load, 6, -42);
    channel_observe(&load, 2, -50);
    channel_observe(&load, 11, -85);
    channel_observe(&load, 11, -88);
    /* One loud overlapping signal outweighs two faint co-channel signals. */
    assert(best_channel(&load, 1, 11, 6) == 11);
    assert(best_channel(&load, 1, 9, 6) == 1);
    assert(best_channel(&load, 3, 7, 6) == 6);
    assert(best_channel(&load, 12, 2, 6) == 0);
    channel_observe(&load, 10, -30);
    assert(best_channel(&load, 1, 13, 11) == 1);
}

int main(void)
{
    ping_window_t window = {0};
    assert(packet_loss(&window) == -1);
    record_ping(&window, false);
    assert(packet_loss(&window) == 100);
    record_ping(&window, true);
    assert(packet_loss(&window) == 50);
    for (int i=2; i<QUALITY_ROUNDS; ++i) record_ping(&window, true);
    assert(packet_loss(&window) == 8);
    record_ping(&window, true);
    assert(packet_loss(&window) == 0);
    measurements();
    smart_selection();
    intermittent_outages();
    channel_advice();
    puts("Link quality, smart WAN and channel recommendation tests passed");
    return 0;
}
