/* Settings: one grid 1600 wide, the categories as plain rows on the left (grouped by task, Log out on its own at
   the end), the focused category's settings on a see-through panel beside them; one accent highlight glides from
   row to row; switches flip with OK, choices drill in (the settings slide out to the left, the choices come in
   from the right); the accent blobs drift behind (app.c, shared with Search); a key-hint bar at the bottom. */
#include "core/brand.h"
#include "screens/settings.h"
#include "screens/board.h"
#include "platform/plat.h"
#include "core/keys.h"
#include "core/party.h"
#include "core/i18n.h"
#include "core/store.h"
#include "core/json.h"
#include "core/addons.h"
#include "core/best.h"
#include "core/subs.h"
#include "ui/glass.h"
#include "ui/gfx.h"
#include "ui/text.h"
#include "ui/icon.h"
#include "ui/widgets.h"
#include "ui/sound.h"
#include "ui/orbs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "core/hit.h"
#include "core/form.h"
#include "screens/phone.h"
#include "core/tmdb.h"
#include "core/trakt.h"
#include "screens/revpanel.h"
#include "core/httpd.h"
#include "ui/qrcard.h"
#include "core/update.h"
#include "screens/logcard.h"
#include "screens/confirmcard.h"
#include "screens/welcome.h"
#include "screens/cameras.h"
#include "screens/campip.h"
#include "screens/camgrid.h"
#include <ctype.h>
#include "ui/qr.h"
#define SET_FOCUS RGB(0xd9, 0xd9, 0xd9)
#define SET_FOCUS_TEXT RGB(0x14, 0x14, 0x14)
#define SET_GROUP WHITE_A(128)
#define SET_CATEGORY WHITE_A(217)
#define SET_CURRENT WHITE_A(255)
#define SET_ICON WHITE_A(179)
#define SET_LABEL WHITE_A(230)
#define SET_DESC WHITE_A(153)
#define SET_VALUE WHITE_A(153)
#define SET_LOGOUT RGB(0xef, 0x8f, 0x8a)
#define SET_LOGOUT_FOCUS RGB(0x72, 0x2a, 0x25)
#define LOOK_H 156.0f
#define LOOK_PICK_H (LOOK_H + 12.0f)
#define KEYS_H 446.0f
static int wnBtn; /* About: What's new, beside the update pill, has the focus (Up from the first row) */
#include "ui/img.h"
#include "core/usb.h"
#include "core/recs.h"
#include "core/recs_core.h"
#include "core/anime_addon.h"
#include "core/nuvio.h"
#include "screens/profiles.h"
#include "core/sync.h"

typedef struct {
  const char *v, *lb;
} Opt;
typedef struct {
  char k[160];
  char lb[96], ds[200];
  const Opt *opts;
  int nopts;
  const char *d;
  int action, info, raw, off, sub;
  Opt dyn[40];
  char dynS[40][64];
} Setting; /* off: greyed, not selectable */
typedef struct {
  const char *g, *lb, *ic, *ds;
  const char *prev;
  Setting *opts;
  int n;
  int out;
} Cat;
static const Opt OO[] = { { "true", "On" }, { "false", "Off" } };
static const Opt SVOL[] = { { "10", "10%" }, { "20", "20%" }, { "30", "30%" }, { "40", "40%" }, { "50", "50%" },
                            { "60", "60%" }, { "70", "70%" }, { "80", "80%" }, { "90", "90%" }, { "100", "100%" } };
static const Opt LANG_OPTS[] = { { "", "Off" },         { "eng", "English" },    { "ara", "Arabic" },
                                 { "fre", "French" },   { "spa", "Spanish" },    { "ger", "German" },
                                 { "ita", "Italian" },  { "por", "Portuguese" }, { "rus", "Russian" },
                                 { "tur", "Turkish" },  { "pol", "Polish" },     { "dut", "Dutch" },
                                 { "swe", "Swedish" },  { "heb", "Hebrew" },     { "hin", "Hindi" },
                                 { "jpn", "Japanese" }, { "kor", "Korean" },     { "chi", "Chinese" } };
static const Opt CAMMIX[] = { { "100", "As it is" }, { "60", "60%" }, { "40", "40%" }, { "25", "25%" }, { "10", "10%" }, { "0", "Silent" } };
static const Opt SEEK[] = { { "5", "5s" }, { "10", "10s" }, { "15", "15s" }, { "20", "20s" }, { "30", "30s" } };
static const Opt DTSM[] = {
  { "auto", "Auto" }, { "convert", "Convert" }, { "off", "Off" }
}; /* DTS sound: found out by playing, always converted, or left to the TV */
static const Opt ASPECT[] = { { "fit", "Original" }, { "fill", "Fill the screen" }, { "zoom", "Zoom" } };
static const Opt SIZES[] = { { "0", "72%" },  { "1", "80%" },  { "2", "100%" }, { "3", "120%" },
                             { "4", "140%" }, { "5", "160%" }, { "6", "180%" } };
static const Opt COLORS[] = { { "#ffffff", "White" },       { "#d0d0d0", "Silver" }, { "#a0a0a0", "Grey" },
                              { "#f0e2a8", "Soft yellow" }, { "#ffe600", "Yellow" }, { "#00e5ff", "Cyan" } };
static const Opt SUBOP[] = { { "100", "100%" }, { "90", "90%" }, { "80", "80%" },
                             { "70", "70%" },   { "60", "60%" }, { "50", "50%" } };
static const Opt OUTL[] = { { "#000000", "Black" }, { "#ffffff", "White" } };
static const Opt BGS[] = { { "0", "None" }, { "1", "Solid" }, { ".6", "Transparent" } };
static const Opt ASSO[] = { { "styled", "Styled" }, { "plain", "Plain" } };
static const Opt SS_OPTS[] = {
  { "0", "Off" }, { "1", "1 min" }, { "2", "2 min" }, { "5", "5 min" }, { "10", "10 min" }
};
static const Opt ACCENT_OPTS[] = { { "logo", "From the logo" },
                                   { "adaptive", "From the artwork" },
                                   { "purple", "Purple" },
                                   { "violet", "Violet" },
                                   { "fuchsia", "Fuchsia" },
                                   { "pink", "Pink" },
                                   { "rose", "Rose" },
                                   { "red", "Red" },
                                   { "orange", "Orange" },
                                   { "amber", "Amber" },
                                   { "gold", "Gold" },
                                   { "lime", "Lime" },
                                   { "green", "Green" },
                                   { "emerald", "Emerald" },
                                   { "teal", "Teal" },
                                   { "cyan", "Cyan" },
                                   { "sky", "Sky" },
                                   { "blue", "Blue" },
                                   { "indigo", "Indigo" },
                                   { "graphite", "Graphite" } };
#define NCAT 14
#define MAXROWS 48
static Setting recsS[12], partyS[2];
static Setting camS[CAM_MAX + 10], playBase[9], playS[9], subsS[9], audS[6], lookS[4], langS[2], keyS[5], addonS[40], acctS[1], supS[7],
    profS[4];
static Opt subProviderOpts[ADDONS_MAX + 1];
static char subProviderKeys[ADDONS_MAX][SUBS_PROVIDER_KEY_SIZE], subProviderNames[ADDONS_MAX][96];
static Cat cats[NCAT];
static int ncat; /* (Keys leaves when this build carries every key) */

/* the layout, in the web's pixels: the grid is centred, 1600 wide, 150 from the top */
#define WX 160.0f /* the grid's left edge */
#define WY 150.0f
#define CATW 500.0f /* the categories */
#define COLH 810.0f /* both columns end 120 above the bottom */
#define PNX (WX + 560) /* the panel */
#define PNW 1040.0f
#define CLX (PNX + 30) /* inside its padding */
#define CLY (WY + 34)
#define CLW 980.0f
#define CLH (COLH - 34)
#define PKY (WY + 98) /* the choices under their heading */
#define PKH (COLH - 98)
#define ROWGAP 4.0f
#define HEADH 46.0f /* the heading of the panel: 38 px on a 46 px line, 18 under it */

/* the focus highlight: one pill per column that glides between rows (rows of different heights) and fades its colour */
typedef struct {
  Tween y, h, a, in;
  int on;
  uint32_t from, to;
  Timer1 ct, pr;
} Hl;
/* what a row of settings animates by itself: a switch's knob and track, a value sliding in, its words fading in */
typedef struct {
  Tween swK, swC, dy;
  double vAt;
  int vDir;
  double txAt;
  unsigned hash, kh;
} RowA; /* kh: whose row it is (its key): the state follows the row when rows come and go; dy: its glide to a new place
         */
static struct {
  int zone; /* 0 cats, 1 opts, 2 pick */
  int cat, idx, pick, shown;
  char acct[200];
  Nudge nudge;
  Hl hc, ho, hp;
  Tween catsY, optsY, pickY, pkA, pkX, loA;
  double enterAt, optsAt, pickAt, keysAt;
  int optsDir, keysZone;
  /* the layout (measured when something changes, never per frame) */
  int dirty;
  float catY[NCAT], grpY[NCAT], catsH;
  int catK[NCAT], grpK[NCAT], gap[NCAT];
  float optY[MAXROWS], optH[MAXROWS], optTot, prevH;
  int optN, optN0;
  RowA ra[MAXROWS];
  int raShown;
} S;
static void set_s(Setting *s, const char *k, const char *lb, const char *ds, const Opt *o, int n, const char *d) {
  memset(s, 0, sizeof *s);
  snprintf(s->k, sizeof s->k, "%s", k);
  snprintf(s->lb, sizeof s->lb, "%s", lb);
  snprintf(s->ds, sizeof s->ds, "%s", ds ? ds : "");
  s->opts = o;
  s->nopts = n;
  s->d = d;
}
static void set_act(Setting *s, const char *k, const char *lb, const char *ds) {
  set_s(s, k, lb, ds, NULL, 0, "");
  s->action = 1;
}
static void subs_provider_opts(void) {
  const cJSON *ad;
  int n = 0;
  subProviderOpts[0] = (Opt){ "", "Automatic" };
  cJSON_ArrayForEach(ad, sb_addons_account()) {
    if (n >= ADDONS_MAX)
      break;
    if (!addon_serves_subs(ad, "movie", NULL) && !addon_serves_subs(ad, "series", NULL))
      continue;
    sb_addon_key(ad, subProviderKeys[n], sizeof subProviderKeys[n]);
    int same = 0;
    while (same < n && strcmp(subProviderKeys[same], subProviderKeys[n]))
      same++;
    if (same < n || !subProviderKeys[n][0])
      continue;
    snprintf(subProviderNames[n], sizeof subProviderNames[n], "%s", addon_name(ad));
    subProviderOpts[n + 1] = (Opt){ subProviderKeys[n], subProviderNames[n] };
    n++;
  }
  subsS[1].nopts = n + 1;
}
/* a switch per addon: on or off on this TV only */
static int addon_opts(void) {
  int n = 0;
  cJSON *l = sb_addons_account();
  const cJSON *a;
  set_act(&addonS[n++], "__sync", "Sync addons now",
          "Fetch your addon list from your account"); /* (either service's) */
  if (l)
    cJSON_ArrayForEach(a, l) {
      const cJSON *m = js_obj(a, "manifest");
      const char *nm = js_str(m, "name", "");
      if (!*nm || n >= 40)
        continue;
      char key[160], ak[150];
      sb_addon_key(a, ak, sizeof ak);
      snprintf(key, sizeof key, "adOn_%s", ak);
      Setting *s = &addonS[n++];
      set_s(s, key, nm, "", OO, 2, "true");
      s->raw = 1;
      char ds[200] = "";
      const char *ver = js_str(m, "version", "");
      if (*ver)
        snprintf(ds, sizeof ds, "v%s", ver);
      const cJSON *ts = js_arr(m, "types");
      const cJSON *t;
      int first = 1;
      cJSON_ArrayForEach(t, ts) {
        if (!cJSON_IsString(t))
          continue;
        const char *x = t->valuestring;
        char cap[32];
        snprintf(cap, sizeof cap, "%s", x);
        if (cap[0] >= 'a' && cap[0] <= 'z')
          cap[0] -= 32;
        const char *lb = !strcmp(x, "movie") ? T("Movies") : !strcmp(x, "series") ? T("Series") : T(cap);
        size_t L = strlen(ds);
        snprintf(ds + L, sizeof ds - L, "%s%s", first ? (L ? "   " : "") : " · ", lb);
        first = 0;
      }
      if (js_bool(js_obj(m, "behaviorHints"), "adult", 0)) {
        size_t L = strlen(ds);
        snprintf(ds + L, sizeof ds - L, "%s%s", L ? "   " : "", T("Adult content"));
      } /* the manifest's own warning */
      snprintf(s->ds, sizeof s->ds, "%s", sb_addon_on(a) ? ds : T("Off on this TV only"));
    }
  return n;
}
/* the user's own keys, added from the phone: TMDB (titles and descriptions in the app's language, its reviews) and
   Trakt (ratings, their spread, people's comments); Language points here */
static int tmdbOn, traktOn;
static int lang_opts(void) {
  tmdbOn = tmdb_has_key();
  if (tmdb_builtin())
    return 1; /* the app's own key: nothing to add, the row and its preview go */
  set_act(&langS[1], "__keys", "Titles and descriptions",
          tmdbOn ? "In the app\xe2\x80\x99s language, from TMDB (under Keys)"
                 : "Only in English. Add a TMDB key under Keys");
  return 2;
}
/* For You: recommendations on Home (core/recs.c); every row is a store key recs.c and Home watch, so a change applies
 * at once */
static const Opt PREV[] = {
  { "imdb", "Short clips" }, { "trailer", "Trailer" }, { "off", "Off" }, { "title", "The title itself" }
}; /* (The title itself last: flicking through the values does not stop on its warning) */
static const Opt HLAY[] = { { "cinematic", "Cinematic" }, { "classic", "Classic" } };
static const Opt CDLY[] = {
  { "120", "At once" }, { "250", "0.25 s" }, { "400", "0.4 s" },
  { "600", "0.6 s" },   { "1000", "1 s" },   { "1500", "1.5 s" }
}; /* the cinematic card's rest before it opens */
/* Main / Second language: every language the picks engine can name; the second list leaves out the main one */
static void lang_choices(Setting *s, const char *first, const char *skip) {
  int k = 0;
  snprintf(s->dynS[k], 64, "%s", "");
  s->dyn[k].v = s->dynS[k];
  s->dyn[k].lb = first;
  k++;
  for (int i = 0; i < recs_lang_count() && k < 40; i++) {
    const char *c = recs_lang_code(i);
    if (skip && skip[0] && !strcmp(c, skip))
      continue;
    snprintf(s->dynS[k], 64, "%s", c);
    s->dyn[k].v = s->dynS[k];
    s->dyn[k].lb = recs_lang_name(c);
    k++;
  }
  s->opts = s->dyn;
  s->nopts = k;
}
static int recs_opts(void) {
  int n = 0;
  char st[200];
  recs_status(st, sizeof st);
  set_s(&recsS[n++], "recsOn", "Recommendations", st, OO, 2, "true");
  recsS[0].raw = 1;
  if (!tmdb_builtin()) { /* the key the picks need: pasted on a computer, from the phone on a TV, or from the Nuvio
                            account by itself */
    int ck = tmdb_key_check_state() == TK_CHECKING, has = tmdb_has_key(), nv = tmdb_key_from_nuvio();
#if SB_WINDOWED
    const char *d =
        ck ? "Checking the key with TMDB\xe2\x80\xa6"
        : nv
            ? "Using the key from your Nuvio account. OK to use your own instead (Settings \xe2\x80\xba Keys can remove it)"
        : has ? "Using your own key. OK to change it"
              : "Needed for picks. OK to add your key";
#else
    const char *d = ck    ? "Checking the key with TMDB\xe2\x80\xa6"
                    : nv  ? "In use, from your Nuvio account. Nothing to do. OK to use a different key from your phone"
                    : has ? "In use. OK to use a different key from your phone"
                          : "Needed for picks. OK to add it from your phone";
#endif
    set_act(&recsS[n++], "__tmdbKey", "TMDB key", d);
  }
  set_s(&recsS[n++], "homeLayout", "Home layout", "Cinematic: a billboard and cards that open, as on Netflix", HLAY, 2,
        "cinematic");
  if (strcmp(store_get("homeLayout", "cinematic"), "classic"))
    set_s(&recsS[n++], "cardDelay", "Card opens after", "How long a card waits once you stop on it", CDLY,
          (int)(sizeof CDLY / sizeof CDLY[0]), "250");
  {
    Setting *s = &recsS[n++];
    set_s(s, "recsRegion", "Region", "Top 10 rows and where titles stream", NULL, 0, "");
    int k = 0;
    snprintf(s->dynS[k], 64, "%s", "");
    s->dyn[k].v = s->dynS[k];
    s->dyn[k].lb = "Automatic";
    k++;
    for (int i = 0; i < recs_region_count() && k < 40; i++) {
      snprintf(s->dynS[k], 64, "%s", recs_region_code(i));
      s->dyn[k].v = s->dynS[k];
      s->dyn[k].lb = recs_region_name(recs_region_code(i));
      k++;
    }
    s->opts = s->dyn;
    s->nopts = k;
  }
  {
    Setting *s = &recsS[n++];
    set_s(s, "recsLang1", "Main language",
          "Most of your picks lean toward it. Automatic: your region's languages and what you watch most", NULL, 0, "");
    lang_choices(s, "Automatic", NULL);
  }
  {
    Setting *s = &recsS[n++];
    set_s(s, "recsLang2", "Second language", "Shown too, a little less often than the main one", NULL, 0, "");
    lang_choices(s, "None", store_get("recsLang1", ""));
  }
  set_s(
      &recsS[n++], "bgPreview", "Preview on focus",
      "Short clips and trailers come from IMDb and work with any addons. The title itself needs a self-hosted AIOStreams or another provider with no rate limit",
      PREV, 4, strcmp(store_get("bgTrailer", "true"), "false") ? "imdb" : "off");
  set_s(&recsS[n++], "recsHideCinema", "Hide films still in cinemas", "Leaves out films out less than 30 days ago", OO,
        2, "false");
  set_s(&recsS[n++], "recsPaused", "Pause history", "What you watch from now on is not used for picks", OO, 2, "false");
  set_act(&recsS[n++], "__recsNow", "Refresh picks now", "Ask TMDB again with your latest watching");
  return n;
}
static void recs_rows_again(void);
/* Cameras: one row per camera (OK watches it, Right edits it), then the two ways to add one */
static unsigned camSeen;
static int cams_opts(void) {
  int n = 0;
  Camera c;
  camSeen = cam_generation();
  for (int i = 0; i < CAM_MAX && cam_get(i, &c); i++) {
    char k[24], shown[240];
    snprintf(k, sizeof k, "__cam%d", i);
    cam_shown(&c, shown, sizeof shown);
    Setting *s = &camS[n++];
    set_act(s, k, c.name, "");
    snprintf(s->ds, sizeof s->ds, "%s  \xc2\xb7  %s", shown,
             campip_available() ? T("OK to watch, Right to edit, Play to float in the corner")
                                : T("OK to watch, Right to edit"));
    s->raw = 1; /* (the camera's own words: not translated) */
  }
  int cams = n; /* (the rows after the cameras that need one: n counts them too) */
  if (camgrid_supported())
    set_act(&camS[n++], "__camGrid", "Show all cameras at once",
            "A full screen grid with every camera live. OK on one opens it full screen");
  set_act(&camS[n++], "__camPhone", "Add a camera from your phone",
          "Scan a code, then type the stream address and the camera account on your phone");
  set_act(&camS[n++], "__camTv", "Add a camera on the TV", "Type the camera's address with the remote");
  if (campip_available() && cams > 0)
    set_act(&camS[n++], "__camPip", campip_active() ? "Close the camera in the corner" : "Float a camera in the corner",
            "Shows the last camera you watched in a small window while you browse or watch a film");
  if (campip_available() && cams > 0) {
    set_s(&camS[n++], "camSound", "Camera sound", "The camera's microphone, in the corner and in the full screen view. Yellow key: on and off", OO, 2, "true");
    set_s(&camS[n++], "camVol", "Camera volume", "Up and Down in the full screen view; the channel keys on the focused corner window", SVOL, 10, "100");
    set_s(&camS[n++], "camFilmMix", "Film volume under the camera",
          "When the camera has sound over a film playing full screen, the film is this loud, so the camera is heard", CAMMIX, 6, "40");
    set_s(&camS[n++], "haLink", "Home Assistant can show a camera",
          "A doorbell or a movement can bring a camera to the corner for a while. Only from your home network, while Origin is open", OO, 2, "false");
    if (cam_ha_on())
      set_act(&camS[n++], "__camHa", "Set up Home Assistant", "Scan a code, then copy the lines from your phone");
  }
  return n;
}
static void cams_rows_again(void) {
  for (int i = 0; i < ncat; i++)
    if (cats[i].opts == camS) {
      cats[i].n = cams_opts();
      if (S.cat == i && S.idx >= cats[i].n)
        S.idx = cats[i].n - 1;
    }
  S.dirty = 1;
}
static int keys_opts(void) {
  int n = 0;
  tmdbOn = tmdb_has_key();
  traktOn = trakt_has_key();
  set_act(&keyS[n++], "__coll", "Collections", "Rows of tiles on Home. OK to import or remove them from your phone");
  if (!tmdb_builtin()) { /* where the key comes from, said plainly, with each choice its own row: keep the Nuvio
       account's key, remove it and add your own, or go back to the account's */
    int nv = tmdbOn && tmdb_key_from_nuvio(), nvHas = acct_is_nuvio() && nv_has_tmdb_key();
#if SB_WINDOWED
#define ADD_HOW "paste"
#else
#define ADD_HOW "add from your phone"
#endif
    set_act(&keyS[n++], "__tmdb", "TMDB key",
            nv ? "Using the key from your Nuvio account, for For You picks and titles in your language. OK to " ADD_HOW
                 " your own key instead"
            : tmdbOn ? "Using your own key, for For You picks and titles in your language. OK to change it"
                     : "None. For You picks and titles in your language need one. OK to " ADD_HOW " your key");
#undef ADD_HOW
    if (nv)
      set_act(
          &keyS[n++], "__tmdbOff", "Stop using the Nuvio key",
          "For You stops and titles go back to English until you add your own key. It does not come back by itself");
    else if (tmdbOn)
      set_act(&keyS[n++], "__tmdbOff", "Remove your TMDB key",
              "For You stops and titles go back to English until you add one again");
    if (nvHas && !nv)
      set_act(&keyS[n++], "__tmdbNuvio", "Use the key from your Nuvio account",
              tmdbOn ? "Your Nuvio account has a TMDB key too. OK to use it instead of yours"
                     : "Your Nuvio account has a TMDB key. OK to use it");
  }
  if (!trakt_builtin())
    set_act(&keyS[n++], "__trakt", "Ratings and reviews",
            traktOn ? "The rating, its spread and people\xe2\x80\x99s comments, from Trakt. OK to change the id"
                    : "OK to add a Trakt client id from your phone");
  if (traktOn && !trakt_builtin())
    set_act(&keyS[n++], "__traktOff", "Remove the Trakt id", "Ratings and comments from the other sources alone");
  return n;
}
static void recs_rows_again(void) {
  for (int i = 0; i < ncat; i++)
    if (cats[i].opts == recsS) {
      cats[i].n = recs_opts();
      if (S.cat == i && S.idx >= cats[i].n)
        S.idx = cats[i].n - 1;
    }
  S.dirty = 1;
}
static void relang(void) {
  cats[4].n = lang_opts();
  if (S.cat == 4 && S.idx >= cats[4].n)
    S.idx = cats[4].n - 1;
  for (int i = 0; i < ncat; i++)
    if (cats[i].opts == keyS) {
      cats[i].n = keys_opts();
      if (S.cat == i && S.idx >= cats[i].n)
        S.idx = cats[i].n - 1;
    }
  S.dirty = 1;
}
static unsigned collGen0;
static int coll_done(void *ud) {
  (void)ud;
  return board_col_gen() != collGen0;
}
static void coll_card(void) {
  char url[600];
  httpd_url("/collections", url, sizeof url);
  collGen0 = board_col_gen();
  QrCardOpts o;
  memset(&o, 0, sizeof o);
  o.title = T("Collections");
  o.sub = T("Scan with your phone, then pick or paste your export");
  o.url = url;
  o.check = coll_done;
  o.doneTitle = T("Collections updated");
  o.doneSub = T("They are on Discover now");
  o.doneHold = 1.6f;
  qrcard_show(&o);
}
static void on_tmdb_card(int on, void *ud) {
  (void)ud;
  recs_rows_again();
  if (on)
    recs_refresh(); /* (a key replacing another: the picks again with it) */
  if (on == tmdbOn) {
    relang();
    return;
  }
  relang();
  if (on)
    toast(T("Titles and descriptions in your language"), 2000, NULL);
}
static void on_trakt_card(int on, void *ud) {
  (void)ud;
  if (on == traktOn)
    return;
  relang();
  if (on)
    toast(T("Ratings and comments now come from Trakt too"), 2000, NULL);
}
/* About: the update rows (as the update stands now) and Share logs */
static unsigned aboutSeen;
static int about_opts(void) {
  int n = 0;
  const char *av = update_avail();
  int st = update_state();
  aboutSeen = update_serial();
  if (update_current()[0]) { /* the running version (appinfo.json), read when the start's update check began; display only */
    Setting *s = &supS[n++];
    set_act(s, "__ver", T1("Installed version {v}", "v", update_current()), "");
    s->raw = 1;
  }
  if (av) {
    Setting *s = &supS[n++];
#if SB_UPDATE_IN_BROWSER
    set_act(s, "__upd", T1("Download version {v}", "v", av),
            update_msg()[0] ? update_msg() : T("Opens the new version in your browser"));
#elif SB_MANUAL_UPDATE
    set_act(s, "__upd", T1("Version {v} is available", "v", av), T("Install the update with Apps2Samsung"));
#else
    set_act(s, "__upd",
            st == UPD_INSTALLING ? T1("Updating to version {v}…", "v", av) : T1("Update to version {v}", "v", av),
            update_msg()[0] ? update_msg() : T("Downloads, checks and installs it; the app opens again by itself"));
#endif
    s->raw = 1;
  }
  {
    Setting *s = &supS[n++];
    set_act(s, "__check", T("Check for updates"),
            st == UPD_CHECKING ? T("Checking for updates…")
            : st == UPD_ERROR  ? T("Could not check for updates")
            : av               ? T1("Version {v} is available", "v", av)
            : st == UPD_NONE   ? T("You have the latest version")
                               : "");
    s->raw = 1;
  }
  set_act(&supS[n++], "__logs", "Share logs", "Share the code and describe the issue");
  set_s(&supS[n++], "nerdStats", "Stats for nerds", "Memory, storage and frame times in a corner of the screen", OO, 2,
        "false"); /* under it: the list scrolls to it */
  {
    Setting *s = &supS[n++];
    char u[300]; /* on: the address to open, right in the description (the row is rebuilt when it changes) */
    set_s(s, "netLogs", "Logs over the network",
          "For debugging: this TV's log can be read from your home network while this is on", OO, 2, "false");
    if (!strcmp(store_get("netLogs", "false"), "true") && httpd_url("/logs", u, sizeof u)) {
      s->raw = 1;
      snprintf(s->lb, sizeof s->lb, "%s", T("Logs over the network"));
      snprintf(s->ds, sizeof s->ds, "%s  %s",
               T("For debugging: this TV's log can be read from your home network while this is on"), u);
    }
  }
  return n;
}
/* Logs over the network: the server follows the switch, and About's rows are rebuilt (the address shows or goes) */
static void net_logs_set(const char *v) {
  httpd_net_logs(!strcmp(v, "true"));
  for (int i = 0; i < ncat; i++)
    if (cats[i].opts == supS) {
      cats[i].n = about_opts();
      if (S.cat == i && S.idx >= cats[i].n)
        S.idx = cats[i].n - 1;
    }
  S.dirty = 1;
}
/* Cache P2P streams on USB: a switch for the drive there (kept per drive), greyed with "No drive" when there is none */
static unsigned usbSeen;
/* Playback's rows as shown: the best stream first; the trailers' volume right under the trailers' switch while they are
   on, else not at all; Dolby Vision for Blu-ray copies only on a TV with Dolby Vision */
static int iUsb = 5;
static void play_layout(void) {
  int on = strcmp(store_get("bgTrailer", "true"), "false") != 0, n = 0;
  playS[n++] = playBase[4]; /* the best stream first */
  for (int i = 0; i < 4; i++)
    playS[n++] = playBase[i];
  playS[n++] = playBase[8];
  if (on)
    playS[n++] = playBase[6];
  const TvCaps *tc = best_caps();
  if (tc && tc->dv)
    playS[n++] = playBase[7];
#if SB_HAS_USB
  iUsb = n;
  playS[n++] = playBase[5];
#endif
  for (int i = 0; i < ncat; i++)
    if (cats[i].opts == playS) {
      cats[i].n = n;
      if (S.cat == i && S.idx >= n)
        S.idx = n - 1;
    }
}
static void usb_row(void) {
  Setting *s = &playBase[5];
  UsbDrive d;
  usbSeen = usb_serial();
  if (usb_drive(&d)) {
    char k[128], gb[16];
    snprintf(k, sizeof k, "usbCache_%s", d.id);
    set_s(s, k, T("Cache P2P on USB"), "", OO, 2, "false");
    s->raw = 1;
    snprintf(gb, sizeof gb, "%.*f", d.freeMb >= 10240 ? 0 : 1, d.freeMb / 1024.0);
    snprintf(s->ds, sizeof s->ds, "%s · %s. %s", d.name[0] ? d.name : T("USB drive"), T1("{n} GB free", "n", gb),
             T("Faster seeks and less memory used"));
  } else {
    set_s(s, "__usbNone", T("Cache P2P on USB"),
          usb_unreachable(NULL, 0) ? T("USB drive plugged in after the app started: restart the TV to use it")
                                   : T("Plug in a USB drive to keep P2P data on it"),
          NULL, 0, "");
    s->raw = 1;
    s->off = 1;
  }
}
static void caps_known(const TvCaps *c, void *ud) {
  (void)c;
  (void)ud;
  play_layout();
  S.dirty = 1;
}
static void build(void) {
  set_s(&playBase[0], "seekStep", "Seek step", "How far Left / Right jumps in the player", SEEK, 5, "10");
  set_s(&playBase[1], "bingeWatch", "Auto-play next episode", "When an episode ends, the next one starts", OO, 2,
        "true");
  set_s(&playBase[2], "aspectMode", "Picture size", "Original, fill the screen or zoom", ASPECT, 3, "fit");
  set_s(&playBase[3], "bgTrailer", "Background trailers", "A trailer plays in the focused card after a few seconds", OO,
        2, "true");
  set_s(&playBase[4], "autoBest", "Play the best stream automatically", "", OO, 2, "false");
  set_s(&playBase[8], "pipBack", "Keep the film in a corner",
        "Back leaves the film playing in a small window while you look for something else", OO, 2, "true");
  set_s(&playBase[7], "dv7Convert", "Dolby Vision for Blu-ray copies",
        "Their picture is converted on this TV so it shows in Dolby Vision, not HDR10", OO, 2, "true");
  set_s(&playBase[6], "bgTrailerVol", "Volume", "The sound comes up softly to this level", SVOL, 10, "70");
  playBase[6].sub = 1; /* (shown right under the trailers while they are on: play_layout; drawn as theirs, set in) */
  usb_row();
  set_s(&subsS[0], "subsLang", "Default subtitles", "Chosen by itself when a film starts", LANG_OPTS, 18, "eng");
  set_s(&subsS[1], "subsProvider", "Preferred subtitle add-on",
        "Used for the default subtitle language when the file has no matching track", subProviderOpts, 1, "");
  subs_provider_opts();
  set_s(&subsS[2], "subsOpenSubtitles", "OpenSubtitles v3",
        "Include the built-in subtitle results and sync references", OO, 2, "true");
  set_s(&subsS[3], "subtitleSize", "Size", "Also in the player, under Subtitles", SIZES, 7, "2");
  set_s(&subsS[4], "subsColor", "Colour", "", COLORS, 6, "#ffffff");
  set_s(&subsS[5], "subsOpacity", "Opacity", "Lower lets the picture show through the words", SUBOP, 6, "100");
  set_s(&subsS[6], "subsOutlineColor", "Outline", "", OUTL, 2, "#000000");
  set_s(&subsS[7], "subsBgStyle", "Background", "", BGS, 3, "0");
  set_s(&subsS[8], "subsAssStyle", "Styled subtitles",
        "Signs, fonts and effects as the film\xe2\x80\x99s own ASS / SSA subtitles draw them", ASSO, 2, "styled");
  int naud = 0; /* (DTS: only where the app converts it; the startup sound: only where the package has one) */
  set_s(&audS[naud++], "enableDefaultAudioTrack", "Auto audio track",
        "Pick the audio language below when a film has several", OO, 2, "true");
  set_s(&audS[naud++], "defaultAudioTrack", "Default audio language", "", LANG_OPTS + 1, 17, "eng");
  if (SB_HAS_DTS)
    set_s(&audS[naud++], "dtsMode", "DTS sound",
          "Auto finds out what this TV plays. Convert if you are not sure. Off leaves it to the TV", DTSM, 3, "auto");
  set_s(&audS[naud++], "uiSound", "Interface sounds", "A soft click as you move between titles", OO, 2, "false");
  set_s(&audS[naud++], "uiSoundVol", "Interface sound level", "Of the TV\xe2\x80\x99s volume", SVOL, 10, "30");
  set_s(&lookS[0], "accent", "Accent colour", "Dynamic: the colours of the title you open", ACCENT_OPTS, 20, "logo");
  set_s(&lookS[1], "catalogueTab", "Catalogue tab",
        "Collections and your addons\xe2\x80\x99 catalogues in their own tab", OO, 2, "true");
  set_s(&lookS[2], "animeTab", "Anime tab", "Anime in its own tab. Uses Anime Kitsu on this device.", OO, 2, "false");
  int nlook = 3;
  if (!form_touch()) /* (the saver never starts on a phone or tablet, so no row there) */
    set_s(&lookS[nlook++], "ssDelay", "Screensaver", "After a while without a key, the titles of the moment fill the screen",
          SS_OPTS, 5, "5");
  /* language names are shown in their own language, never translated */
  set_s(&langS[0], "uiLang", "Language", "The app restarts in the new language", NULL, 0, "auto");
  {
    Setting *s = &langS[0];
    int n = 0;
    s->dyn[n].v = "auto";
    s->dyn[n].lb = "Auto";
    n++;
    s->dyn[n].v = "en";
    s->dyn[n].lb = "English";
    n++;
    static const char *ORDER[] = { "fr", "es", "de", "it", "pt", "pt-BR", "nl", "pl", "tr", "ru", "ar" };
    for (size_t j = 0; j < sizeof ORDER / sizeof ORDER[0] && n < 40; j++) {
      int have = 0;
      for (int i = 0; i < i18n_lang_count(); i++)
        if (!strcmp(i18n_lang_code(i), ORDER[j]))
          have = 1;
      if (!have)
        continue;
      snprintf(s->dynS[n], 64, "%s", ORDER[j]);
      s->dyn[n].v = s->dynS[n];
      s->dyn[n].lb = i18n_lang_name(ORDER[j]);
      n++;
    }
    s->opts = s->dyn;
    s->nopts = n;
  }
  set_act(&partyS[0], "__partyMenu", "Watch party", "Start one, invite another device on this account, or leave");
  set_s(&partyS[1], "partyOn", "Get watch party invites", "Off: this device never asks the watch party server for invites", OO, 2,
        "true");
  int nl = lang_opts(), nk = keys_opts(), na = addon_opts(), nr = recs_opts(), ncam = cams_opts();
  set_act(&acctS[0], "__logout", "Log out", S.acct);
  acctS[0].raw = 1;
  int nprof = 0;
  {
    const char *svc = acct_is_nuvio() ? "Nuvio" : "Stremio",
               *other = acct_is_nuvio() ? "Stremio" : "Nuvio"; /* which account is in use, and the way to the other */
    set_act(&profS[nprof], "__acctinfo", T1("Using {s}", "s", svc), S.acct);
    profS[nprof++].raw = 1;
    if (nv_configured()) {
      int kept = acct_other_kept();
      set_act(&profS[nprof], kept ? "__acctswitch" : "__acctadd",
              T1(kept ? "Switch to {s}" : "Add a {s} account", "s", other),
              T(kept ? "Both stay signed in" : "This account stays signed in"));
      profS[nprof++].raw = 1;
    }
  }
  if (acct_is_nuvio()) {
    set_act(&profS[nprof++], "__profiles", "Switch profile", "See who\xe2\x80\x99s watching");
    set_s(&profS[nprof++], "askProfile", "Ask who\xe2\x80\x99s watching at start",
          "Off: straight into the last profile", OO, 2, "true");
  }
  int nab = about_opts();
  /* grouped by task: what you watch, what the screens look like, account and system; Log out on its own, last */
  Cat c[] = {
    { "Watch", "Playback", "set_play", "Seek step, next episode, picture size", NULL, playS, 6,
      0 }, /* (the count: play_layout) */
    { "Watch", "Subtitles", "set_subs", "Language, size, colour, opacity, background", "subs", subsS, 9, 0 },
    { "Watch", "Audio", "set_aud", "Default audio language, DTS, interface sounds", NULL, audS, naud, 0 },
    { "Watch", "For You", "g_spark", "Recommendations on Home, region, languages", NULL, recsS, nr, 0 },
    { "Screens", "Appearance", "set_look", "Accent colour, Catalogue tab, Anime tab", "look", lookS, nlook, 0 },
    { "Screens", "Language", "set_lang", "The language of the app", NULL, langS, nl, 0 },
    { "Account and system", "Account", "set_acct", "Stremio or Nuvio, and your profiles", NULL, profS, nprof, 0 },
    { "Account and system", "Addons", "set_addon", "", NULL, addonS, na, 0 },
    { "Account and system", "Keys", "set_keys", "Titles in your language, ratings and reviews", "keys", keyS, nk, 0 },
    { "Account and system", "Watch party", "set_party", "Watch together, from different places", NULL, partyS, 2, 0 },
    { "Account and system", "Cameras", "set_cam", "Watch your security cameras here", NULL, camS, ncam, 0 },
    { "Account and system", "About", "info", "Version, updates and logs", "about", supS, nab, 0 },
    { "", "Log out", "set_out", "", NULL, acctS, 1, 1 }
  };
  ncat = 0;
  for (int i = 0; i < (int)(sizeof c / sizeof c[0]) && i < NCAT; i++)
    if (c[i].opts != keyS || nk)
      cats[ncat++] = c[i];
  play_layout();
  S.dirty = 1;
  best_caps_probe(caps_known, NULL); /* (the Dolby Vision row, once the TV has said) */
}
static const char *cur_val(const Setting *o) {
  const char *v = store_get(o->k, o->d);
  return o == &lookS[0] && !strcmp(v, "duo") ? "adaptive" : v;
}
static int is_switch(const Setting *o) {
  return !o->action && !o->info && o->nopts == 2 && !strcmp(o->opts[0].v, "true") && !strcmp(o->opts[1].v, "false");
}
static const char *val_text(const Setting *o, char *buf, size_t cap) {
  if (o->off)
    return T("No drive");
  const char *cur = cur_val(o);
  if (!strcmp(o->k, "uiLang")) {
    if (!strcmp(cur, "auto")) {
      snprintf(buf, cap, "%s", T1("Auto ({lang})", "lang", i18n_lang_name(i18n_tv_lang())));
      return buf;
    }
    return i18n_lang_name(cur);
  }
  for (int i = 0; i < o->nopts; i++)
    if (!strcmp(o->opts[i].v, cur))
      return T(o->opts[i].lb);
  return o->nopts ? T(o->opts[0].lb) : "";
}
/* a new category's settings come in from the side the focus moved to */
static void show_cat(int i, int dir) {
  S.shown = i;
  S.optsAt = app_now();
  S.optsDir = dir;
  S.dirty = 1;
  S.raShown = -1;
}
static void enter(const void *p) {
  (void)p;
  const char *email = sb_user_email();
  char prem[96] = ""; /* (a Premium account says until when; any other, nothing) */
  cJSON *u = store_node("user");
  const char *pe = js_str(u, "premium_expire", NULL);
  if (pe && strncmp(pe, "000", 3)) {
    struct tm tm;
    memset(&tm, 0, sizeof tm);
    if (sscanf(pe, "%d-%d-%d", &tm.tm_year, &tm.tm_mon, &tm.tm_mday) == 3) {
      tm.tm_year -= 1900;
      tm.tm_mon--;
      time_t t = timegm(&tm);
      if (t > time(NULL)) {
        char d[64];
        strftime(d, sizeof d, "%a %b %d %Y", &tm);
        snprintf(prem, sizeof prem, "%s", T1("Premium until {d}", "d", d));
      }
    }
  }
  if (acct_is_nuvio())
    snprintf(prem, sizeof prem, "Nuvio  \xc2\xb7  %s", nv_profile_name());
  snprintf(S.acct, sizeof S.acct, "%s%s%s", email && *email ? email : T("Signed in"), prem[0] ? "  ·  " : "", prem);
  build();
  S.zone = 0;
  S.cat = 0;
  S.idx = 0;
  S.pick = -1;
  show_cat(0, 1);
  tween_set(&S.catsY, 0);
  tween_set(&S.optsY, 0);
  tween_set(&S.pickY, 0);
  tween_set(&S.pkA, 0);
  tween_set(&S.pkX, 0);
  tween_set(&S.loA, 1);
  memset(&S.hc, 0, sizeof S.hc);
  memset(&S.ho, 0, sizeof S.ho);
  memset(&S.hp, 0, sizeof S.hp);
  S.enterAt = app_now();
  S.keysAt = -10;
  S.keysZone = 0;
}
static void acct_landed(void) {
  board_invalidate_all();
  topNav.idx = NAV_HOME;
  app_go(SCR_HOME, NULL, 1);
  sync_after_switch();
  profiles_at_start();
} /* another account is in use: its Home, its "Who's watching?" */
static void acct_swap(void) {
  acct_switch();
  acct_landed();
}
static void acct_add(void) {
  static char arg[8];
  snprintf(arg, sizeof arg, "add:%d", acct_is_nuvio() ? 0 : 1);
  acct_begin_add();
  board_invalidate_all();
  app_go(SCR_LOGIN, arg, 1);
}
static void logout(void) {
  toast(T("Signing out…"), 1500, NULL);
  sb_logout();
  board_invalidate();
  if (acct_restore_kept())
    acct_landed();
  else
    app_go(SCR_LOGIN, NULL, 1);
} /* (the other account, if one is kept, carries on) */
static void on_sync_addons(int changed, void *ud) {
  (void)ud;
  toast(T(changed ? "Addons updated" : "Addons up to date"), 2000, NULL);
  if (changed)
    board_invalidate();
  cats[5].n = addon_opts();
  subs_provider_opts();
  if (S.cat == 5 && S.idx >= cats[5].n)
    S.idx = cats[5].n - 1;
  S.dirty = 1;
}
static void on_sync_lib(int changed, void *ud) {
  (void)ud;
  if (changed)
    board_invalidate();
}
static void sync_now(void) {
  if (acct_is_nuvio())
    nv_addons_force_next();
  toast(T("Syncing…"), 1500, NULL);
  sb_pull_library(on_sync_lib, NULL);
  sb_sync_addons(on_sync_addons, NULL);
}
/* the best stream: switched on only once the line is measured (once, kept); the row says why meanwhile */
static int ab_busy(const Setting *o) {
  return !strcmp(o->k, "autoBest") && best_speed_busy();
}
static void on_speed(int ok, double mbps, void *ud) {
  (void)mbps;
  (void)ud;
  if (!ok) {
    toast(T("Could not check the connection. Try again in a moment"), 2600, NULL);
    return;
  }
  store_set("autoBest", "true");
  toast(T1("Your connection: {n} Mbps. Play now starts the best stream", "n", store_get("netMbps", "0")), 3800, NULL);
}
/* the bar's words change; the tab's page, were it the one to go back to, becomes Shows */
static void catalogue_tab_changed(void) {
  topnav_relayout();
  if (!app_catalogue_on() && board_disc_type() == 3) {
    if (form_touch())
      phone_tab_gone(3);
    board_disc_type_set(1);
  }
}
/* the Anime tab: its word on the bar, the Kitsu addon kept on this device (not in the account), the recommendations
   leaving anime out of Shows and Movies */
static void anime_tab_changed(void) {
  int on = app_anime_on();
  topnav_relayout();
  anime_addon_set(on);
  recs_set_no_anime(on);
  board_anime_changed();
  if (!on) {
    if (board_disc_type() == 4) {
      if (form_touch())
        phone_tab_gone(4);
      board_disc_type_set(1);
    }
    board_anime_off();
  }
}
int settings_apply_pref(const char *k, const char *v) {
  if (!strcmp(store_get(k, ""), v))
    return 0;
  if (!strcmp(k, "autoBest") && !strcmp(v, "true") && !best_on()) {
    if (!best_speed_busy()) {
      best_caps_probe(NULL, NULL);
      best_speed_run(on_speed, NULL);
    }
    return 1;
  } /* (on only once this TV's line is measured, as here) */
  if (!strcmp(k, "uiLang")) {
    store_set("uiLang", v);
    i18n_init(plat_asset_dir(), v);
    text_set_rtl(i18n_rtl());
    text_gc();
    board_invalidate(); /* the whole app in the phone's language, at once */
    if (SCR == SCR_SET) {
      int c = S.cat, i = S.idx, z = S.zone;
      enter(NULL);
      S.cat = c;
      S.idx = i;
      S.zone = z == 2 ? 1 : z;
      show_cat(c, 0);
      S.enterAt = app_now() - 10;
    }
    return 1;
  }
  store_set(k, v);
  S.dirty = 1;
  if (!strcmp(k, "catalogueTab"))
    catalogue_tab_changed();
  if (!strcmp(k, "animeTab"))
    anime_tab_changed();
  if (!strcmp(k, "netLogs"))
    net_logs_set(v);
  if (!strcmp(k, "haLink")) {
    cam_ha_apply();
    cams_rows_again();
  }
  if (!strcmp(k, "recsLang1")) {
    if (v[0] && !strcmp(store_get("recsLang2", ""), v))
      store_set("recsLang2", "");
    recs_rows_again();
  }
  if (!strcmp(k, "bingeWatch"))
    store_set("enableNextVideo", v);
  if (!strcmp(k, "bgTrailer"))
    play_layout();
  if (!strcmp(k, "accent"))
    accent_apply();
  return 1;
}
static void ab_tick(void) {
  {
    const char *m = cur_val(&lookS[0]),
               *d = !strcmp(m, "logo")       ? "Dynamic: the colours of the logo of the title you open"
                    : !strcmp(m, "adaptive") ? "Dynamic: the colours of the poster of the title you open"
                                             : "One colour for highlights and playback controls";
    if (strcmp(lookS[0].ds, d)) {
      snprintf(lookS[0].ds, sizeof lookS[0].ds, "%s", d);
      S.dirty = 1;
    }
  }
  best_tick();
  /* (the row's words are made here, translated, with the kept speed in them) */
  char d[192];
  if (best_speed_busy())
    snprintf(d, sizeof d, "%s", T("Testing your speed. Stay here a few seconds"));
  else if (best_on())
    snprintf(d, sizeof d, "%s",
             T1("Set for {n} Mbps. New network? Switch off and on again", "n", store_get("netMbps", "0")));
  else
    snprintf(d, sizeof d, "%s", T("Play starts the best stream for this TV and your internet speed"));
  if (strcmp(playBase[4].ds, d)) {
    snprintf(playBase[4].ds, sizeof playBase[4].ds, "%s", d);
    playBase[4].raw = 0;
    play_layout();
    S.dirty = 1;
  }
}
static void set_val(Setting *o, const char *v, int dir);
static struct {
  Setting *o;
  int dir, ok;
} titleAsk;
static void on_title_warned(int yes, void *ud) {
  (void)ud;
  if (!yes || !titleAsk.o)
    return;
  titleAsk.ok = 1;
  set_val(titleAsk.o, "title", titleAsk.dir);
  titleAsk.ok = 0;
}
static void set_val(Setting *o, const char *v, int dir) {
  if (!strcmp(o->k, "bgPreview") && !strcmp(v, "title") &&
      !titleAsk.ok) { /* its cost is said before it is on: the choice stays with the viewer */
    titleAsk.o = o;
    titleAsk.dir = dir;
    confirm_show(
        T("Use your addons for previews?"),
        T("Previews from your addons can use up your rate limit on public services, and films may stop playing until it refills. Use this only with a self-hosted AIOStreams or a provider with no limit."),
        T("Use it anyway"), T("Cancel"), on_title_warned, NULL);
    return;
  }
  if (strcmp(store_get(o->k, o->d ? o->d : ""), v)) {
    sound_play(SND_TOGGLE);
  } /* a switch or a choice: its own tone, and the glows feel it */
  if (!strcmp(o->k, "autoBest") && !strcmp(v, "true") && !best_on()) {
    if (!best_speed_busy()) {
      best_caps_probe(NULL, NULL);
      best_speed_run(on_speed, NULL);
    }
    return;
  }
  if (!strcmp(o->k, "uiLang")) {
    if (strcmp(v, store_get("uiLang", "auto"))) {
      store_set("uiLang", v);
      i18n_init(plat_asset_dir(), v);
      text_set_rtl(i18n_rtl());
      text_gc();
      board_invalidate();
      int c = S.cat, i = S.idx, z = S.zone;
      enter(NULL);
      S.cat = c;
      S.idx = i;
      S.zone = z == 2 ? 1 : z;
      show_cat(c, 0);
      S.enterAt = app_now() - 10;
    }
    return;
  } /* the same place, in the new language */
  store_set(o->k, v);
  S.dirty = 1;
  if (!strcmp(o->k, "catalogueTab"))
    catalogue_tab_changed();
  if (!strcmp(o->k, "animeTab"))
    anime_tab_changed();
  if (!strcmp(o->k, "netLogs"))
    net_logs_set(v);
  if (!strcmp(o->k, "haLink")) {
    cam_ha_apply();
    cams_rows_again(); /* the row that sets it up comes and goes with it */
    return;
  }
  if (!strcmp(o->k, "recsLang1")) {
    if (v[0] && !strcmp(store_get("recsLang2", ""), v))
      store_set("recsLang2", "");
    recs_rows_again();
  } /* the second list never offers the main one */
  if (!strcmp(o->k, "bgTrailer"))
    play_layout(); /* its volume row comes and goes with it, right under it */
  if (!strcmp(o->k, "homeLayout"))
    recs_rows_again(); /* "Card opens after" is there only with the cinematic Home */
  if (!strncmp(o->k, "adOn_", 5)) {
    board_invalidate();
    cats[5].n = addon_opts();
    subs_provider_opts();
    return;
  } /* an addon on/off here: rows, metadata and streams follow */
  if (!strcmp(o->k, "bingeWatch"))
    store_set("enableNextVideo", v);
  if (!strcmp(o->k, "accent"))
    accent_apply();
  /* only the row changes: a value slides in from the side pressed */
  if (S.idx < MAXROWS && !is_switch(o)) {
    RowA *r = &S.ra[S.idx];
    r->vAt = app_now();
    r->vDir = dir;
  }
}

/* ---- layout ---- */
static float about_h(void);
static float right_w(const Setting *o,
                     int focused) { /* what sits right of the words: a switch, a value with its arrows */
  if (ab_busy(o))
    return 24 + 300; /* the live speed and its ring */
  if (is_switch(o) && !o->action && !o->info)
    return 24 + 64;
  if (o->action || o->info)
    return 0;
  char vb[128];
  const char *vt = val_text(o, vb, sizeof vb);
  return 24 + text_width(vt, 26, 600, 0) + text_width(" \xe2\x80\xba", 26, 600, 0) +
         (focused ? text_width("\xe2\x80\xb9 ", 26, 600, 0) : 0);
}
#define DS_PX 24 /* a setting's description: 24 px on 32 px lines, at most 3 lines */
#define DS_LH 32.0f
/* the words under a row: only About's rows and the best stream's (its connection measured) keep them */
static int keep_ds(const Setting *o) {
  return (o >= supS && o < supS + sizeof supS / sizeof *supS) || !strcmp(o->k, "autoBest") ||
         !strcmp(o->k, "bgPreview") || !strcmp(o->k, "__tmdbKey") || !strncmp(o->k, "__tmdb", 6);
} /* (bgPreview: its warning about rate limits has to be read; the TMDB key: how to add it) */
static int ds_lines(const Setting *o) {
  if (!o->ds[0] || !keep_ds(o))
    return 0;
  int n = text_wrap_count(o->raw ? o->ds : T(o->ds), CLW - 48 - right_w(o, 0), 3, DS_PX, 400, 0);
  return n < 1 ? 1 : n;
}
static unsigned hash_s(const char *s, unsigned h) {
  while (*s)
    h = h * 31 + (unsigned char)*s++;
  return h;
}
/* what a row draws beside its words, measured once: again when the layout is redone, its value or the language
   changes (a value set from elsewhere is caught by the comparison) */
typedef struct {
  const Setting *o;
  unsigned lay, lg;
  int busy, nl;
  char v[256], vt[128];
  float rw[2], aw, bw, vw;
} RowC;
static RowC rowC[MAXROWS];
static unsigned layVer;
static const RowC *row_c(const Setting *o, int i) {
  RowC *c = &rowC[i];
  const char *cur = cur_val(o);
  int busy = ab_busy(o);
  if (c->o == o && c->lay == layVer && c->lg == i18n_gen() && c->busy == busy && !strcmp(c->v, cur ? cur : ""))
    return c;
  c->o = o;
  c->lay = layVer;
  c->lg = i18n_gen();
  c->busy = busy;
  snprintf(c->v, sizeof c->v, "%s", cur ? cur : "");
  c->rw[0] = right_w(o, 0);
  c->rw[1] = right_w(o, 1);
  c->nl = ds_lines(o);
  char vb[128];
  snprintf(c->vt, sizeof c->vt, "%s", val_text(o, vb, sizeof vb));
  c->aw = text_width(" \xe2\x80\xba", 26, 600, 0);
  c->bw = text_width("\xe2\x80\xb9 ", 26, 600, 0);
  c->vw = text_width(c->vt, 26, 600, 0);
  return c;
}
static void layout(void) {
  S.dirty = 0;
  layVer++;
  /* the categories: a group's name (22 px on 28, 30 above, 10 below), rows of 64 with 4 between; Log out under a line
   */
  float y = 0;
  const char *g = NULL;
  int k = 2; /* child 1 is the highlight: the entrance delays count from there */
  for (int i = 0; i < ncat; i++) {
    S.grpY[i] = -1;
    S.gap[i] = 0;
    if (!g || strcmp(cats[i].g, g)) {
      if (g)
        y += cats[i].g[0] ? 30 - ROWGAP : 22 - ROWGAP;
      g = cats[i].g;
      if (g[0]) {
        S.grpY[i] = y;
        S.grpK[i] = k++;
        y += 28 + 10;
      } else {
        S.gap[i] = 1;
        S.grpY[i] = y;
        S.grpK[i] = k++;
        y += 1 + 18;
      }
    }
    S.catY[i] = y;
    S.catK[i] = k++;
    y += 64 + ROWGAP;
  }
  S.catsH = y - ROWGAP;
  /* the shown category's settings: the heading, a preview, then the rows (68 at least, 16 above and below the words) */
  const Cat *c = &cats[S.shown];
  S.prevH = !c->prev                    ? 0
            : !strcmp(c->prev, "about") ? about_h() + 14
            : !strcmp(c->prev, "look")  ? LOOK_H + 6
            : !strcmp(c->prev, "keys")  ? KEYS_H + 14
                                        : 210 + 14;
  y = HEADH + 18 + S.prevH;
  S.optN = c->n < MAXROWS ? c->n : MAXROWS;
  int same = S.raShown == S.shown;
  static RowA old[MAXROWS];
  static float oldY[MAXROWS];
  int oldN = S.optN0;
  memcpy(old, S.ra, sizeof old);
  memcpy(oldY, S.optY, sizeof oldY);
  for (int i = 0; i < S.optN; i++) {
    const Setting *o = &c->opts[i];
    int nl = ds_lines(o);
    float h = 16 + 34 + (nl ? 4 + nl * DS_LH : 0) + 16;
    if (h < 68)
      h = 68;
    S.optY[i] = y;
    S.optH[i] = h;
    y += h + ROWGAP;
    RowA *r = &S.ra[i];
    unsigned hs = hash_s(o->ds, hash_s(o->lb, 7)), kh = hash_s(o->k, 3);
    int on = is_switch(o) && !strcmp(cur_val(o), "true");
    if (!same) {
      memset(r, 0, sizeof *r);
      tween_set(&r->swK, on);
      tween_set(&r->swC, on);
      r->vAt = r->txAt = -10;
    } else {
      int j = -1;
      for (int q = 0; q < oldN && q < MAXROWS; q++)
        if (old[q].kh == kh) {
          j = q;
          break;
        } /* the same row, maybe moved */
      if (j >= 0) {
        *r = old[j];
        if (j != i || oldY[j] != S.optY[i]) {
          tween_set(&r->dy, oldY[j] + old[j].dy.v - S.optY[i]);
          tween_to(&r->dy, 0, 0.28f, GLIDE_EASE);
        }
      } /* it glides to its new place */
      else {
        memset(r, 0, sizeof *r);
        tween_set(&r->swK, on);
        tween_set(&r->swC, on);
        r->vAt = -10;
        r->txAt = app_now();
        tween_set(&r->dy, -14);
        tween_to(&r->dy, 0, 0.28f, GLIDE_EASE);
      } /* a new row: in from just above, its words fading in */
      if (r->hash != hs && j >= 0)
        r->txAt = app_now();
      tween_to(&r->swK, on, 0.26f, EASE_SNAP);
      tween_to(&r->swC, on, 0.22f, EASE_CSS_EASE);
    } /* changed words fade in, a knob glides */
    r->hash = hs;
    r->kh = kh;
  }
  S.optN0 = S.optN;
  S.optTot = y - ROWGAP + 28;
  S.raShown = S.shown;
}

/* ---- the highlight ---- */
#define SUBIN 52.0f /* a sub-setting: set in under the one it belongs to */
static float hlIn; /* the inset of the row the highlight goes to (set before hl_to) */
static uint32_t hl_col(const Hl *p) {
  return p->ct.on ? col_mix(p->from, p->to, ease_apply(EASE_CSS_EASE, timer_x(&p->ct))) : p->to;
}
static void hl_to(Hl *p, float y, float h, int on, uint32_t col) {
  int snap = on && !p->on;
  p->on = on; /* it appears in place, and glides from then on */
  tween_to(&p->a, on ? 1 : 0, 0.16f, EASE_CSS_EASE);
  if (on) {
    if (snap) {
      tween_set(&p->y, y);
      tween_set(&p->h, h);
      tween_set(&p->in, hlIn);
    } else {
      tween_to(&p->y, y, 0.24f, EASE_SNAP);
      tween_to(&p->h, h, 0.24f, EASE_SNAP);
      tween_to(&p->in, hlIn, 0.24f, EASE_SNAP);
    }
  }
  if (col != p->to) {
    p->from = snap || p->a.v <= 0.001f ? col : hl_col(p);
    p->to = col;
    if (p->from != col)
      timer_start(&p->ct, 0.2f);
  }
}
static void hl_tick(Hl *p, float dt) {
  tween_tick(&p->in, dt);
  tween_tick(&p->y, dt);
  tween_tick(&p->h, dt);
  tween_tick(&p->a, dt);
  timer_tick(&p->ct, dt);
  timer_tick(&p->pr, dt);
}
static void hl_press(Hl *p) {
  timer_start(&p->pr, 0.25f);
} /* OK: the highlight gives under the press */
static void hl_draw(const Hl *p, float x, float w, float oy) {
  if (p->a.v <= 0.001f)
    return;
  float s = 1;
  if (p->pr.on) {
    float t = p->pr.t;
    s = t < 0.09f ? 1 - 0.03f * ease_apply(EASE_SNAP, t / 0.09f)
                  : 0.97f + 0.03f * ease_apply(EASE_SNAP, (t - 0.09f) / 0.16f);
  }
  float y = oy + p->y.v, h = p->h.v;
  if (s != 1)
    gfx_scale_push(s, s, x + w / 2, y + h / 2);
  gfx_rrect(x, y, w, h, 16, col_alpha(hl_col(p), p->a.v));
  if (s != 1)
    gfx_scale_pop();
}

/* ---- the drill-in choice list ---- */
static void open_pick(void) {
  const Setting *o = &cats[S.cat].opts[S.idx];
  if (o == &subsS[1])
    subs_provider_opts();
  const char *cur = cur_val(o);
  S.pick = 0;
  for (int j = 0; j < o->nopts; j++)
    if (!strcmp(o->opts[j].v, cur))
      S.pick = j;
  S.zone = 2;
  tween_to(&S.pkA, 1, 0.22f, EASE_CSS_EASE);
  tween_to(&S.pkX, 1, 0.26f, EASE_SNAP);
  tween_set(&S.pickY, 0);
  S.pickAt = app_now();
  memset(&S.hp, 0, sizeof S.hp);
}
static void close_pick(void) {
  S.zone = 1;
  S.pick = -1;
  tween_to(&S.pkA, 0, 0.22f, EASE_CSS_EASE);
  tween_to(&S.pkX, 0, 0.26f, EASE_SNAP);
}
static void close_pick(void);
static int key(int k) {
  if (form_touch() && k == K_BACK) {
    if (S.zone == 2) {
      close_pick();
      return 1;
    }
    if (S.zone == 1) {
      S.zone = 0;
      return 1;
    }
    return 0;
  }
  if (k == K_OK)
    hl_press(S.zone == 0 ? &S.hc : S.zone == 2 ? &S.hp : &S.ho);
  if (S.zone == 2) {
    Setting *o = &cats[S.cat].opts[S.idx];
    if (k == K_UP) {
      if (S.pick > 0)
        S.pick--;
      else
        nudge_start(&S.nudge, k);
    } else if (k == K_DOWN) {
      if (S.pick < o->nopts - 1)
        S.pick++;
      else
        nudge_start(&S.nudge, k);
    } else if (k == K_RIGHT)
      nudge_start(&S.nudge, k);
    else if (k == K_OK) {
      const char *v = o->opts[S.pick].v;
      close_pick();
      set_val(o, v, 0);
      return 1;
    } else if (k == K_LEFT || k == K_BACK) {
      close_pick();
      return 1;
    }
    return 1;
  }
  if (S.zone == 0) {
    int c = S.cat;
    if (cats[c].out && (k == K_OK || k == K_RIGHT)) {
      if (k == K_OK)
        logout();
      else
        nudge_start(&S.nudge, k);
      return 1;
    } /* Log out: OK signs out, nothing to open */
    if (k == K_DOWN) {
      if (c < ncat - 1)
        S.cat++;
      else
        nudge_start(&S.nudge, k);
    } else if (k == K_LEFT)
      nudge_start(&S.nudge, k);
    else if (k == K_UP) {
      if (c > 0)
        S.cat--;
      else {
        topnav_focus();
        return 1;
      }
    } else if (k == K_RIGHT || k == K_OK) {
      S.zone = 1;
      S.idx = 0;
    } else if (k == K_BACK)
      return 0;
    if (S.cat != c && !cats[S.cat].out) {
      S.idx = 0;
      show_cat(S.cat, S.cat > c ? 1 : -1);
    } /* on Log out the last settings stay, dimmed */
    return 1;
  }
  Cat *cat = &cats[S.cat];
  Setting *op = S.idx < cat->n ? &cat->opts[S.idx] : NULL;
  if (best_speed_busy()) {
    if (k == K_BACK) {
      best_speed_cancel();
      toast(T("Speed test stopped"), 1800, NULL);
    } else
      nudge_start(&S.nudge, k);
    return 1;
  } /* the test: held on its row, in view, till it lands; Back stops it */
  if (wnBtn) {
    if (cat->opts != supS)
      wnBtn = 0;
    else {
      if (k == K_OK)
        welcome_show_whatsnew();
      else if (k == K_DOWN)
        wnBtn = 0;
      else if (k == K_LEFT || k == K_BACK) {
        wnBtn = 0;
        S.zone = 0;
      } else
        nudge_start(&S.nudge, k);
      return 1;
    }
  }
  if (k == K_UP && S.idx == 0 && cat->opts == supS) {
    wnBtn = 1;
    return 1;
  } /* up from About's first row: What's new */
  if ((k == K_PLAYPAUSE || k == K_PLAY) && op && !strncmp(op->k, "__cam", 5) && isdigit((unsigned char)op->k[5])) {
    Camera c; /* Play on a camera: it floats in the corner (the one picked) */
    if (cam_get(atoi(op->k + 5), &c))
      campip_open(&c);
    cams_rows_again();
    return 1;
  }
  if (op && op->off && (k == K_OK || k == K_RIGHT)) {
    nudge_start(&S.nudge, k);
    return 1;
  } /* a greyed row: read, not changed */
  if (op && op->off && k == K_LEFT) {
    S.zone = 0;
    return 1;
  } /* (and Left goes back to the list: it has no values to flick through) */
  if (k == K_DOWN) {
    int j = S.idx + 1;
    if (j < cat->n)
      S.idx = j;
    else
      nudge_start(&S.nudge, k);
  } /* greyed rows can be reached (and read), they just do nothing */
  else if (k == K_UP) {
    int j = S.idx - 1;
    if (j >= 0)
      S.idx = j;
    else
      nudge_start(&S.nudge, k);
  } else if (k == K_BACK) {
    S.zone = 0;
    return 1;
  } else if ((k == K_LEFT || k == K_RIGHT) && op && op->info) {
    if (k == K_LEFT)
      S.zone = 0;
    else
      nudge_start(&S.nudge, k);
  } else if (k == K_RIGHT && op && !strncmp(op->k, "__cam", 5) && isdigit((unsigned char)op->k[5])) {
    cameras_edit(atoi(op->k + 5));
    return 1;
  } else if (k == K_RIGHT && op && op->action)
    nudge_start(&S.nudge, k);
  else if ((k == K_LEFT || k == K_RIGHT) && op && !op->action &&
           op->nopts > 0) { /* flick through the values: applied at once */
    if (!strcmp(op->k, "uiLang")) {
      open_pick();
      return 1;
    } /* a new language restarts the app: choose it in the list */
    if (is_switch(op)) {
      set_val(op, k == K_RIGHT ? "true" : "false", 0);
      return 1;
    }
    const char *cur = cur_val(op);
    int ci = 0;
    for (int i = 0; i < op->nopts; i++)
      if (!strcmp(op->opts[i].v, cur))
        ci = i;
    ci = (ci + (k == K_RIGHT ? 1 : -1) + op->nopts) % op->nopts;
    set_val(op, op->opts[ci].v, app_mirror_key(k) == K_RIGHT ? 1 : -1);
    return 1;
  } else if (k == K_LEFT)
    S.zone = 0;
  else if (k == K_OK && op) {
    if (op->info)
      return 1;
    if (op->action) {
      if (!strcmp(op->k, "__coll")) {
        coll_card();
        return 1;
      }
      if (!strcmp(op->k, "__tmdb")) {
        qrcard_show_tmdb(on_tmdb_card, NULL);
        return 1;
      }
      if (!strcmp(op->k, "__recsNow")) {
        recs_refresh();
        toast(T("Getting new picks"), 2000, NULL);
        return 1;
      }
      if (!strcmp(op->k, "__tmdbKey")) {
        qrcard_show_tmdb(on_tmdb_card, NULL);
        return 1;
      } /* the same card as Settings > Keys (a paste card on a computer, the code on a TV) */
      if (!strcmp(op->k, "__tmdbOff")) {
        tmdb_key_clear();
        relang();
        recs_rows_again();
        toast(T("TMDB key removed"), 2000, NULL);
        return 1;
      }
      if (!strcmp(op->k, "__tmdbNuvio")) {
        nv_use_tmdb_key();
        relang();
        recs_rows_again();
        toast(T("Getting the key from your Nuvio account\xe2\x80\xa6"), 2000, NULL);
        return 1;
      }
      if (!strcmp(op->k, "__trakt")) {
        qrcard_show_trakt(on_trakt_card, NULL);
        return 1;
      }
      if (!strcmp(op->k, "__traktOff")) {
        trakt_key_clear();
        relang();
        toast(T("The Trakt id is gone"), 2000, NULL);
        return 1;
      }
      if (!strcmp(op->k, "__keys")) {
        settings_open_keys();
        return 1;
      }
      if (!strcmp(op->k, "__partyMenu")) {
        party_menu_open();
        return 1;
      }
      if (!strncmp(op->k, "__cam", 5)) {
        Camera c;
        if (!strcmp(op->k, "__camGrid"))
          camgrid_open();
        else if (!strcmp(op->k, "__camPip")) {
          campip_toggle();
          cams_rows_again(); /* (its row says close now, or float) */
        } else if (!strcmp(op->k, "__camPhone"))
          cameras_add_phone();
        else if (!strcmp(op->k, "__camHa"))
          cameras_ha_card();
        else if (!strcmp(op->k, "__camTv"))
          cameras_edit(-1);
        else if (cam_get(atoi(op->k + 5), &c))
          cameras_view(&c);
        return 1;
      }
      if (!strcmp(op->k, "__acctswitch"))
        acct_swap();
      else if (!strcmp(op->k, "__acctadd"))
        acct_add();
      else if (!strcmp(op->k, "__sync"))
        sync_now();
      else if (!strcmp(op->k, "__profiles"))
        profiles_open(PF_SWITCH);
      else if (!strcmp(op->k, "__logs"))
        logcard_show();
      else if (!strcmp(op->k, "__guide"))
        welcome_show_guide();
      else if (!strcmp(op->k, "__upd"))
        update_install();
      else if (!strcmp(op->k, "__check"))
        update_check(1);
      else if (!strcmp(op->k, "__logout"))
        logout();
      return 1;
    } /* (only Log out signs out: a row with no action of its own does nothing) */
    if (is_switch(op)) {
      set_val(op, !strcmp(cur_val(op), "true") ? "false" : "true", 0);
      return 1;
    } /* a switch: OK flips it */
    open_pick();
    return 1;
  }
  return 1;
}
static void tick_phone(float dt);
static void tick(float dt) {
  if (form_touch())
    tick_phone(dt);
  ab_tick();
  {
    static int ck;
    int c = tmdb_key_check_state();
    if (c != ck) {
      int was = ck;
      ck = c; /* a pasted or Nuvio key checked: say how it went, the row follows */
      if (was == TK_CHECKING)
        toast(c == TK_KEPT  ? T("TMDB key added: getting your picks")
              : c == TK_BAD ? T("TMDB did not accept that key")
                            : T("TMDB did not answer: try again in a moment"),
              2500, NULL);
      recs_rows_again();
      relang();
    }
  } /* (Settings > Keys says where the key comes from) */
  if (usb_serial() != usbSeen) {
    usb_row();
    play_layout();
    S.dirty = 1;
  } /* a drive came or went, or its switch moved */
  cam_poll(); /* a camera the phone saved while the page was open */
  if (cam_generation() != camSeen)
    cams_rows_again();
  if (update_serial() != aboutSeen) {
    for (int i = 0; i < ncat; i++)
      if (cats[i].opts == supS) {
        cats[i].n = about_opts();
        if (S.cat == i && S.idx >= cats[i].n)
          S.idx = cats[i].n - 1;
      }
    S.dirty = 1;
  } /* the update moved on: its rows follow */
  if (S.dirty)
    layout();
  nudge_tick(&S.nudge, dt);
  tween_tick(&S.catsY, dt);
  tween_tick(&S.optsY, dt);
  tween_tick(&S.pickY, dt);
  tween_tick(&S.pkA, dt);
  tween_tick(&S.pkX, dt);
  tween_tick(&S.loA, dt);
  hl_tick(&S.hc, dt);
  hl_tick(&S.ho, dt);
  hl_tick(&S.hp, dt);
  for (int i = 0; i < S.optN; i++) {
    tween_tick(&S.ra[i].swK, dt);
    tween_tick(&S.ra[i].swC, dt);
    tween_tick(&S.ra[i].dy, dt);
  }
  {
    int kz = S.zone + (best_speed_busy() ? 10 : 0);
    if (kz != S.keysZone) {
      S.keysZone = kz;
      S.keysAt = app_now();
    }
  } /* each new set of key hints fades in */
  /* the categories scroll only as far as the focus needs; the panel keeps the focused row clear of its bottom edge */
  float cb = S.catY[S.cat] + 64, cy = cb > COLH - 60 ? cb - COLH + 60 : 0;
  tween_to(&S.catsY, -cy, 0.22f, EASE_CSS_EASE);
  hl_to(&S.hc, S.catY[S.cat], 64, 1, S.zone == 0 ? SET_FOCUS : WHITE_A(46));
  tween_to(&S.loA, S.zone == 0 && cats[S.cat].out ? 0.25f : 1, 0.22f, EASE_CSS_EASE);
  int oz = S.zone != 0 && S.cat == S.shown && S.idx < S.optN;
  float oy = 0;
  if (oz) {
    float b = S.optY[S.idx] + S.optH[S.idx];
    if (b > CLH - 72) {
      oy = b - CLH + 72;
      float mx = S.optTot - CLH;
      if (mx < 0)
        mx = 0;
      if (oy > mx)
        oy = mx;
    }
  }
  tween_to(&S.optsY, -oy, 0.22f, EASE_CSS_EASE);
  if (S.zone != 1)
    wnBtn = 0;
  hlIn = oz && S.idx < cats[S.cat].n && cats[S.cat].opts[S.idx].sub ? SUBIN : 0;
  hl_to(&S.ho, oz ? S.optY[S.idx] : 0, oz ? S.optH[S.idx] : 68, oz && !wnBtn,
        oz && S.idx < cats[S.cat].n && cats[S.cat].opts[S.idx].off ? WHITE_A(46) : SET_FOCUS);
  if (S.zone == 2) {
    const Setting *o = &cats[S.cat].opts[S.idx];
    float height = PKH - (o == &lookS[0] ? LOOK_PICK_H : 0);
    float pb = S.pick * 72.0f + 68, pt = o->nopts * 72.0f - ROWGAP + 28, py = 0;
    if (pb > height - 72) {
      py = pb - height + 72;
      float mx = pt - height;
      if (mx < 0)
        mx = 0;
      if (py > mx)
        py = mx;
    }
    tween_to(&S.pickY, -py, 0.22f, EASE_SNAP);
    hl_to(&S.hp, S.pick * 72.0f, 68, 1, SET_FOCUS);
  }
}
/* ---- drawing ---- */
static float stag(int k) {
  return k <= 2 ? 0 : k <= 7 ? (k - 2) * 0.03f : k <= 10 ? 0.18f : 0.21f;
} /* the entrance stagger by child */
static float since(double at) {
  return (float)(app_now() - at);
}
static float MX(float x, float w) {
  return app_rtl() ? SB_W - x - w : x;
} /* mirrored for right-to-left */
static uint32_t hexcol(const char *h) {
  unsigned v = (unsigned)strtoul(h + 1, NULL, 16);
  return 0xff000000u | v;
}
/* Bundled preview artwork, with a Home backdrop as a fallback. */
static const char *demo_art(const char *file) {
  static char b[4][640];
  static int k;
  k = (k + 1) & 3;
  snprintf(b[k], sizeof b[k], "file://%s/guide/%s", plat_asset_dir(), file);
  return b[k];
}
#define PREV_BG demo_art("demo1.bg.webp")
static GLuint prev_backdrop(float w, float h, float *u0, float *v0, float *u1, float *v1) {
  float asp = 0;
  GLuint t = img_get(PREV_BG, 1280, 720, &asp);
  if (!t && img_failed(PREV_BG)) {
    static Item it;
    static int have = -1;
    static double triedAt;
    if (have <= 0 && app_now() - triedAt > 2) {
      char rn[8];
      triedAt = app_now();
      have = board_sample(&it, 1, rn, 0) > 0;
    }
    char b[512];
    if (have > 0 && sb_bg_mid(&it, b, sizeof b)[0])
      t = img_get(b, 1280, 720, &asp);
  }
  if (!t || asp <= 0)
    return 0;
  img_cover_uv(asp, w / h, 0, u0, v0, u1, v1);
  return t;
}
static void prev_frame(float x, float y, float w, float h,
                       float dim) { /* the picture, or the page's own dark when it has none */
  float u0, v0, u1, v1;
  GLuint t = prev_backdrop(w, h, &u0, &v0, &u1, &v1);
  if (t)
    gfx_image(t, x, y, w, h, 18, WHITE_A(255), u0, v0, u1, v1);
  else
    gfx_rrect(x, y, w, h, 18, RGB(0x1c, 0x1a, 0x24));
  if (dim > 0)
    gfx_rrect(x, y, w, h, 18, col_alpha(PAGE, dim));
}
/* Subtitles: the demo still, with the line drawn as the player draws it, in the chosen size, colour, edge and
   background. A change settles the line into its new look. */
static unsigned subSig;
static double subAt;
static GfxLayer subLayer;
static void preview_subs(float x, float y, float w, float h) {
  prev_frame(x, y, w, h, 0.25f);
  int sz = atoi(store_get("subtitleSize", "2"));
  static const int SZ[] = { 72, 80, 100, 120, 140, 160, 180 };
  if (sz < 0 || sz > 6)
    sz = 2;
  int px = (int)(34 * SZ[sz] / 100.0f + 0.5f);
  uint32_t col = hexcol(store_get("subsColor", "#ffffff")), ol = hexcol(store_get("subsOutlineColor", "#000000"));
  float bo = (float)atof(store_get("subsBgStyle", "0"));
  int opc = atoi(store_get("subsOpacity", "100"));
  float op = opc >= 50 && opc < 100 ? opc / 100.0f : 1;
  unsigned sig = (unsigned)px * 2654435761u ^ col ^ (ol << 1) ^ (unsigned)(bo * 1000) ^ (unsigned)opc << 20;
  if (sig != subSig) {
    if (subSig)
      subAt = app_now();
    subSig = sig;
  }
  gfx_rrect_v(x, y, w, h, 18, BLACK_A(0), BLACK_A(170)); /* the player's shade at the foot */
  const char *line = T("I came back to tell you something.");
  float maxW = w - 80, lh = text_line_height(px) * 1.1f;
  static int cPx, cN;
  static float cW, cMax;
  static unsigned cLg; /* measured once per size and language */
  if (cPx != px || cLg != i18n_gen() || cMax != maxW) {
    cPx = px;
    cLg = i18n_gen();
    cMax = maxW;
    cN = text_wrap_count(line, maxW, 2, px, 600, 0);
    cW = text_width(line, px, 600, 0);
  }
  int n = cN;
  float ty = y + h - 24 - n * lh;
  float ch =
      subAt > 0 ? ease_apply(EASE_OUT, (float)(app_now() - subAt) / 0.35f) : 1; /* a change: the line settles in */
  gfx_clip_push(x, y, w, h);
  gfx_opacity_push(0.4f + 0.6f * ch);
  gfx_offset_push(0, 8 * (1 - ch));
  /* below 100 % the line is drawn as the player draws it: once into a picture (at the top left, so a scroll of the
     page does not make it again), shown see-through where it goes */
  int lr = op < 1 ? gfx_layer_begin(&subLayer, sig ^ (unsigned)(maxW * 8) ^ (unsigned)n << 28 ^ i18n_gen() * 7919u)
                  : -2; /* -2 full opacity: drawn straight */
  if (lr == -1)
    gfx_opacity_push(op); /* (no offscreen drawing here: a plain fade) */
  float dx = lr == 1 ? -x : 0, dy = lr == 1 ? -(ty - 8) : 0;
  if (lr) {
    if (bo > 0) {
      float tw = cW > maxW ? maxW : cW;
      gfx_rrect(x + dx + w / 2 - tw / 2 - 18, ty + dy - 4, tw + 36, n * lh + 8, 10, BLACK_A((int)(bo * 220)));
    }
    for (int d = 0; d < 8; d++) {
      float an = d * 0.785f, ox = cosf(an) * 2.2f, oy = sinf(an) * 2.2f;
      text_draw_wrapped(line, x + dx + w / 2 + ox, ty + dy + oy, maxW, 2, px, 600, col_alpha(ol, 0.9f), 0, ALIGN_CENTER,
                        lh);
    }
    text_draw_wrapped(line, x + dx + w / 2, ty + dy, maxW, 2, px, 600, col, 0, ALIGN_CENTER, lh);
  }
  if (lr == -1)
    gfx_opacity_pop();
  if (lr >= 0) {
    gfx_offset_push(x, ty - 8);
    gfx_layer_end(&subLayer, op);
    gfx_offset_pop();
  }
  gfx_offset_pop();
  gfx_opacity_pop();
  gfx_clip_pop();
  gfx_ring(x, y, w, h, 18, 1.5f, WHITE_A(40));
}
/* Language: what a TMDB key brings, at a glance. One film as the app shows it without a key (English) and with
   one (the app's language; French shows the idea when the app is in English); every few seconds the right card's
   words sweep from English into the language, an accent line running ahead of them */
static void tmdb_card(float x, float y, float w, float h, const char *tag, const char *ti, const char *ds, int lit,
                      float a) {
  int rtl = app_rtl(), al = rtl ? ALIGN_RIGHT : ALIGN_LEFT;
  float pw = 104, ph = 156, px = rtl ? x + w - 16 - pw : x + 16, tx = rtl ? px - 18 : px + pw + 18, tw = w - pw - 50;
  gfx_rrect(x, y, w, h, 16, lit ? RGBA(16, 14, 24, 214) : RGBA(16, 14, 24, 170));
  gfx_ring(x, y, w, h, 16, lit ? 2 : 1, lit ? col_alpha(ACC, 0.85f) : WHITE_A(36));
  const char *pu = demo_art("demo3.poster.webp");
  GLuint pt = img_get_shaped(pu, (int)pw, (int)ph, 10, 0);
  if (!ph_picture(pt, px, y + (h - ph) / 2, pw, ph, 10, WHITE_A(lit ? 255 : 150)))
    ph_box(px, y + (h - ph) / 2, pw, ph, 10);
  float ty = y + 16;
  text_draw(tag, tx, ty, 18, 700, lit ? ACC3 : WHITE_A(150), 1.0f, tw, al);
  ty += text_line_height(18) + 8;
  gfx_opacity_push(a);
  int tn = text_draw_wrapped(ti, tx, ty, tw, 2, 24, 800, WHITE_A(lit ? 255 : 190), -0.3f, al, 29);
  ty += tn * 29 + 2; /* a long title: two lines, the words give one */
  {
    char m[64];
    snprintf(m, sizeof m, "2001 \xc2\xb7 %s", lit ? T("Animation") : "Animation");
    text_draw(m, tx, ty, 20, 600, WHITE_A(lit ? 170 : 120), 0, tw, al);
  }
  ty += text_line_height(20) + 8;
  text_draw_wrapped(ds, tx, ty, tw, tn > 1 ? 2 : 3, 19, 400, WHITE_A(lit ? 215 : 140), 0, al, 25);
  gfx_opacity_pop();
}
static void preview_keys(float x, float y, float w, float h) {
  float u0, v0, u1, v1, t = (float)app_now();
  int rtl = app_rtl(), al = rtl ? ALIGN_RIGHT : ALIGN_LEFT;
  {
    float asp = 0;
    GLuint bt = img_get(demo_art("demo3.bg.webp"), 1280, 720, &asp); /* the demo film's own still */
    if (bt && asp > 0) {
      img_cover_uv(asp, w / h, 0, &u0, &v0, &u1, &v1);
      gfx_image(bt, x, y, w, h, 18, WHITE_A(255), u0, v0, u1, v1);
    } else
      gfx_rrect(x, y, w, h, 18, RGB(0x1c, 0x1a, 0x24));
    gfx_rrect(x, y, w, h, 18, col_alpha(PAGE, 0.78f));
  }
  const char *EN_T = "Spirited Away",
             *EN_D = "A girl wanders into a world of spirits and must work in a bathhouse to save her parents.";
  int en = !strcmp(i18n_lang(), "en");
  const char *LT = en ? "Le Voyage de Chihiro" : T(EN_T),
             *LD = en ? "Une fillette s\xe2\x80\x99\xc3\xa9gare dans un monde d\xe2\x80\x99"
                        "esprits et doit travailler dans des bains pour sauver ses parents."
                      : T(EN_D);
  float cw = (w - 28 * 2 - 40) / 2, lx = rtl ? x + w - 28 - cw : x + 28, rx = rtl ? x + 28 : x + w - 28 - cw,
        ty = y + 22; /* two halves: TMDB, Trakt */
  for (int k = 0; k < 2; k++) {
    float cx = k ? rx : lx, tx = rtl ? cx + cw : cx;
    const char *nm = k ? "Trakt" : "TMDB";
    float nw = text_width(nm, 18, 700, 1.0f) + 20;
    gfx_rrect(rtl ? tx - nw : tx, ty, nw, 28, 14, k ? acc_a(0.3f) : RGBA(0x0d, 0x25, 0x3f, 220));
    text_draw(nm, rtl ? tx - nw / 2 : tx + nw / 2, ty + 14 - text_line_height(18) / 2.0f, 18, 700,
              k ? ACC3 : RGB(0x1e, 0xd5, 0xa3), 1.0f, 0, ALIGN_CENTER);
    text_draw(T(k ? "Ratings and comments" : "Titles in your language, reviews"), rtl ? tx - nw - 14 : tx + nw + 14,
              ty + 14 - text_line_height(20) / 2.0f, 20, 600, WHITE_A(200), 0, cw - nw - 14, al);
  }
  float by = ty + 28 + 14;
  /* TMDB: the card in English, then the language sweeping in (5 s loop); its review under it */
  float ph = fmodf(t, 5.0f) / 5.0f,
        k = ph < 0.18f   ? 0
            : ph < 0.42f ? ease_apply(EASE_IN_OUT, (ph - 0.18f) / 0.24f)
            : ph < 0.92f ? 1
                         : 1 - ease_apply(EASE_IN_OUT, (ph - 0.92f) / 0.08f),
        ch = 192;
  if (k < 1) {
    gfx_clip_push(rtl ? lx : lx + cw * k, by, cw * (1 - k), ch);
    tmdb_card(lx, by, cw, ch, T("Without a key"), EN_T, EN_D, 0, ph > 0.92f ? 1 - (ph - 0.92f) / 0.08f : 1);
    gfx_clip_pop();
  }
  if (k > 0) {
    gfx_clip_push(rtl ? lx + cw * (1 - k) : lx, by, cw * k, ch);
    tmdb_card(lx, by, cw, ch, T("With your key"), LT, LD, 1, 1);
    gfx_clip_pop();
  }
  if (k > 0.01f && k < 0.99f) {
    float sx = rtl ? lx + cw * (1 - k) : lx + cw * k;
    gfx_rrect(sx - 1.5f, by + 10, 3, ch - 20, 1.5f, ACC);
    gfx_glow_round(sx - 40, by, 80, ch, col_alpha(ACC, 0.5f), lx, by, cw, ch, 16);
  } /* the line running ahead */
  revpanel_draw_comment(lx, by + ch + 12, cw, revpanel_sample(1), 0, revpanel_comment_lines(revpanel_sample(1), cw, 2),
                        1);
  /* Trakt: the score with its spread, a comment; the bars grow in as the loop starts */
  float g = ease_apply(EASE_OUT, fmodf(t, 5.0f) / 0.9f);
  int d[10];
  const int *sd = revpanel_sample_dist();
  for (int i = 0; i < 10; i++)
    d[i] = (int)(sd[i] * (0.05f + 0.95f * g) + 0.5f);
  float sh = revpanel_draw_score(rx, by + 2, cw, 8.2f, "Trakt", 23140, d, 0);
  revpanel_draw_comment(rx, by + sh + 14, cw, revpanel_sample(0), 0, revpanel_comment_lines(revpanel_sample(0), cw, 2),
                        1);
  {
    const char *pv = T("Preview");
    float tw2 = text_width(pv, 16, 700, 1.2f) + 22, tx2 = rtl ? x + 12 : x + w - 12 - tw2;
    gfx_rrect(tx2, y + 8, tw2, 26, 13, BLACK_A(130));
    gfx_ring(tx2, y + 8, tw2, 26, 13, 1, WHITE_A(50));
    text_draw(pv, tx2 + tw2 / 2, y + 21 - text_line_height(16) / 2.0f, 16, 700, WHITE_A(220), 1.2f, 0, ALIGN_CENTER);
  }
  gfx_ring(x, y, w, h, 18, 1.5f, WHITE_A(40));
}
/* A still example of the title-page Play button and the player's progress bar. */
static void preview_look(float x, float y, float w, const char *mode) {
  int rtl = app_rtl(), artwork = !strcmp(mode, "adaptive");
  uint32_t logo = !strcmp(mode, "logo") ? RGB(0xf3, 0xb5, 0x5e) : WHITE_A(255), colors[2];
  uint32_t ink = accent_preview(mode, demo_art("demo1.poster.webp"), logo, colors);
  float half = w / 2, details = rtl ? x + half : x, playback = rtl ? x : x + half;
  prev_frame(x, y, w, LOOK_H, 0.74f);
  gfx_ring(x, y, w, LOOK_H, 18, 1.5f, WHITE_A(40));
  gfx_rect(x + half, y + 18, 1, LOOK_H - 36, WHITE_A(36));
  text_draw(T("Details"), details + half / 2, y + 14, 22, 600, WHITE_A(230), 0, half - 48, ALIGN_CENTER);
  text_draw(T("Playback"), playback + half / 2, y + 14, 22, 600, WHITE_A(230), 0, half - 48, ALIGN_CENTER);

  const char *play = T("Play");
  float pw = fminf(text_width(play, 23, 600, 0) + 66, half * 0.46f);
  float aw = artwork ? 60 : 136, ah = artwork ? 90 : aw * 0.4f, gap = 24;
  float left = details + (half - aw - gap - pw) / 2, cy = y + 93;
  float ax = rtl ? left + pw + gap : left, bx = rtl ? left : left + aw + gap;
  GLuint art = img_get(demo_art(artwork ? "demo1.poster.webp" : "demo1.logo.webp"), (int)aw, (int)ah, NULL);
  if (art)
    gfx_image(art, ax, cy - ah / 2, aw, ah, artwork ? 6 : 0, logo, 0, 0, 1, 1);
  else if (artwork)
    ph_box(ax, cy - ah / 2, aw, ah, 6);
  else
    text_draw("Northern Drift", ax + aw / 2, cy - text_line_height(20) / 2, 20, 700, logo, 0, aw, ALIGN_CENTER);
  gfx_rrect(bx, cy - 24, pw, 48, 24, colors[0]);
  icon_draw("play", rtl ? bx + pw - 40 : bx + 18, cy - 11, 22, ink);
  text_draw(play, rtl ? bx + pw - 49 : bx + 49, cy - text_line_height(23) / 2, 23, 600, ink, 0, pw - 62,
            rtl ? ALIGN_RIGHT : ALIGN_LEFT);

  float start = playback + 36, track = half - 72, progress = track * 0.36f;
  text_draw("12:48", start, y + 67, 19, 600, WHITE_A(255), 0, 0, ALIGN_LEFT);
  text_draw("-23:16", start + track, y + 67, 19, 600, WHITE_A(184), 0, 0, ALIGN_RIGHT);
  gfx_rrect(start, y + 103, track, 6, 3, WHITE_A(51));
  gfx_rrect_h(start, y + 103, progress, 6, 3, colors[0], colors[1]);
  gfx_circle(start + progress, y + 106, 7, WHITE_A(255));
}
/* About: the app's icon, name, version and update state, then what the new version brings */
#define AB_ICO 140.0f
static float about_hd(void) {
  float b = text_line_height(46) + 4 + text_line_height(28) + 14 + 16 + text_line_height(26);
  return b > AB_ICO ? b : AB_ICO;
} /* the head: icon and words, centred */
static float about_h(void) {
  static float h;
  static unsigned ser = ~0u;
  static const char *lang;
  if (ser == update_serial() && lang == i18n_lang())
    return h; /* measured once per change, not per frame */
  ser = update_serial();
  lang = i18n_lang();
  int n = update_note_count();
  h = 28 + about_hd() + 28;
  if (n) {
    h += 22 + 20 + text_line_height(26) + 12;
    for (int i = 0; i < n; i++)
      h += text_wrap_count(update_note(i), CLW - 60 - 24, 3, 26, 400, 0) * 34 + 8;
  }
  return h;
}
static void wn_focus(int a, int b) {
  (void)a;
  (void)b;
  S.zone = 1;
  wnBtn = 1;
}
static void wn_act(int a, int b) {
  (void)a;
  (void)b;
  welcome_show_whatsnew();
}
static void preview_about(float x, float y, float w) {
  int rtl = app_rtl(), al = rtl ? ALIGN_RIGHT : ALIGN_LEFT;
  float h = about_h();
  const char *av = update_avail();
  int st = update_state();
  gfx_rrect(x, y, w, h, 18, RGB(0x1c, 0x1a, 0x24));
  static char icon[1100];
  if (!icon[0])
    snprintf(icon, sizeof icon, "file://%s/icon.png", plat_asset_dir());
  float ix = rtl ? x + w - 30 - AB_ICO : x + 30, asp;
  GLuint t = img_get(icon, 256, 256, &asp);
  if (t)
    gfx_image(t, ix, y + 28 + (about_hd() - AB_ICO) / 2, AB_ICO, AB_ICO, 0, WHITE_A(255), 0, 0, 1, 1);
  const char *stt = av                   ? T1("Version {v} is available", "v", av)
                    : st == UPD_CHECKING ? T("Checking for updates…")
                    : st == UPD_ERROR    ? T("Could not check for updates")
                                         : T("Up to date");
  float sh = 16 + text_line_height(26), bh = text_line_height(46) + 4 + text_line_height(28) + 14 + sh, hd = about_hd(),
        ty = y + 28 + hd / 2 - bh / 2, tx = rtl ? ix - 30 : ix + AB_ICO + 30;
  text_draw(APP_NAME, tx, ty, 46, 800, WHITE_A(255), -0.8f, 0, al);
  ty += text_line_height(46) + 4;
  text_draw(T1("Version {v}", "v", update_current()[0] ? update_current() : "…"), tx, ty, 28, 500, WHITE_A(200), 0, 0,
            al);
  ty += text_line_height(28) + 14;
  float sw = 40 + text_width(stt, 26, 700, 0), sx = rtl ? tx - sw : tx;
  gfx_rrect(sx, ty, sw, sh, sh / 2, av ? ACC : WHITE_A(24));
  text_draw(stt, sx + 20, ty + sh / 2 - text_line_height(26) / 2.0f, 26, 700, av ? ACC_FG : WHITE_A(230), 0, 0,
            ALIGN_LEFT);
  {
    const char *wl = T("What\xe2\x80\x99s new");
    float ww = 40 + 26 + 10 + text_width(wl, 26, 700, 0), wx = rtl ? sx - 14 - ww : sx + sw + 14;
    int f = wnBtn; /* the version's page again */
    if (f) {
      gfx_rrect(wx, ty, ww, sh, sh / 2, ACC);
      gfx_ring_out(wx, ty, ww, sh, sh / 2, 3, acc_a(0.35f));
    } else {
      gfx_rrect(wx, ty, ww, sh, sh / 2, WHITE_A(14));
      gfx_ring(wx, ty, ww, sh, sh / 2, 1, WHITE_A(46));
    }
    icon_draw("g_spark", wx + 18, ty + sh / 2 - 13, 26, f ? ACC_FG : ACC2);
    text_draw(wl, wx + 18 + 26 + 10, ty + sh / 2 - text_line_height(26) / 2.0f, 26, 700, f ? ACC_FG : WHITE_A(240), 0,
              0, ALIGN_LEFT);
    hit_add(wx, ty, ww, sh, wn_focus, wn_act, 0, 0);
  }
  int n = update_note_count();
  if (!n)
    return;
  float ny = y + 28 + about_hd() + 22;
  gfx_rect(x + 30, ny, w - 60, 1, WHITE_A(20));
  ny += 20;
  text_draw(T1("What’s new in {v}", "v", av), rtl ? x + w - 30 : x + 30, ny, 26, 600, WHITE_A(230), 0, w - 60, al);
  ny += text_line_height(26) + 12;
  for (int i = 0; i < n; i++) {
    const char *nt = update_note(i);
    float lw = w - 60 - 24;
    int k = text_wrap_count(nt, lw, 3, 26, 400, 0);
    gfx_circle(rtl ? x + w - 30 - 6 : x + 30 + 6, ny + 17, 3.5f, WHITE_A(140));
    text_draw_wrapped(nt, rtl ? x + w - 30 - 24 : x + 30 + 24, ny + (34 - text_line_height(26)) / 2, lw, 3, 26, 400,
                      WHITE_A(204), 0, al, 34);
    ny += k * 34 + 8;
  }
}
/* a USB notice: Playback, on the USB drive's row (there it is switched on) */
void settings_open_usb(void) {
  for (int i = 0; i < ncat; i++)
    if (cats[i].opts == playS) {
      int c = S.cat;
      S.cat = i;
      S.zone = 1;
      S.idx = iUsb;
      if (S.idx >= cats[i].n)
        S.idx = cats[i].n - 1;
      show_cat(i, i >= c ? 1 : -1);
      return;
    }
}
void settings_open_keys(void) {
  for (int i = 0; i < ncat; i++)
    if (cats[i].opts == keyS) {
      int c = S.cat;
      S.cat = i;
      S.zone = 1;
      S.idx = 0;
      show_cat(i, i >= c ? 1 : -1);
      return;
    }
}
void settings_open_about(void) {
  for (int i = 0; i < ncat; i++)
    if (cats[i].opts == supS) {
      int c = S.cat;
      S.cat = i;
      S.zone = 1;
      S.idx = 0;
      show_cat(i, i >= c ? 1 : -1);
      return;
    }
}
static void cat_focus(int i, int b) {
  (void)b;
  if (app_scroll_hold()) {
    topnav_leave();
    return;
  } /* a desktop: pointing at a section only lights it (below); a click opens it */
  int w = topNav.active;
  topnav_leave();
  if (S.cat != i) {
    int c = S.cat;
    S.cat = i;
    S.idx = 0;
    if (!cats[i].out)
      show_cat(i, i > c ? 1 : -1);
    w = 1;
  }
  if (w || S.zone != 0)
    S.zone = 0;
}
static void opt_focus(int i, int b) {
  (void)b;
  int w = topNav.active;
  topnav_leave();
  if (S.cat != S.shown)
    return;
  if (w || S.zone != 1 || S.idx != i) {
    S.zone = 1;
    S.idx = i;
  }
}
static void pick_focus(int i, int b) {
  (void)b;
  if (S.pick != i)
    S.pick = i;
}
static void pick_outside(int a, int b) {
  (void)a;
  (void)b;
  close_pick();
}
/* text centred on a CSS line box of height L */
static void line(const char *s, float x, float y, float L, int px, int wt, uint32_t c, float tr, float maxW, int al) {
  text_draw(s, x, y + (L - text_line_height(px)) / 2, px, wt, c, tr, maxW, al);
}
/* the edges of a scrolled list fade where there is more to see: the panel's own colour laid over them */
static void edge_fades(float x, float y, float w, float h, int top, int bottom) {
  if (top)
    gfx_rrect_v(x, y, w, 40, 0, RGBA(21, 19, 28, 170), RGBA(21, 19, 28, 0));
  if (bottom)
    gfx_rrect_v(x, y + h - 72, w, 72, 0, RGBA(21, 19, 28, 0), RGBA(21, 19, 28, 170));
}
static void draw_row(const Setting *o, int i, float x, float y, float h, int f, float nx, float ny) {
  int rtl = app_rtl(), al = rtl ? ALIGN_RIGHT : ALIGN_LEFT, ar = rtl ? ALIGN_LEFT : ALIGN_RIGHT;
  RowA *r = &S.ra[i];
  float L = rtl ? x + CLW - 24 : x + 24, R = rtl ? x + 24 : x + CLW - 24;
  L += nx;
  R += nx;
  y += ny;
  const RowC *rc = i < MAXROWS ? row_c(o, i) : NULL;
  if (!rc)
    return;
  int busy = rc->busy, sw = is_switch(o) && !busy;
  float rw = rc->rw[f ? 1 : 0], tw = CLW - 48 - rw;
  int logout = !strcmp(o->k, "__logout");
  int light = f && !o->off;
  if (o->off)
    gfx_opacity_push(0.4f);
  uint32_t lc = logout ? (f ? SET_LOGOUT_FOCUS : SET_LOGOUT) : light ? SET_FOCUS_TEXT : SET_LABEL;
  uint32_t dc = light ? col_alpha(SET_FOCUS_TEXT, 0.7f) : SET_DESC;
  /* the words: changed ones fade in where they stand */
  float tk = since(r->txAt) < 0.3f ? ease_apply(EASE_SNAP, since(r->txAt) / 0.3f) : 1;
  if (tk < 1) {
    gfx_opacity_push(tk);
    gfx_offset_push(0, 5 * (1 - tk));
  }
  if (o->sub) { /* joined to the row above: a thin line down from it that turns in towards the words */
    float d = rtl ? -1 : 1, gx = L + d * 12, ey = y + 16 + 17, rr = 12, top = y - 2, ex = L + d * (SUBIN - 10);
    uint32_t jc = light ? col_alpha(SET_FOCUS_TEXT, 0.7f) : SET_DESC;
    gfx_rrect(gx - 1, top, 2, ey - rr - top, 1, jc);
    for (int k = 0; k <= 14; k++) {
      float t = k * 1.5708f / 14;
      gfx_circle(gx + d * (rr - rr * cosf(t)), ey - rr + rr * sinf(t), 1, jc);
    } /* the turn */
    gfx_rrect(rtl ? ex : gx + rr, ey - 1, fabsf(ex - (gx + d * rr)), 2, 1, jc);
    L += rtl ? -SUBIN : SUBIN;
    tw -= SUBIN;
  }
  line(o->raw ? o->lb : T(o->lb), L, y + 16, 34, o->sub ? 26 : 30, o->sub ? 500 : 500, lc, -0.2f, tw, al);
  if (o->ds[0] && keep_ds(o)) {
    text_draw_wrapped(o->raw ? o->ds : T(o->ds), L, y + 16 + 34 + 4 + (DS_LH - text_line_height(DS_PX)) / 2, tw, 3,
                      DS_PX, 400, dc, 0, al, DS_LH);
  }
  if (tk < 1) {
    gfx_offset_pop();
    gfx_opacity_pop();
  }
  if (busy) { /* testing: the speed so far, large, counting as it comes, and a ring filling over the ~7.6 s with a
                 bright head */
    static float shown;
    float live = (float)best_speed_live(), k = clampf((float)best_speed_since() / 7.6f, 0, 1);
    if (live <= 0)
      shown = 0;
    else
      shown += (live - shown) * fminf(1, app_dt() * 5);
    uint32_t ac = f ? ACC_FG : ACC3, dim = f ? col_alpha(ACC_FG, 0.25f) : WHITE_A(36);
    float r = 22, cx = rtl ? R + r : R - r, cy = y + h / 2;
    for (int d = 0; d < 48; d++) {
      float an = -1.5708f + d * 6.2832f / 48;
      gfx_circle(cx + cosf(an) * r, cy + sinf(an) * r, 2.2f, dim);
    } /* the track */
    float ke = ease_apply(EASE_IN_OUT, k);
    int nd = (int)(ke * 96);
    for (int d = 0; d <= nd; d++) {
      float an = -1.5708f + d * 6.2832f / 96;
      gfx_circle(cx + cosf(an) * r, cy + sinf(an) * r, 2.6f, ac);
    }
    {
      float an = -1.5708f + ke * 6.2832f, pu = 0.5f + 0.5f * sinf((float)app_now() * 7);
      gfx_circle(cx + cosf(an) * r, cy + sinf(an) * r, 4.5f + 1.5f * pu, ac);
    } /* its head, breathing */
    float ux = rtl ? cx + r + 18 : cx - r - 18;
    const char *un = T("Mbps");
    float uw = text_width(un, 22, 600, 0);
    text_draw(un, ux, cy + 4, 22, 600, f ? col_alpha(ACC_FG, 0.75f) : WHITE_A(160), 0, 0,
              rtl ? ALIGN_LEFT : ALIGN_RIGHT);
    char nb[16];
    if (shown > 0)
      snprintf(nb, sizeof nb, shown < 10 ? "%.1f" : "%.0f", shown);
    else
      snprintf(nb, sizeof nb, "%s",
               (int)(app_now() * 3) % 3 == 0   ? "\xc2\xb7"
               : (int)(app_now() * 3) % 3 == 1 ? "\xc2\xb7\xc2\xb7"
                                               : "\xc2\xb7\xc2\xb7\xc2\xb7");
    float nx2 = rtl ? ux + uw + 8 : ux - uw - 8;
    text_draw(nb, nx2, cy - text_line_height(44) / 2 - 2, 44, 800, f ? ACC_FG : WHITE_A(255), -0.5f, 0,
              rtl ? ALIGN_LEFT : ALIGN_RIGHT);
  } else if (sw) {
    float sx = rtl ? R : R - 64, sy = y + h / 2 - 18, kk = r->swK.v,
          kc = r->swC.v;
    uint32_t trackOff = light ? BLACK_A(46) : WHITE_A(46), trackOn = light ? SET_FOCUS_TEXT : SET_CURRENT;
    uint32_t knobOff = light ? SET_CURRENT : SET_ICON, knobOn = light ? SET_CURRENT : SET_FOCUS_TEXT;
    uint32_t track = col_mix(trackOff, trackOn, kc), knob = col_mix(knobOff, knobOn, kc);
    gfx_rrect(sx, sy, 64, 36, 18, track);
    gfx_circle(sx + 18 + 28 * kk, sy + 18, 14, knob);
  } else if (!o->action && !o->info) { /* the value; one changed with Left / Right slides in from that side */
    const char *vt = rc->vt;
    float vy = y + h / 2 - 17, ve = since(r->vAt);
    float aw = rc->aw, bw = f ? rc->bw : 0, vw = rc->vw;
    uint32_t vc = light ? col_alpha(SET_FOCUS_TEXT, 0.7f) : SET_VALUE, cc = light ? col_alpha(SET_FOCUS_TEXT, 0.7f) : SET_VALUE;
    if (!o->off)
      line(" \xe2\x80\xba", R, vy, 34, 26, 600, cc, 0, 0, ar);
    float vx = rtl ? R + aw : R - aw;
    float va = 1, vd = 0;
    if (r->vDir && ve < 0.18f) {
      float e = ease_apply(EASE_SNAP, ve / 0.18f);
      va = e;
      vd = 16 * r->vDir * (1 - e) * (rtl ? -1 : 1);
    } else if (!r->vDir && ve < 0.2f)
      va = ease_apply(EASE_CSS_EASE, ve / 0.2f);
    if (va < 1)
      gfx_opacity_push(va);
    line(vt, vx + vd, vy, 34, 26, 600, vc, 0, 0, ar);
    if (va < 1)
      gfx_opacity_pop();
    if (light)
      line("\xe2\x80\xb9 ", rtl ? vx + vw : vx - vw, vy, 34, 26, 600, cc, 0, 0, ar);
    (void)bw;
  }
  if (o->off)
    gfx_opacity_pop();
}

/* ---- a phone (core/form.h): the categories as a list, a tap opens one, its settings as rows (a switch flips where it
   is, a choice opens its list, an action runs), Back steps out. The rows are the TV's own (build(), set_val(), and
   key() applies them: a tap points the TV's selection at the row and presses OK) ---- */
static Scroller phS[3];
static int phLevel = -1;
static void ph_cat(int i, int b) {
  (void)b;
  if (i < 0 || i >= ncat)
    return;
  if (cats[i].out) {
    logout();
    return;
  }
  S.cat = i;
  S.zone = 1;
  S.idx = 0;
  show_cat(i, 1);
  scroller_set(&phS[1], 0);
}
static void ph_row(int j, int b) {
  (void)b;
  Cat *c = &cats[S.cat];
  if (j < 0 || j >= c->n)
    return;
  Setting *o = &c->opts[j];
  if (o->off || o->info)
    return;
  S.zone = 1;
  S.idx = j;
  key(K_OK);
  if (S.zone == 2)
    scroller_set(&phS[2], 0);
}
static void ph_pick(int j, int b) {
  (void)b;
  if (S.zone != 2)
    return;
  S.pick = j;
  key(K_OK);
}
static void ph_back(int a, int b) {
  (void)a;
  (void)b;
  app_back();
}
static void ph_head(const char *t, int back) {
  float top = phone_content_top();
  gfx_rect(0, 0, SB_W, top + PH_TOPBAR, PAGE);
  gfx_rect(0, top + PH_TOPBAR - 1, SB_W, 1, WHITE_A(14));
  hit_shield(0, top, SB_W, PH_TOPBAR);
  float x = PH_M;
  if (back) {
    int pr = touch_pressed(NULL, ph_back, 0, 0);
    gfx_circle(PH_M + 18, top + PH_TOPBAR / 2, 18, pr ? WHITE_A(60) : WHITE_A(0));
    icon_draw("ph_back", PH_M + 6, top + PH_TOPBAR / 2 - 12, 24, PH_TXT);
    hit_act(0, top, 64, PH_TOPBAR, ph_back, 0, 0);
    x = 60;
  }
  text_draw(t, x, top + PH_TOPBAR / 2 - text_line_height(back ? 19 : 22) / 2.0f, back ? 19 : 22, 800, PH_TXT, -0.3f,
            SB_W - x - PH_M, ALIGN_LEFT);
}
static void ph_switch(float x, float cy, int on) {
  gfx_rrect(x, cy - 14, 48, 28, 14, on ? SET_CURRENT : WHITE_A(46));
  gfx_circle(on ? x + 34 : x + 14, cy, 11, on ? SET_FOCUS_TEXT : SET_ICON);
}
static void draw_phone(void) {
  app_bg_gradient(1);
  int lv = S.zone == 2 ? 2 : S.zone == 1 ? 1 : 0;
  if (lv != phLevel) {
    phLevel = lv;
  }
  float top = phone_content_top() + PH_TOPBAR, bottom = phone_bottom(), W = SB_W - 2 * PH_M;
  Scroller *sc = &phS[lv];
  touch_region(0, top, SB_W, bottom - top, NULL, sc);
  gfx_clip_push(0, top, SB_W, bottom - top);
  float y = top + 8 - sc->off;
  if (lv == 0) {
    if (S.acct[0]) {
      text_draw(S.acct, PH_M, y + 4, PH_TX_SMALL + 1, 600, PH_TXT2, 0, W, ALIGN_LEFT);
      y += 32;
    }
    for (int i = 0; i < ncat; i++) {
      const Cat *c = &cats[i];
      float h = c->ds && *c->ds ? 64 : 52;
      int pr = touch_pressed(NULL, ph_cat, i, 0);
      if (pr)
        gfx_rrect(PH_M - 8, y, W + 16, h, 10, WHITE_A(18));
      if (c->ic)
        icon_draw(c->ic, PH_M, y + h / 2 - 12, 24, c->out ? RGB(0xff, 0x8a, 0x8a) : PH_TXT2);
      float tx = PH_M + 40;
      text_draw(T(c->lb), tx, y + (h > 52 ? 11 : h / 2 - text_line_height(PH_TX_BODY + 2) / 2.0f), PH_TX_BODY + 2, 600,
                c->out ? RGB(0xff, 0x8a, 0x8a) : PH_TXT, 0, W - 60, ALIGN_LEFT);
      if (h > 52)
        text_draw(T(c->ds), tx, y + 35, PH_TX_SMALL, 500, PH_TXT2, 0, W - 60, ALIGN_LEFT);
      if (!c->out)
        icon_draw_rot("ph_back", PH_M + W - 14, y + h / 2 - 9, 18, WHITE_A(70), 180); /* (turned: pointing on) */
      hit_act(PH_M - 8, y, W + 16, h, ph_cat, i, 0);
      y += h;
    }
  } else if (lv == 1) {
    Cat *c = &cats[S.cat];
    for (int j = 0; j < c->n; j++) {
      Setting *o = &c->opts[j];
      const char *lb = o->raw ? o->lb : T(o->lb), *ds = o->ds[0] ? (o->raw ? o->ds : T(o->ds)) : NULL;
      int sw = is_switch(o);
      char vb[160];
      const char *v = !sw && !o->action && (o->nopts || o->info) ? val_text(o, vb, sizeof vb) : NULL;
      float rw = sw  ? 60
                 : v ? (text_width(v, PH_TX_SMALL + 1, 600, 0) > W * 0.4f ? W * 0.4f
                                                                          : text_width(v, PH_TX_SMALL + 1, 600, 0)) +
                           12
                     : 0;
      int dl = ds ? text_wrap_count(ds, W - rw - 8, 3, PH_TX_SMALL, 400, 0) : 0;
      float h = 22 + 20 + (dl ? 4 + dl * 17 : 0);
      if (h < 56)
        h = 56;
      if (y + h > top && y < bottom) {
        int pr = touch_pressed(NULL, ph_row, j, 0);
        if (pr)
          gfx_rrect(PH_M - 8, y, W + 16, h, 10, WHITE_A(18));
        if (o->off)
          gfx_opacity_push(0.4f);
        text_draw(lb, PH_M, y + 11, PH_TX_BODY + 1, 600, PH_TXT, 0, W - rw - 8, ALIGN_LEFT);
        if (dl)
          text_draw_wrapped(ds, PH_M, y + 34, W - rw - 8, 3, PH_TX_SMALL, 400, PH_TXT2, 0, ALIGN_LEFT, 17);
        if (sw)
          ph_switch(PH_M + W - 48, y + h / 2, !strcmp(cur_val(o), "true"));
        else if (v)
          text_draw(v, PH_M + W, y + h / 2 - text_line_height(PH_TX_SMALL + 1) / 2.0f, PH_TX_SMALL + 1, 600,
                    SET_VALUE, 0, W * 0.4f, ALIGN_RIGHT);
        if (o->off)
          gfx_opacity_pop();
        gfx_rect(PH_M, y + h - 1, W, 1, WHITE_A(10));
        hit_act(PH_M - 8, y, W + 16, h, ph_row, j, 0);
      }
      y += h;
    }
  } else {
    Setting *o = &cats[S.cat].opts[S.idx];
    const char *cur = cur_val(o);
    for (int j = 0; j < o->nopts; j++) {
      int on = !strcmp(o->opts[j].v, cur), pr = touch_pressed(NULL, ph_pick, j, 0);
      float h = 52;
      if (pr)
        gfx_rrect(PH_M - 8, y, W + 16, h, 10, WHITE_A(18));
      const char *lb = !strcmp(o->k, "uiLang") ? i18n_lang_name(o->opts[j].v) : T(o->opts[j].lb);
      text_draw(lb, PH_M, y + h / 2 - text_line_height(PH_TX_BODY + 1) / 2.0f, PH_TX_BODY + 1, on ? 700 : 500,
                on ? PH_TXT : PH_TXT2, 0, W - 40, ALIGN_LEFT);
      if (on)
        icon_draw("check", PH_M + W - 22, y + h / 2 - 11, 22, SET_CURRENT);
      hit_act(PH_M - 8, y, W + 16, h, ph_pick, j, 0);
      y += h;
    }
  }
  gfx_clip_pop();
  scroller_limits(sc, 0, y + sc->off - top + 24 - (bottom - top));
  ph_head(lv == 0   ? T("Settings")
          : lv == 1 ? T(cats[S.cat].lb)
                    : (cats[S.cat].opts[S.idx].raw ? cats[S.cat].opts[S.idx].lb : T(cats[S.cat].opts[S.idx].lb)),
          lv > 0 || SCR == SCR_SET);
}
static void tick_phone(float dt) {
  for (int i = 0; i < 3; i++)
    scroller_tick(&phS[i], dt);
}
static void draw(void) {
  if (form_touch()) {
    draw_phone();
    return;
  }
  int rtl = app_rtl(), al = rtl ? ALIGN_RIGHT : ALIGN_LEFT;
  double now = app_now();
  /* the entrance: the pieces rise in once the screen is up (the panel itself stays) */
  float et = (float)(now - S.enterAt), fa = et < 0.42f ? ease_apply(EASE_CSS_EASE, et / 0.42f) : 1, fy = 22 * (1 - fa);
  /* ---- the categories ---- */
  float cx = MX(WX, CATW);
  gfx_offset_push(0, fy);
  gfx_clip_push(cx, WY, CATW, COLH);
  gfx_opacity_push(fa);
  gfx_offset_push(0, WY + S.catsY.v);
  hl_draw(&S.hc, cx, CATW, 0);
  for (int i = 0; i < ncat; i++) {
    const Cat *c = &cats[i];
    if (S.grpY[i] >= 0) {
      float d = et - stag(S.grpK[i]), e = d < 0.3f ? ease_apply(EASE_SNAP, d / 0.3f) : 1;
      if (e > 0.001f) {
        gfx_opacity_push(e);
        if (S.gap[i])
          gfx_rect(cx + 20, S.grpY[i] + 10 * (1 - e), CATW - 40, 1, WHITE_A(26));
        else
          line(T(c->g), rtl ? cx + CATW - 20 : cx + 20, S.grpY[i] + 10 * (1 - e), 28, 22, 600, SET_GROUP, 0,
               CATW - 40, al);
        gfx_opacity_pop();
      }
    }
    float d = et - stag(S.catK[i]), e = d < 0.3f ? ease_apply(EASE_SNAP, d / 0.3f) : 1;
    if (e <= 0.001f)
      continue;
    int f = S.zone == 0 && i == S.cat, cur = i == S.cat && !f;
    float y = S.catY[i] + 10 * (1 - e), nx = f ? nudge_x(&S.nudge) : 0, ny = f ? nudge_y(&S.nudge) : 0;
    if (S.zone != 2)
      hit_add(cx, S.catY[i], CATW, 64, cat_focus, NULL, i, 0);
#if SB_WINDOWED
    if (S.zone != 2 && i != S.cat && app_ptr_hovers(cat_focus, i))
      gfx_rrect(cx, S.catY[i], CATW, 64, 18, WHITE_A(16)); /* under the pointer: a faint glass, the click opens it */
#endif
    uint32_t tc = c->out ? (f ? SET_LOGOUT_FOCUS : SET_LOGOUT) : f ? SET_FOCUS_TEXT : cur ? SET_CURRENT : SET_CATEGORY;
    uint32_t ic = c->out ? tc : f ? SET_FOCUS_TEXT : cur ? SET_CURRENT : SET_ICON;
    gfx_opacity_push(e);
    icon_draw(c->ic, (rtl ? cx + CATW - 20 - 30 : cx + 20) + nx, y + 17 + ny, 30, ic);
    line(T(c->lb), (rtl ? cx + CATW - 70 : cx + 70) + nx, y + ny, 64, 30, 500, tc, -0.2f,
         CATW - 90 - (c->opts == supS && update_avail() ? 30 : 0), al);
    if (c->opts == supS && update_avail())
      gfx_circle((rtl ? cx + 22 + 5 : cx + CATW - 22 - 5) + nx, y + 32 + ny, 5, SET_CURRENT); /* an update is waiting */
    gfx_opacity_pop();
  }
  gfx_offset_pop();
  gfx_opacity_pop();
  gfx_clip_pop();
  gfx_offset_pop();
  /* ---- the panel: the rows sit directly on the page ---- */
  float px = MX(PNX, PNW), clx = MX(CLX, CLW);
  float oa = fa * S.loA.v * (1 - S.pkA.v), ox = -56 * S.pkX.v * (rtl ? -1 : 1);
  if (oa > 0.001f) {
    const Cat *c = &cats[S.shown];
    int inZ = S.zone != 0 && S.cat == S.shown;
    gfx_offset_push(ox, fy);
    gfx_clip_push(clx, CLY, CLW, CLH);
    gfx_opacity_push(oa);
    gfx_offset_push(0, CLY + S.optsY.v);
    {
      float in = S.ho.in.v;
      hl_draw(&S.ho, app_rtl() ? clx : clx + in, CLW - in, 0);
    }
    float ot = since(S.optsAt), oe = ot < 0.24f ? ease_apply(EASE_SNAP, ot / 0.24f)
                                                : 1; /* the settings come in from the side the focus moved to */
    if (oe < 1) {
      gfx_opacity_push(oe);
      gfx_offset_push(0, 14 * S.optsDir * (1 - oe));
    }
    line(T(c->lb), rtl ? clx + CLW - 24 : clx + 24, 0, HEADH, 40, 700, SET_CURRENT, -0.5f, CLW - 48, al);
    float y = HEADH + 18;
    if (c->prev) {
      if (!strcmp(c->prev, "about"))
        preview_about(clx, y, CLW);
      else if (!strcmp(c->prev, "subs"))
        preview_subs(clx, y, CLW, 210);
      else if (!strcmp(c->prev, "keys"))
        preview_keys(clx, y, CLW, KEYS_H);
      else
        preview_look(clx, y, CLW, cur_val(&lookS[0]));
    }
    float vis0 = -S.optsY.v - 120, vis1 = -S.optsY.v + CLH + 20;
    for (int i = 0; i < S.optN; i++) {
      if (S.optY[i] + S.optH[i] < vis0 || S.optY[i] > vis1)
        continue; /* only what can be seen */
      float ry = S.optY[i] + S.ra[i].dy.v;
      int f = inZ && i == S.idx;
      if (S.zone != 2 && S.cat == S.shown)
        hit_add(clx, ry, CLW, S.optH[i], opt_focus, NULL, i, 0);
      float nx = f && S.zone == 1 ? nudge_x(&S.nudge) : 0, ny = f && S.zone == 1 ? nudge_y(&S.nudge) : 0;
      draw_row(&c->opts[i], i, clx, ry, S.optH[i], f, nx, ny);
    }
    if (oe < 1) {
      gfx_offset_pop();
      gfx_opacity_pop();
    }
    gfx_offset_pop();
    edge_fades(clx, CLY, CLW, CLH, S.optsY.v<-0.5f, S.optTot + S.optsY.v> CLH + 2);
    gfx_opacity_pop();
    gfx_clip_pop();
    gfx_offset_pop();
  }
  /* ---- the choices of one setting: drilled into, in the panel's place ---- */
  if (S.pkA.v > 0.001f && S.idx < cats[S.cat].n) {
    const Setting *o = &cats[S.cat].opts[S.idx];
    float previewH = o == &lookS[0] ? LOOK_PICK_H : 0, listY = PKY + previewH, listH = PKH - previewH;
    float a = S.pkA.v, dx = 56 * (1 - S.pkX.v) * (rtl ? -1 : 1);
    if (S.zone == 2) {
      hit_act(0, 0, SB_W, SB_H, pick_outside, 0, 0);
      hit_shield(px, WY, PNW, COLH);
    }
    gfx_opacity_push(a * fa);
    gfx_offset_push(dx, 0);
    line(o->raw ? o->lb : T(o->lb), rtl ? clx + CLW - 24 : clx + 24, CLY, HEADH, 40, 700, SET_CURRENT, -0.5f, CLW - 48,
         al);
    const char *cur = cur_val(o);
    if (previewH)
      preview_look(clx, PKY, CLW, S.pick >= 0 ? o->opts[S.pick].v : cur);
    gfx_clip_push(clx, listY, CLW, listH);
    gfx_offset_push(0, listY + S.pickY.v);
    hl_draw(&S.hp, clx, CLW, 0);
    float pt = since(S.pickAt);
    for (int j = 0; j < o->nopts; j++) {
      float y = j * 72.0f;
      if (y + 68 < -S.pickY.v - 10 || y > -S.pickY.v + listH + 10)
        continue;
      float d = pt - stag(j + 2), e = d < 0.26f ? ease_apply(EASE_SNAP, d / 0.26f) : 1;
      if (e <= 0.001f)
        continue; /* each opening: they come in from the right, one after another */
      int f = j == S.pick, on = !strcmp(o->opts[j].v, cur);
      float nx = f ? nudge_x(&S.nudge) : 0, ny = f ? nudge_y(&S.nudge) : 0, ex = 18 * (1 - e) * (rtl ? -1 : 1);
      if (S.zone == 2)
        hit_add(clx, y, CLW, 68, pick_focus, NULL, j, 0);
      gfx_opacity_push(e);
      const char *lb = !strcmp(o->k, "uiLang") ? o->opts[j].lb : T(o->opts[j].lb);
      line(lb, (rtl ? clx + CLW - 24 : clx + 24) + nx + ex, y + ny, 68, 30, on ? 600 : 500,
           f    ? col_alpha(SET_FOCUS_TEXT, 0.7f)
           : on ? SET_CURRENT
                : SET_VALUE,
           0, CLW - 48 - 40, al);
      if (on)
        icon_draw("check", (rtl ? clx + 24 + 2 : clx + CLW - 24 - 2 - 28) + nx + ex, y + 20 + ny, 28,
                  SET_CURRENT);
      gfx_opacity_pop();
    }
    gfx_offset_pop();
    edge_fades(clx, listY, CLW, listH, S.pickY.v<-0.5f, o->nopts * 72.0f - ROWGAP + 28 + S.pickY.v> listH + 2);
    gfx_clip_pop();
    gfx_offset_pop();
    gfx_opacity_pop();
  }
  /* ---- the key hints: each new set fades in ---- */
  {
    struct {
      int k, k2;
      const char *l;
    } ks[3];
    int n = 0; /* the remote's keys, as everywhere */
    if (S.zone == 0) {
      ks[n].k = K_OK;
      ks[n].k2 = 0;
      ks[n++].l = T("Open");
      ks[n].k = K_BACK;
      ks[n].k2 = 0;
      ks[n++].l = T("Leave settings");
    } else if (S.zone == 1 && best_speed_busy()) {
      ks[n].k = K_BACK;
      ks[n].k2 = 0;
      ks[n++].l = T("Stop the test");
    } else if (S.zone == 1) {
      ks[n].k = K_LEFT;
      ks[n].k2 = K_RIGHT;
      ks[n++].l = T("Change");
      ks[n].k = K_OK;
      ks[n].k2 = 0;
      ks[n++].l = T("All choices");
      ks[n].k = K_BACK;
      ks[n].k2 = 0;
      ks[n++].l = T("Go to the categories");
    } else {
      ks[n].k = K_OK;
      ks[n].k2 = 0;
      ks[n++].l = T("Confirm");
      ks[n].k = K_BACK;
      ks[n].k2 = 0;
      ks[n++].l = T("Cancel");
    }
    float kt = since(S.keysAt), ka = kt < 0.2f ? ease_apply(EASE_CSS_EASE, kt / 0.2f) : 1;
    gfx_opacity_push(fa * ka);
    gfx_offset_push(0, fy);
    float x = rtl ? SB_W - WX - 20 : WX + 20, cy = (form_touch() ? phone_bottom() : SB_H) - 44 - 20;
    for (int i = 0; i < n; i++) {
      if (ks[i].k2)
        x += (rtl ? -1 : 1) * (key_hint(x, cy, ks[i].k, NULL, WHITE_A(220), rtl) + 8);
      x += (rtl ? -1 : 1) * (key_hint(x, cy, ks[i].k2 ? ks[i].k2 : ks[i].k, ks[i].l, WHITE_A(220), rtl) + 40);
    }
    gfx_offset_pop();
    gfx_opacity_pop();
  }
}
Screen setScreen = { enter, NULL, key, tick, draw, NULL, NULL, NULL };
