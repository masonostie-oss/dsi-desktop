// SPDX-License-Identifier: MIT
//
// Wi-Fi, plain HTTP page fetching and internet time for the desktop.

#ifndef NET_H__
#define NET_H__

#include <stddef.h>
#include <time.h>
#include <nds/ndstypes.h>

#define NET_URL_MAX 512

typedef enum { NET_OFF, NET_CONNECTING, NET_ONLINE, NET_FAILED, NET_SCANNING } net_state_t;

#define NET_SAVED_MAX 8
#define NET_KEY_MAX 64

// A network found by a scan (Settings > Wi-Fi)
typedef struct {
    char ssid[33];
    s16 rssi;            // higher is stronger (dBm on a DSi)
    u8 security;         // 0 open, 1 WEP, 2 WPA (not supported), 3 WPA2
    u8 saved;            // remembered by the desktop
    u8 in_console;       // saved in the DSi's own settings
} net_ap_t;

void net_saved_load(const char *path);   // the desktop's own list, on the SD card
void net_forget(const char *ssid);
int net_is_saved(const char *ssid);
void net_scan_start(void);         // list networks in range (drops a connection)
int net_scan_list(net_ap_t *out, int max);
// Join one now. key = the password typed (remembered once it works), or
// NULL to use a remembered one or the console's own settings.
void net_join(const char *ssid, const char *key);
const char *net_joined_name(void); // the network we're on, "" if unknown

void net_connect(void);            // switch Wi-Fi on and join a saved network
net_state_t net_state(void);       // without moving anything along
net_state_t net_poll(void);        // call every frame while Wi-Fi is in use
const char *net_state_text(void);
void net_off(void);                // before launching something else

int net_fetch(const char *url);    // start loading an http:// page (0 = started)
int net_fetch_busy(void);
int net_fetch_result(void);        // 0 still loading, HTTP code, or <0 error
u32 net_fetch_bytes(void);         // bytes received so far
const char *net_fetch_error(void);
const char *net_final_url(void);   // after redirects
const char *net_content_type(void);
char *net_body(u32 *len);          // the page (NUL-terminated, may be edited)
void net_fetch_cancel(void);

void net_route_url(char *out, size_t n, const char *typed);

int net_time_start(void);          // ask pool.ntp.org for the time
int net_time_result(time_t *utc);  // 0 waiting, 1 got it, -1 failed

#endif // NET_H__
