#pragma once
// Called only after opening a single POST on the selected interface.
// Count the server's acknowledgement in the elapsed time, since writes to
// a TCP socket alone measure buffering on the device.
enum { RB30_UPLOAD_BYTES=256*1024 };
static int rb30_upload(esp_http_client_handle_t c,int64_t deadline)
{
    static const char zeros[1024]={0};
    int64_t start=esp_timer_get_time();
    for (unsigned sent=0;sent<RB30_UPLOAD_BYTES;sent+=sizeof(zeros)) {
        if (!sample_fresh() || esp_timer_get_time()>=deadline ||
            esp_http_client_write(c,zeros,sizeof(zeros))!=sizeof(zeros)) return -2;
    }
    if (!sample_fresh() || esp_timer_get_time()>=deadline ||
        esp_http_client_fetch_headers(c)<0) return -2;
    int status=esp_http_client_get_status_code(c);
    int64_t end=esp_timer_get_time();
    if (status<200 || status>=300 || end<=start || end>deadline) return -2;
    return (int)(8000LL*RB30_UPLOAD_BYTES/(end-start));
}
