#include "core/httpd.h"
#include "core/collections.h"
#include "core/app.h"
#include "core/i18n.h"
#include "core/applog.h"
#include "core/logseal.h"
#include "platform/plat.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <time.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <pthread.h>
#include <poll.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/time.h>

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0 /* the Mac: SO_NOSIGPIPE on each socket instead */
#endif
#define IDLE_SEC (15 * 60)
#define COL_MAX (2 * 1024 * 1024) /* an export (the size of the largest seen is 185 KB) */
#define MAX_REQ 4096 /* a request line and its headers; anything longer is not one of ours */
#define MAX_CONN 8
#define CAM_NAMES_MAX 1024 /* every camera's name, a line each (12 of 47 bytes at most) */

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static int alive, stopReq, nconn, netLogs;
static double deadline; /* netLogs: the "Logs over the network" setting, pushed by the main thread (store_get is not for
                           this thread) */
static char tok[17];
static char haKey[33]; /* (under mu, as the rest) Home Assistant's key, "" = off */
static char haNames[CAM_NAMES_MAX];
static HttpdAlert haPend;
static int haHas;
static double haAt;
static struct {
  int seq;
  char text[400];
} typed;
static unsigned hits;
static int (*keyFn)(const char *key), (*traktFn)(const char *key);

/* the pages speak the app's language: its translations of these, taken when a screen asks for the server
   (the server thread never reads the dictionaries, which a language change rebuilds) */
static const char *PK[] = {
  "Search on TV",
  "Search on your TV",
  "What you type shows up on the TV as you type.",
  "Film or series",
  "Sent",
  "Can\xe2\x80\x99t reach the TV",
  "Titles and descriptions",
  "Titles and descriptions in your language",
  "Paste your TMDB API key (or API Read Access Token). Get one at",
  "It stays on your TV.",
  "API key",
  "Save",
  "Checking\xe2\x80\xa6",
  "Saved. You can close this page.",
  "TMDB didn\xe2\x80\x99t accept this key.",
  "Ratings and reviews",
  "Ratings and reviews from Trakt",
  "Paste your Trakt Client ID. To get one:",
  "open",
  "sign in, then Settings \xe2\x80\xba Your API Apps \xe2\x80\xba New Application. Any name; as the redirect URI paste",
  "then Save and copy the Client ID.",
  "Client ID",
  "Trakt didn\xe2\x80\x99t accept this id.",
  "Add a camera",
  "Camera name",
  "Stream address",
  "Camera account user",
  "Camera account password",
  "Use the camera account made in the Tapo app. It is not your Tapo login. It stays on your TV.",
  "The TV did not accept this camera.",
  "Enter the stream address.",
  "The TV did not get all of it. Try again.",
  "The TV did not answer. Go back to the app, keep this card open, and tap Save again."
};
#define NPK (int)(sizeof PK / sizeof PK[0])
static struct {
  char lang[8];
  int rtl;
  char *t[NPK];
} str;

static double mono(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec + ts.tv_nsec / 1e9;
}
static void make_token(void) {
  if (tok[0])
    return;
  const char *t = getenv("SB_PHONE_TOKEN"); /* tests only: a known token */
  if (t && strlen(t) == 16 && strspn(t, "0123456789abcdef") == 16) {
    snprintf(tok, sizeof tok, "%s", t);
    return;
  }
  unsigned char b[8] = { 0 };
  if (!plat_random(b, 8)) {
    unsigned long long x =
        (unsigned long long)time(NULL) ^ ((unsigned long long)getpid() << 32) ^ (unsigned long long)(mono() * 1e9);
    for (int i = 0; i < 8; i++) {
      x ^= x << 13;
      x ^= x >> 7;
      x ^= x << 17;
      b[i] = (unsigned char)x;
    }
  }
  for (int i = 0; i < 8; i++)
    snprintf(tok + i * 2, 3, "%02x", b[i]);
}
static void take_strings(void) {
  pthread_mutex_lock(&mu);
  snprintf(str.lang, sizeof str.lang, "%s", i18n_lang());
  str.rtl = i18n_rtl();
  for (int i = 0; i < NPK; i++) {
    free(str.t[i]);
    const char *v = T(PK[i]);
    size_t n = strlen(v);
    if (n > 300 * 4)
      n = 300 * 4;
    str.t[i] = malloc(n + 1);
    memcpy(str.t[i], v, n);
    str.t[i][n] = 0;
  }
  pthread_mutex_unlock(&mu);
}
static const char *pt(const char *k) {
  for (int i = 0; i < NPK; i++)
    if (!strcmp(PK[i], k))
      return str.t[i] && *str.t[i] ? str.t[i] : k;
  return k;
}

/* ---- a growing text buffer ---------------------------------------------------------------------- */
typedef struct {
  char *p;
  size_t n, cap;
} Buf;
static void b_put(Buf *b, const char *s, size_t n) {
  if (b->n + n + 1 > b->cap) {
    b->cap = (b->n + n + 1) * 2;
    b->p = realloc(b->p, b->cap);
  }
  memcpy(b->p + b->n, s, n);
  b->n += n;
  b->p[b->n] = 0;
}
static void b_s(Buf *b, const char *s) {
  b_put(b, s, strlen(s));
}
static void hx(Buf *b, const char *s) { /* HTML text and attributes */
  for (; *s; s++) {
    switch (*s) {
    case '&':
      b_s(b, "&amp;");
      break;
    case '<':
      b_s(b, "&lt;");
      break;
    case '>':
      b_s(b, "&gt;");
      break;
    case '"':
      b_s(b, "&quot;");
      break;
    default:
      b_put(b, s, 1);
    }
  }
}
static void js(Buf *b, const char *s) { /* a JavaScript string literal; "<" escaped so no text can close the script */
  b_s(b, "\"");
  for (; *s; s++) {
    unsigned char c = (unsigned char)*s;
    char e[8];
    if (c == '"' || c == '\\') {
      e[0] = '\\';
      e[1] = (char)c;
      b_put(b, e, 2);
    } else if (c == '<')
      b_s(b, "\\u003c");
    else if (c < 0x20) {
      snprintf(e, sizeof e, "\\u%04x", c);
      b_s(b, e);
    } else
      b_put(b, s, 1);
  }
  b_s(b, "\"");
}

/* ---- the pages (as the helper served them) ----------------------------------------------------- */
static void head(Buf *b, const char *title) {
  b_s(b, "<!doctype html><html lang=\"");
  hx(b, str.lang);
  b_s(b, "\" dir=\"");
  b_s(b, str.rtl ? "rtl" : "ltr");
  b_s(b, "\"><head><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">");
  /* the page in the app's accent (the colour chosen in Settings) */
  char acc[8], acc2[8], accR[24];
  snprintf(acc, sizeof acc, "#%06x", (unsigned)(ACC & 0xffffff));
  snprintf(acc2, sizeof acc2, "#%06x", (unsigned)(ACC2 & 0xffffff));
  snprintf(accR, sizeof accR, "%u,%u,%u", (unsigned)((ACC >> 16) & 255), (unsigned)((ACC >> 8) & 255),
           (unsigned)(ACC & 255));
  b_s(b, "<title>");
  hx(b, title);
  b_s(b, "</title><style>:root{--a:");
  b_s(b, acc);
  b_s(b, ";--a2:");
  b_s(b, acc2);
  b_s(b, ";--ar:");
  b_s(b, accR);
  b_s(b,
      "}body{margin:0;background:#0c0b11;color:#fff;font:17px -apple-system,Segoe UI,Roboto,\"Noto Sans Arabic\",Tahoma,sans-serif;display:flex;flex-direction:column;align-items:center;padding:52px 20px;text-align:center}"
      "h1{font-size:22px;margin:0 0 6px}p{margin:0 0 24px;color:#a9a3c0;max-width:520px;line-height:1.5}a{color:var(--a2)}input{width:100%;max-width:520px;box-sizing:border-box;font-size:19px;padding:16px 18px;border-radius:14px;border:2px solid var(--a);background:#16131f;color:#fff;outline:none}"
      "button{margin-top:14px;font-size:18px;font-weight:700;padding:14px 34px;border:0;border-radius:14px;background:var(--a);color:#fff}small{margin-top:14px;color:#a9a3c0}"
      /* the TV's two soft glows behind the page, slowly turning; sending, they sweep up towards the TV */
      "body{position:relative;overflow-x:hidden;min-height:100vh;box-sizing:border-box}body>*{position:relative;z-index:1}"
      ".g{position:fixed;z-index:0;width:120vmax;height:95vmax;border-radius:50%;pointer-events:none;background:radial-gradient(closest-side,rgba(var(--ar),.42),rgba(var(--ar),0));will-change:transform}"
      "#g1{left:-62vmax;top:-48vmax;animation:o1 70s linear infinite}#g2{right:-62vmax;bottom:-48vmax;opacity:.8;animation:o2 90s linear infinite}"
      "@keyframes o1{0%{transform:rotate(0) translate(6vmax,0)}100%{transform:rotate(360deg) translate(6vmax,0)}}@keyframes o2{0%{transform:rotate(0) translate(-6vmax,0)}100%{transform:rotate(-360deg) translate(-6vmax,0)}}"
      "#w{position:fixed;inset:0;z-index:0;pointer-events:none}"
      ".go #w{animation:up .7s cubic-bezier(.3,.7,.3,1)}@keyframes up{0%{transform:none;opacity:1}45%{transform:translateY(-14vh) scale(1.06);opacity:.55}100%{transform:none;opacity:1}}"
      "</style></head><body><div id=\"w\"><div class=\"g\" id=\"g1\"></div><div class=\"g\" id=\"g2\"></div></div>");
}
static void search_page(Buf *b) {
  head(b, pt("Search on TV"));
  b_s(b, "<h1>");
  hx(b, pt("Search on your TV"));
  b_s(b, "</h1><p>");
  hx(b, pt("What you type shows up on the TV as you type."));
  b_s(b, "</p>");
  b_s(b, "<input id=\"q\" autofocus autocomplete=\"off\" placeholder=\"");
  hx(b, pt("Film or series"));
  b_s(b,
      "\"><small id=\"s\"></small><script>"
      "var q=document.getElementById(\"q\"),s=document.getElementById(\"s\"),t=null;function send(){var x=new XMLHttpRequest();x.open(\"GET\",location.pathname+\"/q?text=\"+encodeURIComponent(q.value));"
      "var d=document.body;d.classList.remove(\"go\");void d.offsetWidth;d.classList.add(\"go\");" /* the glows sweep up
                                                                                                      towards the TV */
      "x.onload=function(){s.textContent=");
  js(b, pt("Sent"));
  b_s(b, ";};x.onerror=function(){s.textContent=");
  js(b, pt("Can\xe2\x80\x99t reach the TV"));
  b_s(b,
      ";};x.send();}"
      "setTimeout(function(){document.body.classList.add(\"go\");},250);" /* opened: the glows sweep up once, towards
                                                                             the TV */
      "q.addEventListener(\"input\",function(){clearTimeout(t);t=setTimeout(send,250);});q.addEventListener(\"keydown\",function(e){if(e.keyCode===13){clearTimeout(t);send();q.blur();}});</script></body></html>");
}
static void tmdb_page(Buf *b) {
  head(b, pt("Titles and descriptions"));
  b_s(b, "<h1>");
  hx(b, pt("Titles and descriptions in your language"));
  b_s(b, "</h1><p>");
  hx(b, pt("Paste your TMDB API key (or API Read Access Token). Get one at"));
  b_s(b,
      " <a href=\"https://www.themoviedb.org/settings/api\" target=\"_blank\" rel=\"noopener\" dir=\"ltr\">themoviedb.org/settings/api</a>. ");
  hx(b, pt("It stays on your TV."));
  b_s(b, "</p>");
  b_s(b, "<input id=\"k\" dir=\"ltr\" autocomplete=\"off\" autocapitalize=\"off\" spellcheck=\"false\" placeholder=\"");
  hx(b, pt("API key"));
  b_s(b, "\"><button id=\"b\">");
  hx(b, pt("Save"));
  b_s(b,
      "</button><small id=\"s\"></small><script>"
      "var k=document.getElementById(\"k\"),s=document.getElementById(\"s\");document.getElementById(\"b\").onclick=function(){s.textContent=");
  js(b, pt("Checking\xe2\x80\xa6"));
  b_s(b,
      ";var x=new XMLHttpRequest();"
      "x.open(\"GET\",location.pathname+\"/set?key=\"+encodeURIComponent(k.value.trim()));x.onload=function(){s.textContent=x.status===204?");
  js(b, pt("Saved. You can close this page."));
  b_s(b, ":");
  js(b, pt("TMDB didn\xe2\x80\x99t accept this key."));
  b_s(b, ";};"
         "x.onerror=function(){s.textContent=");
  js(b, pt("Can\xe2\x80\x99t reach the TV"));
  b_s(b, ";};x.send();};</script></body></html>");
}
static void trakt_page(Buf *b) {
  head(b, pt("Ratings and reviews"));
  b_s(b, "<h1>");
  hx(b, pt("Ratings and reviews from Trakt"));
  b_s(b, "</h1><p>");
  hx(b, pt("Paste your Trakt Client ID. To get one:"));
  b_s(b, " ");
  hx(b, pt("open"));
  b_s(b,
      " <a href=\"https://trakt.tv/oauth/applications/new\" target=\"_blank\" rel=\"noopener\" dir=\"ltr\">trakt.tv/oauth/applications</a>, ");
  hx(b,
     pt("sign in, then Settings \xe2\x80\xba Your API Apps \xe2\x80\xba New Application. Any name; as the redirect URI paste"));
  b_s(b, " <code dir=\"ltr\">urn:ietf:wg:oauth:2.0:oob</code>, ");
  hx(b, pt("then Save and copy the Client ID."));
  b_s(b, " ");
  hx(b, pt("It stays on your TV."));
  b_s(b, "</p>");
  b_s(b, "<input id=\"k\" dir=\"ltr\" autocomplete=\"off\" autocapitalize=\"off\" spellcheck=\"false\" placeholder=\"");
  hx(b, pt("Client ID"));
  b_s(b, "\"><button id=\"b\">");
  hx(b, pt("Save"));
  b_s(b,
      "</button><small id=\"s\"></small><script>"
      "var k=document.getElementById(\"k\"),s=document.getElementById(\"s\");document.getElementById(\"b\").onclick=function(){s.textContent=");
  js(b, pt("Checking\xe2\x80\xa6"));
  b_s(b,
      ";var x=new XMLHttpRequest();"
      "x.open(\"GET\",location.pathname+\"/set?key=\"+encodeURIComponent(k.value.trim()));x.onload=function(){s.textContent=x.status===204?");
  js(b, pt("Saved. You can close this page."));
  b_s(b, ":");
  js(b, pt("Trakt didn\xe2\x80\x99t accept this id."));
  b_s(b, ";};"
         "x.onerror=function(){s.textContent=");
  js(b, pt("Can\xe2\x80\x99t reach the TV"));
  b_s(b, ";};x.send();};</script></body></html>");
}

/* Camera: its name, stream address and the camera account, typed on the phone and saved to the TV (POST /camera/set) */
static void camera_page(Buf *b) {
  head(b, pt("Add a camera"));
  b_s(b, "<h1>");
  hx(b, pt("Add a camera"));
  b_s(b, "</h1><p>");
  hx(b, pt("Use the camera account made in the Tapo app. It is not your Tapo login. It stays on your TV."));
  b_s(b, "</p>");
  b_s(b, "<input id=\"n\" autocomplete=\"off\" placeholder=\"");
  hx(b, pt("Camera name"));
  b_s(b, "\"><input id=\"a\" dir=\"ltr\" autocomplete=\"off\" autocapitalize=\"off\" spellcheck=\"false\" placeholder=\"");
  hx(b, pt("Stream address"));
  b_s(b, " (e.g. 192.168.1.50)\" style=\"margin-top:12px\"><input id=\"u\" dir=\"ltr\" autocomplete=\"off\" autocapitalize=\"off\" spellcheck=\"false\" placeholder=\"");
  hx(b, pt("Camera account user"));
  b_s(b, "\" style=\"margin-top:12px\"><input id=\"p\" type=\"password\" dir=\"ltr\" autocomplete=\"off\" autocapitalize=\"off\" placeholder=\"");
  hx(b, pt("Camera account password"));
  b_s(b, "\" style=\"margin-top:12px\"><button id=\"b\">");
  hx(b, pt("Save"));
  b_s(b,
      "</button><small id=\"s\"></small><script>"
      "var s=document.getElementById(\"s\");function v(i){return document.getElementById(i).value.trim();}"
      "document.getElementById(\"b\").onclick=function(){s.textContent=");
  js(b, pt("Checking\xe2\x80\xa6"));
  b_s(b, ";var x=new XMLHttpRequest();x.open(\"POST\",location.pathname+\"/set\");x.timeout=20000;"
         "x.setRequestHeader(\"Content-Type\",\"application/x-www-form-urlencoded\");"
         "x.onload=function(){var r=x.responseText;s.textContent=x.status===204?");
  js(b, pt("Saved. You can close this page."));
  b_s(b, ":r===\"empty\"?");
  js(b, pt("Enter the stream address."));
  b_s(b, ":r===\"short\"?");
  js(b, pt("The TV did not get all of it. Try again."));
  b_s(b, ":");
  js(b, pt("The TV did not accept this camera."));
  b_s(b, ";};x.ontimeout=function(){s.textContent=");
  js(b, pt("The TV did not answer. Go back to the app, keep this card open, and tap Save again."));
  b_s(b, ";};x.onerror=function(){s.textContent=");
  js(b, pt("Can\xe2\x80\x99t reach the TV"));
  b_s(b, ";};x.send(\"name=\"+encodeURIComponent(v(\"n\"))+\"&addr=\"+encodeURIComponent(v(\"a\"))+\"&user=\"+encodeURIComponent(v(\"u\"))"
         "+\"&pass=\"+encodeURIComponent(document.getElementById(\"p\").value));};</script></body></html>");
}
static void reply(int fd, int code, const char *extra, const char *body, size_t blen);
static void qparam(const char *q, const char *name, char *out, size_t cap);
static void clean_text(const char *in, char *out, size_t cap);
static HttpdCamera camPend; /* (under mu) a camera the phone saved, waiting for the main thread */
static int camHas;
#define CAM_BODY_MAX 2048
static void camera_bad(int fd, int code, const char *why) {
  fprintf(stderr, "[httpd] camera: refused (%d, %s)\n", code, why);
  reply(fd, code, "Content-Type: text/plain\r\n", why, strlen(why));
}
static void camera_set(int fd, const char *got, size_t have, long want) {
  if (want <= 0 || want > CAM_BODY_MAX) {
    camera_bad(fd, want > 0 ? 413 : 400, want > 0 ? "big" : "short");
    return;
  }
  char t[CAM_BODY_MAX + 1];
  size_t n = have > (size_t)want ? (size_t)want : have;
  memcpy(t, got, n);
  while (n < (size_t)want) {
    ssize_t r = recv(fd, t + n, (size_t)want - n, 0);
    if (r < 0 && errno == EINTR)
      continue;
    if (r <= 0)
      break;
    n += (size_t)r;
  }
  t[n] = 0;
  if (n != (size_t)want) { /* the rest of the body never came (the phone stopped, or the connection dropped) */
    camera_bad(fd, 400, "short");
    return;
  }
  HttpdCamera c;
  memset(&c, 0, sizeof c);
  char raw[300];
  qparam(t, "name", raw, sizeof raw);
  clean_text(raw, c.name, sizeof c.name);
  qparam(t, "addr", c.addr, sizeof c.addr);
  qparam(t, "user", c.user, sizeof c.user);
  qparam(t, "pass", c.pass, sizeof c.pass);
  /* the address: spaces and control characters are not part of one (a keyboard's autocorrect adds them), so they are
     dropped, not refused; the account's user and password are kept exactly as typed, and only control characters
     (which no keyboard types) make them refused */
  size_t o = 0;
  for (size_t i = 0; c.addr[i]; i++)
    if ((unsigned char)c.addr[i] > 0x20 && (unsigned char)c.addr[i] != 0x7f)
      c.addr[o++] = c.addr[i];
  c.addr[o] = 0;
  const char *fields[2] = { c.user, c.pass };
  for (int i = 0; i < 2; i++)
    for (const char *p = fields[i]; *p; p++)
      if ((unsigned char)*p < 0x20) {
        camera_bad(fd, 400, "control");
        return;
      }
  if (!c.addr[0]) {
    camera_bad(fd, 400, "empty");
    return;
  }
  pthread_mutex_lock(&mu);
  camPend = c;
  camHas = 1;
  pthread_mutex_unlock(&mu);
  fprintf(stderr, "[httpd] camera: taken in (%zu bytes)\n", n);
  reply(fd, 204, NULL, NULL, 0);
}
int httpd_take_camera(HttpdCamera *out) {
  pthread_mutex_lock(&mu);
  int has = camHas;
  if (has)
    *out = camPend;
  camHas = 0;
  memset(&camPend, 0, sizeof camPend);
  pthread_mutex_unlock(&mu);
  return has;
}

/* ---- Home Assistant ---- */
static int lan_ip(char *out, size_t cap);
static int ha_on(const char *v) {
  return !strcmp(v, "1") || !strcasecmp(v, "true") || !strcasecmp(v, "on") || !strcasecmp(v, "yes");
}
/* the key, compared in a time that does not tell how much of it was right */
static int ha_key_ok(const char *p) {
  unsigned char d = 0;
  int n = 0;
  pthread_mutex_lock(&mu);
  if (strlen(haKey) == 32 && strlen(p) >= 32) {
    for (; n < 32; n++)
      d |= (unsigned char)(haKey[n] ^ p[n]);
  }
  pthread_mutex_unlock(&mu);
  return n == 32 && !d;
}
/* (under mu) the camera of that name as the list has it, in any case of its letters; 0 when there is none */
static int ha_find(const char *want, char *out, size_t cap) {
  for (const char *l = haNames; *l;) {
    size_t n = strcspn(l, "\n");
    if (n && n == strlen(want) && !strncasecmp(l, want, n)) {
      snprintf(out, cap, "%.*s", (int)n, l);
      return 1;
    }
    l += n + (l[n] == '\n');
  }
  return 0;
}
static void ha_request(int fd, int hide, const char *got, size_t have, long want) {
  HttpdAlert a;
  memset(&a, 0, sizeof a);
  a.hide = hide;
  if (!hide) {
    if (want <= 0 || want > 512) {
      reply(fd, want > 0 ? 413 : 400, NULL, NULL, 0);
      return;
    }
    char t[513], raw[200], v[16];
    size_t n = have > (size_t)want ? (size_t)want : have;
    memcpy(t, got, n);
    while (n < (size_t)want) {
      ssize_t r = recv(fd, t + n, (size_t)want - n, 0);
      if (r < 0 && errno == EINTR)
        continue;
      if (r <= 0)
        break;
      n += (size_t)r;
    }
    t[n] = 0;
    if (n != (size_t)want) {
      reply(fd, 400, NULL, NULL, 0);
      return;
    }
    qparam(t, "camera", raw, sizeof raw);
    qparam(t, "seconds", v, sizeof v);
    a.secs = v[0] ? atoi(v) : 30;
    a.secs = a.secs < 5 ? 5 : a.secs > 300 ? 300 : a.secs;
    qparam(t, "sound", v, sizeof v);
    a.sound = ha_on(v);
    pthread_mutex_lock(&mu);
    int ok = ha_find(raw, a.name, sizeof a.name);
    pthread_mutex_unlock(&mu);
    if (!ok) {
      static const char no[] = "no camera of that name in Origin";
      reply(fd, 404, "Content-Type: text/plain\r\n", no, sizeof no - 1);
      return;
    }
  }
  pthread_mutex_lock(&mu);
  haPend = a;
  haHas = 1;
  haAt = mono();
  pthread_mutex_unlock(&mu);
  reply(fd, 204, NULL, NULL, 0);
}
int httpd_take_alert(HttpdAlert *out) {
  pthread_mutex_lock(&mu);
  int has = haHas && mono() - haAt < 10;
  if (has)
    *out = haPend;
  haHas = 0;
  pthread_mutex_unlock(&mu);
  return has;
}
void httpd_ha(const char *key) {
  int on = key && strlen(key) == 32 && strspn(key, "0123456789abcdef") == 32;
  pthread_mutex_lock(&mu);
  snprintf(haKey, sizeof haKey, "%s", on ? key : "");
  haHas = 0;
  pthread_mutex_unlock(&mu);
  if (on)
    httpd_start();
}
void httpd_ha_names(const char *lines) {
  pthread_mutex_lock(&mu);
  snprintf(haNames, sizeof haNames, "%s", lines ? lines : "");
  pthread_mutex_unlock(&mu);
}
/* (under mu) the page with the lines for Home Assistant: the two commands, then an example that uses them */
static void ha_page(Buf *b) {
  char ip[64], url[160];
  lan_ip(ip, sizeof ip);
  snprintf(url, sizeof url, "http://%s:%d/ha/%s", ip[0] ? ip : "TV-ADDRESS", HTTPD_PORT, haKey);
  head(b, "Home Assistant");
  b_s(b, "<style>textarea{width:100%;max-width:680px;box-sizing:border-box;font:13px/1.5 ui-monospace,Menlo,Consolas,monospace;"
         "padding:14px;border-radius:14px;border:1px solid #3a3550;background:#16131f;color:#fff;white-space:pre;overflow-x:auto}"
         "h2{font-size:18px;margin:34px 0 8px}ul{margin:0;padding:0;list-style:none;color:#fff}</style>"
         "<h1>Home Assistant</h1><p>Home Assistant can show one of these cameras in the corner of the TV while Origin is open.</p><ul>");
  char first[48] = "Front Door";
  int nth = 0;
  for (const char *l = haNames; *l;) {
    size_t n = strcspn(l, "\n");
    char nm[48];
    snprintf(nm, sizeof nm, "%.*s", (int)n, l);
    if (n) {
      if (!nth++)
        snprintf(first, sizeof first, "%s", nm);
      b_s(b, "<li>");
      hx(b, nm);
      b_s(b, "</li>");
    }
    l += n + (l[n] == '\n');
  }
  b_s(b, nth ? "</ul>" : "</ul><p>No cameras yet. Add one in Settings &rsaquo; Cameras first.</p>");
  b_s(b, "<h2>1. Add to configuration.yaml</h2><p>Then restart Home Assistant. If the file already has a rest_command "
         "section, add only the indented lines to it.</p><textarea id=\"a\" rows=\"11\" readonly spellcheck=\"false\">");
  hx(b, "rest_command:\n  origin_show_camera:\n    url: \"");
  hx(b, url);
  hx(b, "/show\"\n    method: post\n    content_type: \"application/x-www-form-urlencoded\"\n    payload: \"camera={{ camera | "
        "urlencode }}&seconds={{ seconds | default(30) }}&sound={{ sound | default(0) }}\"\n  origin_hide_camera:\n    url: \"");
  hx(b, url);
  hx(b, "/hide\"\n    method: post\n");
  b_s(b, "</textarea><button data-t=\"a\">Copy</button><h2>2. Use it in an automation</h2><p>Choose the trigger you want, then "
         "add this as its action. Sound is off unless you set it to 1.</p><textarea id=\"c\" rows=\"6\" readonly spellcheck=\"false\">");
  hx(b, "action: rest_command.origin_show_camera\ndata:\n  camera: '");
  for (const char *p = first; *p; p++) { /* (a quote in a YAML single-quoted string is written twice) */
    char one[2] = { *p, 0 };
    hx(b, *p == '\'' ? "''" : one);
  }
  hx(b, "'\n  seconds: 30\n  sound: 0\n");
  b_s(b, "</textarea><button data-t=\"c\">Copy</button><p style=\"margin-top:28px\">Give the TV a fixed address in your router, or "
         "the first part stops working when its address changes. Anyone with this address and key can show or hide a camera "
         "on the TV, and nothing else.</p><script>"
         "document.querySelectorAll(\"button\").forEach(function(b){b.onclick=function(){var t=document.getElementById(b.dataset.t);"
         "t.focus();t.select();t.setSelectionRange(0,99999);document.execCommand(\"copy\");b.textContent=\"Copied\";};});"
         "</script></body></html>");
}

/* Collections: paste an export or pick its file; it is checked here, and the main thread takes it in */
static void col_page(Buf *b) {
  head(b, pt("Collections"));
  b_s(b, "<h1>");
  hx(b, pt("Collections"));
  b_s(b, "</h1><p>");
  hx(b, pt("Pick a Nuvio collections export, or paste it. It stays on your TV."));
  b_s(b, "</p>");
  b_s(b,
      "<input id=\"f\" type=\"file\" accept=\".json,application/json,text/plain\"><textarea id=\"t\" rows=\"6\" dir=\"ltr\" autocomplete=\"off\" spellcheck=\"false\" style=\"width:100%;box-sizing:border-box\"></textarea><button id=\"b\">");
  hx(b, pt("Import"));
  b_s(b, "</button> <button id=\"r\">");
  hx(b, pt("Remove"));
  b_s(b,
      "</button><small id=\"s\"></small><script>"
      "var t=document.getElementById(\"t\"),s=document.getElementById(\"s\"),p=location.pathname;function send(v){s.textContent=");
  js(b, pt("Checking\xe2\x80\xa6"));
  b_s(b, ";var x=new XMLHttpRequest();x.open(\"POST\",p+\"/set\");x.setRequestHeader(\"Content-Type\",\"text/plain\");"
         "x.onload=function(){s.textContent=x.status===204?");
  js(b, pt("Saved. You can close this page."));
  b_s(b, ":");
  js(b, pt("That is not a collections export"));
  b_s(b, ";};x.onerror=function(){s.textContent=");
  js(b, pt("Can\xe2\x80\x99t reach the TV"));
  b_s(b,
      ";};x.send(v);}"
      "document.getElementById(\"f\").onchange=function(e){var r=new FileReader();r.onload=function(){send(r.result);};if(e.target.files[0])r.readAsText(e.target.files[0]);};"
      "document.getElementById(\"b\").onclick=function(){send(t.value);};document.getElementById(\"r\").onclick=function(){var x=new XMLHttpRequest();x.open(\"POST\",p+\"/clear\");x.onload=function(){s.textContent=");
  js(b, pt("Removed"));
  b_s(b, ";};x.send();};</script></body></html>");
}
static void reply(int fd, int code, const char *extra, const char *body, size_t blen);
static char *colPend; /* (under mu) the export waiting for the main thread; "" = remove them */
/* deep nesting would run this thread's small stack out while parsing: an export is only a few levels deep */
static int too_deep(const char *s) {
  int d = 0, q = 0;
  for (; *s; s++) {
    if (q) {
      if (*s == '\\' && s[1])
        s++;
      else if (*s == '"')
        q = 0;
    } else if (*s == '"')
      q = 1;
    else if (*s == '[' || *s == '{') {
      if (++d > 16)
        return 1;
    } else if (*s == ']' || *s == '}')
      d--;
  }
  return 0;
}
static void col_set(int fd, const char *got, size_t have, long want) {
  if (want <= 0 || want > COL_MAX) {
    reply(fd, want > 0 ? 413 : 400, NULL, NULL, 0);
    return;
  }
  char *t = malloc((size_t)want + 1);
  if (!t) {
    reply(fd, 500, NULL, NULL, 0);
    return;
  }
  size_t n = have > (size_t)want ? (size_t)want : have;
  memcpy(t, got, n);
  while (n < (size_t)want) {
    ssize_t r = recv(fd, t + n, (size_t)want - n, 0);
    if (r < 0 && errno == EINTR)
      continue;
    if (r <= 0)
      break;
    n += (size_t)r;
  }
  t[n] = 0;
  ColSet s;
  int ok = n == (size_t)want && !too_deep(t) && col_parse_text(t, &s) > 0;
  if (ok)
    col_free(&s);
  if (!ok) {
    free(t);
    reply(fd, 400, NULL, NULL, 0);
    return;
  }
  pthread_mutex_lock(&mu);
  free(colPend);
  colPend = t;
  pthread_mutex_unlock(&mu);
  reply(fd, 204, NULL, NULL, 0);
}
char *httpd_take_collections(void) {
  pthread_mutex_lock(&mu);
  char *t = colPend;
  colPend = NULL;
  pthread_mutex_unlock(&mu);
  return t;
}

/* ---- requests ------------------------------------------------------------------------------------ */
static void sendall(int fd, const char *p, size_t n) {
  while (n) {
    ssize_t w = send(fd, p, n, MSG_NOSIGNAL);
    if (w <= 0) {
      if (w < 0 && errno == EINTR)
        continue;
      return;
    }
    p += w;
    n -= (size_t)w;
  }
}
static void reply(int fd, int code, const char *extra, const char *body, size_t blen) {
  const char *st = code == 200   ? "OK"
                   : code == 204 ? "No Content"
                   : code == 302 ? "Found"
                   : code == 400 ? "Bad Request"
                   : code == 404 ? "Not Found"
                   : code == 413 ? "Payload Too Large"
                                 : "Error";
  char h[1024];
  int n = snprintf(h, sizeof h, "HTTP/1.1 %d %s\r\n%s%sContent-Length: %zu\r\nConnection: close\r\n\r\n", code, st,
                   code == 404 ? "" : "Cache-Control: no-store\r\n", extra ? extra : "", body ? blen : 0);
  sendall(fd, h, (size_t)n);
  if (body && blen)
    sendall(fd, body, blen);
}
static int hexv(int c) {
  return c >= '0' && c <= '9'   ? c - '0'
         : c >= 'a' && c <= 'f' ? c - 'a' + 10
         : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                : -1;
}
/* one query parameter, decoded as a form value ('+' is a space); "" when absent */
static void qparam(const char *q, const char *name, char *out, size_t cap) {
  size_t nl = strlen(name), o = 0;
  out[0] = 0;
  while (q && *q) {
    const char *amp = strchr(q, '&'), *end = amp ? amp : q + strlen(q);
    if ((size_t)(end - q) > nl && !strncmp(q, name, nl) && q[nl] == '=') {
      for (const char *s = q + nl + 1; s < end && o + 1 < cap; s++) {
        if (*s == '+')
          out[o++] = ' ';
        else if (*s == '%' && s + 2 < end && hexv(s[1]) >= 0 && hexv(s[2]) >= 0) {
          out[o++] = (char)(hexv(s[1]) * 16 + hexv(s[2]));
          s += 2;
        } else
          out[o++] = *s;
      }
      out[o] = 0;
      return;
    }
    q = amp ? amp + 1 : NULL;
  }
}
/* what the phone typed, as the helper kept it: 80 characters at most, control characters and <> as spaces,
   broken UTF-8 dropped */
static void clean_text(const char *in, char *out, size_t cap) {
  size_t o = 0;
  int units = 0;
  const unsigned char *s = (const unsigned char *)in;
  while (*s && units < 80) {
    unsigned c = *s;
    int n = c < 0x80 ? 1 : (c & 0xe0) == 0xc0 ? 2 : (c & 0xf0) == 0xe0 ? 3 : (c & 0xf8) == 0xf0 ? 4 : 0, ok = n > 0;
    for (int i = 1; ok && i < n; i++)
      if ((s[i] & 0xc0) != 0x80)
        ok = 0;
    if (!ok) {
      s++;
      continue;
    }
    if (o + n + 1 > cap)
      break;
    if (n == 1 && (c < 0x20 || c == '<' || c == '>'))
      out[o++] = ' ';
    else {
      memcpy(out + o, s, n);
      o += n;
    }
    units += n == 4 ? 2 : 1;
    s += n;
  }
  out[o] = 0;
}
static void handle(int fd) {
  char req[MAX_REQ + 1];
  size_t got = 0;
  while (got < MAX_REQ) {
    ssize_t r = recv(fd, req + got, MAX_REQ - got, 0);
    if (r <= 0)
      break;
    got += (size_t)r;
    req[got] = 0;
    if (strstr(req, "\r\n\r\n") || strstr(req, "\n\n"))
      break;
  }
  req[got] = 0;
  int post = !strncmp(req, "POST ", 5);
  char *he = strstr(req, "\r\n\r\n"), *cl = strcasestr(req, "\ncontent-length:");
  size_t hl = 4; /* the blank line that ends the headers: CRLF CRLF, or a bare LF LF from a client that sends no CRs */
  char *he2 = strstr(req, "\n\n");
  if (!he || (he2 && he2 < he)) {
    he = he2;
    hl = 2;
  }
  size_t bodyAt = he ? (size_t)(he - req) + hl : got;
  long want = cl && (!he || cl < he) ? atol(cl + 16) : 0;
  char *sp1 = strchr(req, ' '), *sp2 = sp1 ? strchr(sp1 + 1, ' ') : NULL;
  if (!sp1 || !sp2 || (strncmp(req, "GET ", 4) && !post)) {
    reply(fd, 404, NULL, NULL, 0);
    return;
  }
  if (post && !he) { /* a request whose headers never ended inside MAX_REQ (or a client that stopped): nothing to read a body from */
    fprintf(stderr, "[httpd] POST with no end of headers after %zu bytes\n", got);
    reply(fd, 400, "Content-Type: text/plain\r\n", "short", 5);
    return;
  }
  *sp2 = 0;
  char *target = sp1 + 1, *q = strchr(target, '?');
  if (q)
    *q++ = 0;
  if (!strncmp(target, "/ha/", 4) && ha_key_ok(target + 4)) {
    const char *what = target + 4 + 32;
    int hide = !strcmp(what, "/hide");
    if (post && (hide || !strcmp(what, "/show")))
      ha_request(fd, hide, req + bodyAt, got - bodyAt, want);
    else
      reply(fd, 404, NULL, NULL, 0);
    return;
  }
  /* /t/<token>, then nothing, /q, /tmdb, /tmdb/set, /trakt or /trakt/set */
  const char *rest = NULL;
  if (!strncmp(target, "/t/", 3) && strlen(target) >= 19 && !strncmp(target + 3, tok, 16)) {
    rest = target + 19;
    if (!strcmp(rest, "/logs")) {
      pthread_mutex_lock(&mu);
      int on = netLogs;
      pthread_mutex_unlock(&mu);
      if (!on)
        rest = NULL;
    } else if (*rest && strcmp(rest, "/q") && strcmp(rest, "/tmdb") && strcmp(rest, "/tmdb/set") &&
               strcmp(rest, "/trakt") && strcmp(rest, "/trakt/set") && strcmp(rest, "/collections") &&
               strcmp(rest, "/collections/set") && strcmp(rest, "/collections/clear") && strcmp(rest, "/camera") &&
               strcmp(rest, "/camera/set") && strcmp(rest, "/homeassistant"))
      rest = NULL;
    else if (!strcmp(rest, "/homeassistant")) {
      pthread_mutex_lock(&mu);
      if (!haKey[0])
        rest = NULL;
      pthread_mutex_unlock(&mu);
    }
  }
  if (!rest && !post && !strcmp(target, "/logs")) {
    pthread_mutex_lock(&mu);
    if (netLogs)
      rest = "/logs";
    pthread_mutex_unlock(&mu);
  } /* the log has a plain address too: the token changes at every launch, and a test script must find it by itself */
  if (!rest || post != (!strcmp(rest, "/collections/set") || !strcmp(rest, "/collections/clear") ||
                        !strcmp(rest, "/camera/set"))) {
    reply(fd, 404, NULL, NULL, 0);
    return;
  }
  if (!strcmp(rest, "/camera/set")) {
    camera_set(fd, req + bodyAt, got - bodyAt, want);
    return;
  }
  if (!strcmp(rest, "/collections/set")) {
    col_set(fd, req + bodyAt, got - bodyAt, want);
    return;
  }
  if (!strcmp(rest, "/collections/clear")) {
    char *e = calloc(1, 1);
    pthread_mutex_lock(&mu);
    free(colPend);
    colPend = e;
    pthread_mutex_unlock(&mu);
    reply(fd, 204, NULL, NULL, 0);
    return;
  }
  if (!strcmp(rest, "/logs")) { /* the kept log, scrubbed as Share logs scrubs it; ?tail=N for the last N lines */
    char n[16];
    qparam(q, "tail", n, sizeof n);
    char *raw = applog_text(atoi(n)), *txt = raw ? logscrub_share(raw) : NULL;
    free(raw);
    reply(fd, 200, "Content-Type: text/plain; charset=utf-8\r\n", txt ? txt : "", txt ? strlen(txt) : 0);
    free(txt);
    return;
  }
  if (strcmp(rest, "/q") && strcmp(rest, "/tmdb/set") && strcmp(rest, "/trakt/set")) {
    pthread_mutex_lock(&mu);
    hits++;
    pthread_mutex_unlock(&mu);
  } /* a code was opened */
  if (!strcmp(rest, "/tmdb/set") || !strcmp(rest, "/trakt/set")) {
    char key[1024];
    qparam(q, "key", key, sizeof key);
    pthread_mutex_lock(&mu);
    int (*fn)(const char *) = rest[1] == 't' && rest[2] == 'm' ? keyFn : traktFn;
    pthread_mutex_unlock(&mu);
    reply(fd, fn && fn(key) ? 204 : 400, NULL, NULL, 0);
    return;
  }
  if (!strcmp(rest, "/q")) {
    char raw[1024], t[400];
    qparam(q, "text", raw, sizeof raw);
    clean_text(raw, t, sizeof t);
    pthread_mutex_lock(&mu);
    typed.seq++;
    snprintf(typed.text, sizeof typed.text, "%s", t);
    pthread_mutex_unlock(&mu);
    reply(fd, 204, NULL, NULL, 0);
    return;
  }
  Buf b = { 0 };
  pthread_mutex_lock(&mu);
  if (!strcmp(rest, "/tmdb"))
    tmdb_page(&b);
  else if (!strcmp(rest, "/trakt"))
    trakt_page(&b);
  else if (!strcmp(rest, "/collections"))
    col_page(&b);
  else if (!strcmp(rest, "/camera"))
    camera_page(&b);
  else if (!strcmp(rest, "/homeassistant"))
    ha_page(&b);
  else
    search_page(&b);
  pthread_mutex_unlock(&mu);
  reply(fd, 200, "Content-Type: text/html; charset=utf-8\r\n", b.p, b.n);
  free(b.p);
}
static void *conn_main(void *arg) {
  int fd = (int)(size_t)arg;
  handle(fd);
  shutdown(fd, SHUT_WR);
  close(fd);
  pthread_mutex_lock(&mu);
  nconn--;
  pthread_mutex_unlock(&mu);
  return NULL;
}
static void sock_opts(int fd) {
  struct timeval tv = { 5, 0 };
  setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
  setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv); /* a phone that stops talking frees its thread */
#ifdef SO_NOSIGPIPE
  int one = 1;
  setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
}
static int listen_on(void) {
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0)
    return -1;
  int one = 1;
  setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
  fcntl(fd, F_SETFD, FD_CLOEXEC);
  struct sockaddr_in a;
  memset(&a, 0, sizeof a);
  a.sin_family = AF_INET;
  a.sin_port = htons(HTTPD_PORT);
  a.sin_addr.s_addr = htonl(INADDR_ANY);
#if SB_PREVIEW
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); /* the preview: this machine only (an open port made macOS ask for network
                                                 access at every new build) */
#endif
  if (bind(fd, (struct sockaddr *)&a, sizeof a) || listen(fd, 8)) {
    close(fd);
    return -1;
  }
  return fd;
}
static void *srv_main(void *arg) {
  int lfd = (int)(size_t)arg;
  for (;;) {
    pthread_mutex_lock(&mu);
    if (stopReq || (!netLogs && !haKey[0] && mono() > deadline)) {
      close(lfd);
      alive = 0;
      pthread_mutex_unlock(&mu);
      return NULL;
    } /* closed before it says so: a new start can bind again */
    pthread_mutex_unlock(&mu);
    struct pollfd p = { lfd, POLLIN, 0 }; /* woken every half second to see whether it should go */
    if (poll(&p, 1, 500) <= 0 || !(p.revents & POLLIN))
      continue;
    int c = accept(lfd, NULL, NULL);
    if (c < 0)
      continue;
    fcntl(c, F_SETFD, FD_CLOEXEC);
    sock_opts(c);
    pthread_mutex_lock(&mu);
    int busy = nconn >= MAX_CONN;
    if (!busy)
      nconn++;
    pthread_mutex_unlock(&mu);
    if (busy) {
      close(c);
      continue;
    }
    pthread_t t;
    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&at, 128 * 1024);
    if (pthread_create(&t, &at, conn_main, (void *)(size_t)c)) {
      close(c);
      pthread_mutex_lock(&mu);
      nconn--;
      pthread_mutex_unlock(&mu);
    }
    pthread_attr_destroy(&at);
  }
}

/* ---- the main thread's side ---------------------------------------------------------------------- */
int httpd_start(void) {
  make_token();
  take_strings();
  pthread_mutex_lock(&mu);
  deadline = mono() + IDLE_SEC;
  stopReq = 0;
  if (alive) {
    pthread_mutex_unlock(&mu);
    return 1;
  } /* on already (or still closing: it stays) */
  pthread_mutex_unlock(&mu);
  int fd = listen_on();
  if (fd < 0) {
    fprintf(stderr, "[httpd] port %d: %s\n", HTTPD_PORT, strerror(errno));
    return 0;
  }
  pthread_mutex_lock(&mu);
  alive = 1;
  pthread_mutex_unlock(&mu);
  pthread_t t;
  pthread_attr_t at;
  pthread_attr_init(&at);
  pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
  pthread_attr_setstacksize(&at, 128 * 1024);
  int bad = pthread_create(&t, &at, srv_main, (void *)(size_t)fd);
  pthread_attr_destroy(&at);
  if (bad) {
    close(fd);
    pthread_mutex_lock(&mu);
    alive = 0;
    pthread_mutex_unlock(&mu);
    return 0;
  }
  return 1;
}
/* the setting changed (or the app just started with it on): while on, the server stays up and answers /logs, with no
 * idle end */
void httpd_net_logs(int on) {
  pthread_mutex_lock(&mu);
  netLogs = on != 0;
  pthread_mutex_unlock(&mu);
  if (on)
    httpd_start();
}
/* the first IPv4 address that is up and not the loopback (nor a self-assigned 169.254 one) */
static int lan_ip(char *out, size_t cap) {
  struct ifaddrs *ifs = NULL, *i;
  out[0] = 0;
  if (getifaddrs(&ifs))
    return 0;
  for (i = ifs; i && !out[0]; i = i->ifa_next) {
    if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || (i->ifa_flags & IFF_LOOPBACK) || !(i->ifa_flags & IFF_UP))
      continue;
    struct in_addr a = ((struct sockaddr_in *)i->ifa_addr)->sin_addr;
    unsigned h = ntohl(a.s_addr);
    if ((h >> 16) == 0xa9fe || h == 0)
      continue;
    inet_ntop(AF_INET, &a, out, (socklen_t)cap);
  }
  freeifaddrs(ifs);
  return out[0] != 0;
}
int httpd_url(const char *suffix, char *out, size_t cap) {
  char ip[64];
  out[0] = 0;
  if (!httpd_start() || !lan_ip(ip, sizeof ip))
    return 0;
  snprintf(out, cap, "http://%s:%d/t/%s%s", ip, HTTPD_PORT, tok, suffix ? suffix : "");
  return 1;
}
void httpd_url_shown(const char *url, char *out, size_t cap) {
  const char *t = strstr(url, "/t/");
  if (!t) {
    snprintf(out, cap, "%s", url);
    return;
  }
  const char *e = t + 3;
  while ((*e >= '0' && *e <= '9') || (*e >= 'a' && *e <= 'f'))
    e++;
  snprintf(out, cap, "%.*s/t/\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2%s", (int)(t - url), url, e);
}
int httpd_typed(int since, char *out, size_t cap) {
  pthread_mutex_lock(&mu);
  int s = typed.seq;
  if (s > since && out && cap)
    snprintf(out, cap, "%s", typed.text);
  pthread_mutex_unlock(&mu);
  return s;
}
unsigned httpd_hits(void) {
  pthread_mutex_lock(&mu);
  unsigned h = hits;
  pthread_mutex_unlock(&mu);
  return h;
}
void httpd_set_key_handler(int (*fn)(const char *key)) {
  pthread_mutex_lock(&mu);
  keyFn = fn;
  pthread_mutex_unlock(&mu);
}
void httpd_set_trakt_handler(int (*fn)(const char *key)) {
  pthread_mutex_lock(&mu);
  traktFn = fn;
  pthread_mutex_unlock(&mu);
}
