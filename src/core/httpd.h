/* The phone pages: a tiny HTTP server on the TV's network address, port 8099, only while a screen has
   asked for it (15 min after the last ask it goes away). It serves only a few pages behind a random token:
   the search page (what is typed reaches the app), the TMDB key page and the Trakt id page. It runs on its own thread;
   everything here is for the main thread. */
#ifndef SB_HTTPD_H
#define SB_HTTPD_H
#include <stddef.h>

#define HTTPD_PORT 8099

/* on (or kept on) for 15 more minutes; the pages take the app's current language. 0 = the port is taken */
int httpd_start(void);
/* the address to put in a QR: "http://<LAN IP>:8099/t/<token><suffix>" (suffix "", "/tmdb", "/trakt");
   0 (and "") when the TV has no network address. Starts the server. */
int httpd_url(const char *suffix, char *out, size_t cap);
/* "Logs over the network" on / off (main thread, at launch and when the setting changes): on, the server stays up with
   no idle end and GET /t/<token>/logs answers with the scrubbed log; off, that path is a 404 and the usual idle end
   applies */
void httpd_net_logs(int on);
/* the address as shown under a code, the token hidden ("/t/••••") */
void httpd_url_shown(const char *url, char *out, size_t cap);
/* text typed on the phone: the latest sequence number; when it is past `since`, the text (at most 80
   characters) is copied out */
int httpd_typed(int since, char *out, size_t cap);
/* how many times a code has been opened on a phone (the pages, not what they send): a
   screen keeps the count from when it showed its code, a higher one = scanned */
unsigned httpd_hits(void);
/* the key page's "Save": called on the server thread with the key as typed; 1 = TMDB accepted it and it is
   kept. Set by the TMDB module. */
void httpd_set_key_handler(int (*fn)(const char *key));
/* the Collections page ("/collections"): an export checked and waiting, for the main thread to free; "" = remove them;
 * NULL = nothing */
char *httpd_take_collections(void);
/* the same for the Trakt page's Save (the Trakt module): 1 = Trakt accepted the client id */
void httpd_set_trakt_handler(int (*fn)(const char *key));
/* the Camera page ("/camera"): a camera typed on the phone (name, stream address, the camera account's user and
   password) and saved to the TV. Taken by the main thread (core/cameras.c); 1 when there was one */
typedef struct {
  char name[48], addr[240], user[48], pass[64];
} HttpdCamera;
int httpd_take_camera(HttpdCamera *out);
/* Home Assistant ("Settings > Cameras > Home Assistant"): with a key (32 hex digits) the server stays up and takes
   POST /ha/<key>/show (camera=<name>&seconds=30&sound=0) and POST /ha/<key>/hide; "" turns it off and both are 404.
   The phone page "/homeassistant" has the lines to paste there. Main thread. */
void httpd_ha(const char *key);
/* the cameras it may name, one per line: any other name is answered 404 */
void httpd_ha_names(const char *lines);
typedef struct {
  char name[48];
  int secs, sound, hide;
} HttpdAlert;
/* the last thing it asked, once; one that waited over 10 s (the app was away) is dropped. 1 when there was one */
int httpd_take_alert(HttpdAlert *out);
#endif
