#include <ctype.h>
#include "core/anime_map.h"
#include "core/stremio.h"
#include "core/bgtrailer.h"
#include "core/app.h"
#include <strings.h>
#include "core/net.h"
#include "core/store.h"
#include "core/json.h"
#include "core/i18n.h"
#include "core/addons.h"
#include "core/anime_addon.h"
#include "core/nuvio.h"
#include "core/best.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <zlib.h>
#include <SDL2/SDL.h>

static unsigned libVer = 1;
static Uint32 libSyncT;
static int libSyncing;

/* ---- small helpers ------------------------------------------------------------------------ */
static void urlenc(const char *s, char *out, size_t cap) {
  size_t o = 0;
  static const char *hex = "0123456789ABCDEF";
  for (; *s && o + 4 < cap; s++) {
    unsigned char c = (unsigned char)*s;
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
        c == '.' || c == '~')
      out[o++] = (char)c;
    else {
      out[o++] = '%';
      out[o++] = hex[c >> 4];
      out[o++] = hex[c & 15];
    }
  }
  out[o] = 0;
}
static void now_iso(char *out, size_t cap) {
  time_t t = time(NULL);
  struct tm tm;
  gmtime_r(&t, &tm);
  strftime(out, cap, "%Y-%m-%dT%H:%M:%S.000Z", &tm);
}
double tms(const cJSON *v) { /* _mtime as epoch ms or ISO text */
  if (cJSON_IsNumber(v))
    return v->valuedouble;
  if (cJSON_IsString(v) && v->valuestring) {
    struct tm tm;
    memset(&tm, 0, sizeof tm);
    int ms = 0;
    if (sscanf(v->valuestring, "%d-%d-%dT%d:%d:%d.%d", &tm.tm_year, &tm.tm_mon, &tm.tm_mday, &tm.tm_hour, &tm.tm_min,
               &tm.tm_sec, &ms) >= 6) {
      while (ms >= 1000) /* the fraction counts for milliseconds only: keep its first 3 digits */
        ms /= 10;
      tm.tm_year -= 1900;
      tm.tm_mon -= 1;
      return (double)timegm(&tm) * 1000 + ms;
    }
  }
  return 0;
}
int sb_is_imdb(const char *id) {
  return id && id[0] == 't' && id[1] == 't';
}
static void copy_str(char *dst, size_t cap, const char *s) {
  if (!cap)
    return;
  if (!s) {
    dst[0] = 0;
    return;
  }
  size_t n = strlen(s);
  if (n >= cap)
    n = cap - 1;
  memmove(dst, s, n);
  dst[n] = 0;
}
/* picture addresses are rewritten for every card in every frame: a plain search (the library's strstr prepares each
   needle first, and printf copies), both measured on the TV's drawing thread */
static char *find_in(const char *h, const char *n) {
  size_t k = strlen(n);
  for (const char *p = strchr(h, n[0]); p; p = strchr(p + 1, n[0]))
    if (!strncmp(p, n, k))
      return (char *)p;
  return NULL;
}
static void replace_in(char *s, size_t cap, const char *from, const char *to) {
  char *p = find_in(s, from);
  if (!p)
    return;
  size_t fl = strlen(from), tl = strlen(to), rest = strlen(p + fl);
  if ((size_t)(p - s) + tl + rest + 1 > cap)
    return;
  memmove(p + tl, p + fl, rest + 1);
  memcpy(p, to, tl);
}

/* ---- account ------------------------------------------------------------------------------ */
int sb_init(void) {
  return 1;
}
const char *sb_auth_key(void) {
  return store_get("authKey", NULL);
}
static int acctGen;
int acct_is_nuvio(void) {
  return !strcmp(store_get("acctKind", ""), "nuvio");
}
int sb_signed_in(void) {
  if (acct_is_nuvio())
    return nv_signed_in() && nv_profile_current() > 0;
  return sb_auth_key() != NULL;
}
const char *sb_user_email(void) {
  if (acct_is_nuvio())
    return nv_email();
  return js_str(store_node("user"), "email", "");
}
const char *sb_user_id(void) {
  if (acct_is_nuvio())
    return nv_user_key();
  return js_str(store_node("user"), "_id", "");
}
typedef struct {
  SbCb cb;
  void *ud;
} CbBox;
static void on_login(int st, const unsigned char *b, size_t n, void *ud) {
  CbBox *x = ud;
  cJSON *j = st == 200 ? net_json(b) : NULL;
  const cJSON *r = js_obj(j, "result");
  const char *ak = js_str(r, "authKey", NULL);
  if (ak) {
    store_set("authKey", ak);
    const cJSON *u = js_obj(r, "user");
    if (u)
      store_set_node("user", cJSON_Duplicate(u, 1));
    store_flush();
    x->cb(1, NULL, x->ud);
  } else {
    const cJSON *e = js_obj(j, "error");
    x->cb(0, js_str(e, "message", st ? "Sign-in failed" : "No connection"), x->ud);
  }
  net_json_free(j);
  free(x);
}
void sb_login(const char *email, const char *password, SbCb cb, void *ud) {
  cJSON *o = cJSON_CreateObject();
  cJSON_AddStringToObject(o, "email", email);
  cJSON_AddStringToObject(o, "password", password);
  char *body = cJSON_PrintUnformatted(o);
  cJSON_Delete(o);
  CbBox *x = malloc(sizeof *x);
  x->cb = cb;
  x->ud = ud;
  net_post_json(STREMIO_API "/api/login", body, on_login, x);
  free(body);
}
static void on_user(int st, const unsigned char *b, size_t n, void *ud) {
  CbBox *x = ud;
  cJSON *j = st == 200 ? net_json(b) : NULL;
  const cJSON *r = js_obj(j, "result");
  if (r)
    store_set_node("user", cJSON_Duplicate(r, 1));
  store_flush();
  net_json_free(j);
  x->cb(1, NULL, x->ud);
  free(x);
}
void sb_finish_login(const char *ak, SbCb cb, void *ud) {
  store_set("authKey", ak);
  cJSON *o = cJSON_CreateObject();
  cJSON_AddStringToObject(o, "authKey", ak);
  char *body = cJSON_PrintUnformatted(o);
  cJSON_Delete(o);
  CbBox *x = malloc(sizeof *x);
  x->cb = cb;
  x->ud = ud;
  net_post_json(STREMIO_API "/api/getUser", body, on_user, x);
  free(body);
}
void sb_logout(void) {
  if (acct_is_nuvio()) {
    nv_logout();
    return;
  }
  const char *ak = sb_auth_key();
  if (ak) {
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "authKey", ak);
    char *body = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    net_post_json(STREMIO_API "/api/logout", body, NULL, NULL);
    free(body);
  }
  sb_forget_local();
}
void sb_forget_local(void) {
  store_scope_forget("stremio.");
  store_remove("authKey");
  store_remove("user");
  store_remove("addons");
  store_remove("lib");
  store_remove("cwDismissed");
  store_remove("streams");
  store_flush();
  lib_invalidate();
}
/* addons */
cJSON *sb_addons_account(void) {
  cJSON *a = store_node("addons");
  return cJSON_IsArray(a) ? a : NULL;
}
/* the account's addons, and (Anime tab on) the Anime Kitsu addon after them: kept on this device only */
cJSON *sb_addons(void) {
  return anime_addons_merge(sb_addons_account());
}
/* an addon can be switched off on this TV only (Settings > Addons): a local choice, never synced back to the
   account. Off, it gives no rows, metadata or streams here */
void sb_addon_key(const cJSON *a, char *out, size_t cap) {
  const char *id = js_str(js_obj(a, "manifest"), "id", NULL);
  copy_str(out, cap, id && *id ? id : js_str(a, "transportUrl", ""));
}
int sb_addon_on(const cJSON *a) {
  if (anime_addon_is_local(a))
    return 1;
  char k[300], sk[320];
  sb_addon_key(a, k, sizeof k);
  snprintf(sk, sizeof sk, "adOn_%s", k);
  return strcmp(store_get(sk, "true"), "false") != 0;
}
typedef struct {
  void (*cb)(int, void *);
  void *ud;
  int gen;
} ChBox;
static void on_addons(int st, const unsigned char *b, size_t n, void *ud) {
  ChBox *x = ud;
  if (x->gen != acctGen) {
    if (x->cb)
      x->cb(0, x->ud);
    free(x);
    return;
  }
  cJSON *j = st == 200 ? net_json(b) : NULL;
  const cJSON *got = js_arr(js_obj(j, "result"), "addons");
  int changed = 0;
  if (got && cJSON_GetArraySize(got)) {
    char *next = cJSON_PrintUnformatted(got);
    cJSON *cur = sb_addons_account();
    char *curs = cur ? cJSON_PrintUnformatted(cur) : NULL;
    if (!curs || strcmp(curs, next)) {
      store_set_node("addons", cJSON_Duplicate(got, 1));
      store_flush();
      changed = 1;
    }
    free(next);
    free(curs);
  }
  net_json_free(j);
  if (x->cb)
    x->cb(changed, x->ud);
  free(x);
}
void sb_sync_addons(void (*cb)(int, void *), void *ud) {
  if (acct_is_nuvio()) {
    nv_sync_addons(cb, ud);
    return;
  }
  const char *ak = sb_auth_key();
  if (!ak) {
    if (cb)
      cb(0, ud);
    return;
  }
  cJSON *o = cJSON_CreateObject();
  cJSON_AddStringToObject(o, "authKey", ak);
  cJSON_AddBoolToObject(o, "update", 1);
  char *body = cJSON_PrintUnformatted(o);
  cJSON_Delete(o);
  ChBox *x = malloc(sizeof *x);
  x->cb = cb;
  x->ud = ud;
  x->gen = acctGen;
  net_post_json(STREMIO_API "/api/addonCollectionGet", body, on_addons, x);
  free(body);
}
/* ---- catalogs ------------------------------------------------------------------------------ */
static const char *type_label(const char *t) {
  return !strcmp(t, "movie") ? T("Movies") : !strcmp(t, "series") ? T("Series") : t;
}
static void def_url(CatalogDef *d) {
  char t[220];
  snprintf(t, sizeof t, "%s%s.json", d->extra[0] ? "/" : "", d->extra);
  addon_join(d->url, sizeof d->url, d->path, t);
}
static void def_set(CatalogDef *d, const char *title, const char *type, const char *path, const char *extra, int skip,
                    const char *key) {
  memset(d, 0, sizeof *d);
  copy_str(d->title, sizeof d->title, title);
  copy_str(d->type, sizeof d->type, type);
  copy_str(d->path, sizeof d->path, path);
  copy_str(d->extra, sizeof d->extra, extra ? extra : "");
  d->skip = skip;
  copy_str(d->key, sizeof d->key, key);
  def_url(d);
}
/* What to watch next: its rows head Home wherever the addon sits in the account (Home has room for only the first few)
 */
#define PINNED_ADDON "io.github.better-stremio.whattowatchnext"
static int addon_pinned(const cJSON *ad) {
  char k[300];
  sb_addon_key(ad, k, sizeof k);
  return !strcmp(k, PINNED_ADDON);
}
/* every installed catalog a board can show, in addon order (as the official board): one asked with nothing chosen,
   or with the first option of each required property (Cinemeta's "year" with this year); never one that needs a
   search or a list of ids. from: how many to pass over first */
static int board_defs(CatalogDef *out, int max, int from) {
  int n = 0, seen = 0;
  cJSON *a = sb_addons();
  const cJSON *ad;
  if (!a)
    return 0;
  int ai = 0;
  cJSON_ArrayForEach(ad, a) {
    if (!sb_addon_on(ad) || addon_pinned(ad)) {
      ai++;
      continue;
    }
    const cJSON *cats = js_arr(js_obj(ad, "manifest"), "catalogs"), *cat;
    char base[ADDON_URL_MAX];
    addon_base(ad, base, sizeof base);
    int ci = 0;
    if (cats)
      cJSON_ArrayForEach(cat, cats) {
        const char *ctype = js_str(cat, "type", NULL), *cid = js_str(cat, "id", NULL);
        char ex[200];
        if (ctype && !strcmp(ctype, "library")) {
          ci++;
          continue;
        } /* a debrid service's own file list (AIOStreams' "TorBox" library): no artwork, no row */
        if (ctype && cid && *ctype && *cid && addon_cat_default_extra(cat, ex, sizeof ex) == 0 && seen++ >= from &&
            n < max) {
          CatalogDef *d = &out[n++];
          const char *nm = js_str(cat, "name", "");
          char title[96], key[48], path[ADDON_URL_MAX], te[96], ie[300], t[420];
          const char *tl = type_label(ctype); /* (left out where the name ends with it: "Crave Latest Movies") */
          size_t nl = strlen(nm), ll = strlen(tl);
          int said = nl > ll && !strcasecmp(nm + nl - ll, tl);
          snprintf(title, sizeof title, "%s%s%s", nm, *nm && !said ? " · " : "", said ? "" : tl);
          snprintf(key, sizeof key, "a%d_%d", ai, ci);
          addon_urlenc(ctype, te, sizeof te);
          addon_urlenc(cid, ie, sizeof ie);
          snprintf(t, sizeof t, "/catalog/%s/%s", te, ie);
          addon_join(path, sizeof path, base, t);
          def_set(d, title, ctype, path, ex, addon_cat_extra(cat, "skip", NULL, NULL, NULL), key);
        }
        ci++;
      }
    ai++;
  }
  return n;
}
int sb_pinned_defs(CatalogDef *out, int max) {
  int n = 0;
  cJSON *a = sb_addons();
  const cJSON *ad;
  if (!a)
    return 0;
  cJSON_ArrayForEach(ad, a) {
    if (!sb_addon_on(ad) || !addon_pinned(ad))
      continue;
    const cJSON *cats = js_arr(js_obj(ad, "manifest"), "catalogs"), *cat;
    if (!cats)
      continue;
    char base[ADDON_URL_MAX];
    addon_base(ad, base, sizeof base);
    cJSON_ArrayForEach(cat, cats) {
      const char *ct = js_str(cat, "type", NULL), *ci = js_str(cat, "id", NULL), *nm = js_str(cat, "name", "");
      char ex[200];
      if (!ct || !ci || n >= max || addon_cat_default_extra(cat, ex, sizeof ex))
        continue;
      char title[96], key[48], path[ADDON_URL_MAX], te[96], ie[300], t[420];
      snprintf(title, sizeof title, "%s: %s", nm, type_label(ct));
      snprintf(key, sizeof key, "pin_%d", n);
      addon_urlenc(ct, te, sizeof te);
      addon_urlenc(ci, ie, sizeof ie);
      snprintf(t, sizeof t, "/catalog/%s/%s", te, ie);
      addon_join(path, sizeof path, base, t);
      def_set(&out[n++], title, ct, path, ex, addon_cat_extra(cat, "skip", NULL, NULL, NULL), key);
    }
  }
  return n;
}
#define HOME_ROWS 8
/* the streaming service a catalogue is of, by the name it starts with ("Crave Trending Movies"): from 1, 0 for none.
   A service's two spellings share its number */
static int streaming_row(const char *title) {
  static const struct {
    const char *name;
    int id;
  } S[] = {
    { "Netflix", 1 },      { "Disney+", 2 },      { "Disney Plus", 2 }, { "Paramount+", 3 }, { "Paramount Plus", 3 },
    { "Amazon Prime", 4 }, { "Prime Video", 4 },  { "Crave", 5 },       { "HBO", 6 },        { "Apple TV", 7 },
    { "Hulu", 8 },         { "Peacock", 9 },      { "STARZ", 10 },      { "Showtime", 11 },  { "AMC+", 12 },
    { "CBC Gem", 13 },     { "Crunchyroll", 14 }, { "Discovery+", 15 }, { "Citytv+", 16 },   { "Global TV", 17 },
    { "BritBox", 18 },     { "Tubi", 19 },        { "Pluto TV", 20 },   { "Hayu", 21 },      { "MUBI", 22 },
    { "Shudder", 23 },     { "MGM+", 24 }
  };
  for (size_t i = 0; i < sizeof S / sizeof *S; i++) {
    size_t l = strlen(S[i].name);
    if (!strncasecmp(title, S[i].name, l) && !isalnum((unsigned char)title[l]))
      return S[i].id;
  }
  return 0;
}
/* the service's trending row of the same type among all the rows, -1 for none */
static int trending_row(const CatalogDef *d, int n, int row) {
  int sv = streaming_row(d[row].title);
  for (int i = 0; sv && i < n; i++)
    if (strstr(d[i].title, "Trending") && streaming_row(d[i].title) == sv && !strcmp(d[i].type, d[row].type))
      return i;
  return -1;
}
/* Home: the addons' first catalogues, then every streaming service's among the rest, wherever its addon stands. A
   service with a trending row shows that one alone, in the place of the first of its rows */
int sb_home_defs(CatalogDef *out, int max) {
  static CatalogDef all[192]; /* (the main thread only; too big for a stack) */
  static unsigned char used[192];
  int n = 0, m = board_defs(all, (int)(sizeof all / sizeof *all), 0);
  memset(used, 0, sizeof used);
  for (int i = 0; i < m && n < max; i++) {
    if (i >= HOME_ROWS && !streaming_row(all[i].title))
      continue;
    int t = trending_row(all, m, i), r = t < 0 ? i : t;
    if (!used[r])
      out[n++] = all[r];
    used[r] = 1;
  }
  if (!n) {
    const char *defs[4][4] = { { "Popular · Movies", "movie", CINEMETA "/catalog/movie/top", "cin_m_top" },
                               { "Popular · Series", "series", CINEMETA "/catalog/series/top", "cin_s_top" },
                               { "Top Rated · Movies", "movie", CINEMETA "/catalog/movie/imdbRating", "cin_m_ir" },
                               { "Top Rated · Series", "series", CINEMETA "/catalog/series/imdbRating", "cin_s_ir" } };
    for (int i = 0; i < 4 && n < max; i++)
      def_set(&out[n++], defs[i][0], defs[i][1], defs[i][2], NULL, 1, defs[i][3]);
  }
  return n;
}
/* Discover: Cinemeta's trending and top rated, its genres (the ones its manifest offers), then the installed catalogs
   Home has no room for */
int sb_disc_defs(CatalogDef *out, int max, const char *type, int own) {
  /* type NULL: Discover as it was (phones); "series" / "movie": the Shows or Movies tab, only catalogs of that type */
  const char *defs[4][4] = { { "Trending · Movies", "movie", CINEMETA "/catalog/movie/top", "d_m_top" },
                             { "Trending · Series", "series", CINEMETA "/catalog/series/top", "d_s_top" },
                             { "Top Rated · Movies", "movie", CINEMETA "/catalog/movie/imdbRating", "d_m_ir" },
                             { "Top Rated · Series", "series", CINEMETA "/catalog/series/imdbRating", "d_s_ir" } };
  const char *genres[5] = { "Action", "Comedy", "Sci-Fi", "Drama", "Horror" };
  const char *sgenres[5] = { "Drama", "Comedy", "Crime", "Sci-Fi", "Animation" };
  int n = 0, ser = type && !strcmp(type, "series");
  for (int i = 0; i < 4 && n < max; i++)
    if (type ? !strcmp(type, defs[i][1]) : i < 3)
      def_set(&out[n++], defs[i][0], defs[i][1], defs[i][2], NULL, 1, defs[i][3]);
  for (int i = 0; i < 5 && n < max; i++) {
    char ex[64] = "", key[16];
    addon_extra_add(ex, sizeof ex, "genre", ser ? sgenres[i] : genres[i]);
    snprintf(key, sizeof key, ser ? "d_sg_%d" : "d_g_%d", i);
    def_set(&out[n++], ser ? sgenres[i] : genres[i], ser ? "series" : "movie",
            ser ? CINEMETA "/catalog/series/top" : CINEMETA "/catalog/movie/top", ex, 1, key);
  }
  if (n < max &&
      !own) { /* own: the Shows / Movies tabs keep to their own rows; the addons' catalogues are on the Catalogue */
    int m = board_defs(out + n, max - n, HOME_ROWS), w = n;
    for (int i = 0; i < m; i++)
      if (!type || !strcmp(out[n + i].type, type)) {
        if (w != n + i)
          out[w] = out[n + i];
        w++;
      }
    n = w;
  }
  return n;
}
/* Shows / Movies without For You: Cinemeta's own catalogues by genre. Each genre has its row names (films, series) and
   a "Top rated" one; they are literal so the string tables can find them */
typedef struct {
  const char *g, *f, *s, *tf, *ts;
} KGenre;
static const KGenre KG[] = {
  { "Action", "Action films", "Action series", "Top rated action films", "Top rated action series" },
  { "Adventure", "Adventure films", "Adventure series", "Top rated adventure films", "Top rated adventure series" },
  { "Animation", "Animated films", "Animated series", "Top rated animated films", "Top rated animated series" },
  { "Biography", "Biographical films", "Biographical series", "Top rated biographical films",
    "Top rated biographical series" },
  { "Comedy", "Comedy films", "Comedy series", "Top rated comedy films", "Top rated comedy series" },
  { "Crime", "Crime films", "Crime series", "Top rated crime films", "Top rated crime series" },
  { "Documentary", "Documentaries", "Docuseries", "Top rated documentaries", "Top rated docuseries" },
  { "Drama", "Drama films", "Drama series", "Top rated drama films", "Top rated drama series" },
  { "Family", "Family films", "Family series", "Top rated family films", "Top rated family series" },
  { "Fantasy", "Fantasy films", "Fantasy series", "Top rated fantasy films", "Top rated fantasy series" },
  { "History", "Historical films", "Historical series", "Top rated historical films", "Top rated historical series" },
  { "Horror", "Horror films", "Horror series", "Top rated horror films", "Top rated horror series" },
  { "Mystery", "Mystery films", "Mystery series", "Top rated mystery films", "Top rated mystery series" },
  { "Romance", "Romance films", "Romance series", "Top rated romance films", "Top rated romance series" },
  { "Sci-Fi", "Sci-fi films", "Sci-fi series", "Top rated sci-fi films", "Top rated sci-fi series" },
  { "Sport", "Sports films", "Sports series", "Top rated sports films", "Top rated sports series" },
  { "Thriller", "Thrillers", "Thriller series", "Top rated thrillers", "Top rated thriller series" },
  { "War", "War films", "War series", "Top rated war films", "Top rated war series" },
  { "Western", "Westerns", "Western series", "Top rated westerns", "Top rated western series" },
  { "Reality-TV", "Reality TV", "Reality TV", "Top rated reality TV", "Top rated reality TV" },
  { "Talk-Show", "Talk shows", "Talk shows", "Top rated talk shows", "Top rated talk shows" },
  { "Game-Show", "Game shows", "Game shows", "Top rated game shows", "Top rated game shows" },
};
#define NKG ((int)(sizeof KG / sizeof KG[0]))
#define KMAXG 40
/* the genres Cinemeta's manifest offers for its "top" catalogue of a type (as the addon spells them) */
static int kind_genres(const char *type, char g[][32]) {
  int n = 0;
  cJSON *a = sb_addons();
  const cJSON *ad, *cat, *ex, *o;
  if (a)
    cJSON_ArrayForEach(ad, a) {
      const cJSON *m = js_obj(ad, "manifest");
      if (!sb_addon_on(ad) || strcmp(js_str(m, "id", ""), "com.linvo.cinemeta"))
        continue;
      cJSON_ArrayForEach(cat, js_arr(m, "catalogs")) {
        if (strcmp(js_str(cat, "type", ""), type) || strcmp(js_str(cat, "id", ""), "top"))
          continue;
        const cJSON *opts = js_arr(cat, "genres");
        cJSON_ArrayForEach(ex, js_arr(cat, "extra"))
          if (!strcmp(js_str(ex, "name", ""), "genre") && js_arr(ex, "options"))
            opts = js_arr(ex, "options");
        cJSON_ArrayForEach(o, opts)
          if (cJSON_IsString(o) && n < KMAXG)
            copy_str(g[n++], 32, o->valuestring);
        if (n)
          return n;
      }
    }
  for (int i = 0; i < NKG && n < KMAXG; i++) /* no manifest in the account: what Cinemeta has offered */
    if (i < NKG - 3 || !strcmp(type, "series"))
      copy_str(g[n++], 32, KG[i].g);
  return n;
}
static int kind_push(CatalogDef *out, int *n, int cap, const CatalogDef *home, int nh, const char *title,
                     const char *type, const char *what, const char *genre, const char *key) {
  char ex[64] = "", path[ADDON_URL_MAX];
  CatalogDef d;
  if (*n >= cap)
    return 0;
  if (genre)
    addon_extra_add(ex, sizeof ex, "genre", genre);
  snprintf(path, sizeof path, CINEMETA "/catalog/%s/%s", type, what);
  def_set(&d, title, type, path, ex, 1, key);
  for (int h = 0; h < nh; h++)
    if (!strcmp(home[h].url, d.url))
      return 0; /* Home has this row: not twice */
  out[(*n)++] = d;
  return 1;
}
static void kind_genre_row(CatalogDef *out, int *n, int cap, const CatalogDef *home, int nh, const char *type,
                           const char *g, int gi, int top) {
  const KGenre *kg = NULL;
  char title[96], key[48];
  int ser = !strcmp(type, "series");
  for (int i = 0; i < NKG && !kg; i++)
    if (!strcmp(KG[i].g, g))
      kg = &KG[i];
  if (kg)
    copy_str(title, sizeof title, T(top ? (ser ? kg->ts : kg->tf) : (ser ? kg->s : kg->f)));
  else
    snprintf(title, sizeof title, top ? "Top rated %s" : "%s", g);
  snprintf(key, sizeof key, "k_%c_%c%d", type[0], top ? 'r' : 'g', gi);
  kind_push(out, n, cap, home, nh, title, type, top ? "imdbRating" : "top", g, key);
}
/* Shows ("series") or Movies ("movie") of Cinemeta: Trending, New in {year}, Top rated, then a row per genre (Drama,
   Comedy, Action, Crime, Sci-Fi first) with its "Top rated" row four places later. 36 rows, 20 when lowMem. A row whose
   address Home already has is left out */
int sb_kind_defs(CatalogDef *out, int max, const char *type, int lowMem) {
  int ser = !strcmp(type, "series"), cap = lowMem ? 20 : 36, n = 0, nh;
  static CatalogDef home[12]; /* (the main thread only) */
  char title[96], key[48], gl[KMAXG][32], gx[16];
  static const char *const first[5] = { "Drama", "Comedy", "Action", "Crime", "Sci-Fi" };
  time_t t = time(NULL);
  struct tm tm;
  if (max < cap)
    cap = max;
  nh = sb_home_defs(home, 12);
  localtime_r(&t, &tm);
  snprintf(key, sizeof key, "k_%c_top", type[0]);
  kind_push(out, &n, cap, home, nh, ser ? T("Trending series") : T("Trending films"), type, "top", NULL, key);
  snprintf(title, sizeof title, "%s %d", T("New in"), tm.tm_year + 1900);
  snprintf(gx, sizeof gx, "%d", tm.tm_year + 1900);
  snprintf(key, sizeof key, "k_%c_year", type[0]);
  kind_push(out, &n, cap, home, nh, title, type, "year", gx, key);
  snprintf(key, sizeof key, "k_%c_ir", type[0]);
  kind_push(out, &n, cap, home, nh, ser ? T("Top rated series") : T("Top rated films"), type, "imdbRating", NULL, key);
  int ng = kind_genres(type, gl), order[KMAXG], no = 0;
  for (int f = 0; f < 5; f++)
    for (int i = 0; i < ng; i++)
      if (!strcmp(gl[i], first[f]))
        order[no++] = i;
  for (int i = 0; i < ng; i++) {
    int in = 0;
    for (int j = 0; j < no && !in; j++)
      in = order[j] == i;
    if (!in)
      order[no++] = i;
  }
  /* G1 G2 G3, then each further genre followed by the Top rated row of the one three before it; the rest at the end */
  for (int i = 0; i < no && n < cap; i++) {
    kind_genre_row(out, &n, cap, home, nh, type, gl[order[i]], order[i], 0);
    if (i >= 3)
      kind_genre_row(out, &n, cap, home, nh, type, gl[order[i - 3]], order[i - 3], 1);
  }
  for (int i = no > 3 ? no - 3 : 0; i < no && n < cap; i++)
    kind_genre_row(out, &n, cap, home, nh, type, gl[order[i]], order[i], 1);
  return n;
}
/* the Catalogue tab: every installed catalogue of every addon, in addon order (Home's first rows too) */
int sb_all_defs(CatalogDef *out, int max) {
  return board_defs(out, max, 0);
}
/* ---- a collection's sources (the order of Nuvio's fetchAddonSourceItems, GPL-3.0) ---- */
static const cJSON *cat_find(const cJSON *ad, const char *id, const char *type, int comma) {
  const cJSON *cats = js_arr(js_obj(ad, "manifest"), "catalogs"), *c;
  size_t l = comma && strchr(id, ',') ? (size_t)(strchr(id, ',') - id) : strlen(id);
  if (!cats)
    return NULL;
  cJSON_ArrayForEach(c, cats) {
    const char *ci = js_str(c, "id", ""), *ct = js_str(c, "type", "");
    if (!strcmp(ct, type) && strlen(ci) == l && !strncmp(ci, id, l))
      return c;
  }
  return NULL;
}
static void cat_def(CatalogDef *d, const cJSON *ad, const char *type, const char *id, const char *extra, int skip,
                    const char *title) {
  char base[ADDON_URL_MAX], path[ADDON_URL_MAX], te[96], ie[300], t[420], key[48];
  unsigned h = 5381;
  for (const char *s = id; *s; s++)
    h = h * 33 + (unsigned char)*s;
  for (const char *s = type; *s; s++)
    h = h * 33 + (unsigned char)*s;
  addon_base(ad, base, sizeof base);
  addon_urlenc(type, te, sizeof te);
  addon_urlenc(id, ie, sizeof ie);
  snprintf(t, sizeof t, "/catalog/%s/%s", te, ie);
  addon_join(path, sizeof path, base, t);
  snprintf(key, sizeof key, "c%08x", h);
  def_set(d, title, type, path, extra, skip, key);
}
/* a source to a catalog: its addon by id, then address; the catalog by id and type, then the id before its comma; else
   any addon listing it. An addon that lists no such catalog is still asked (with the source's own type): AIOMetadata
   answers for catalogs left out of its manifest, and pages them, so those page too until a page brings nothing new */
int sb_source_def(const char *addonId, const char *baseUrl, const char *type, const char *catalog, const char *genre,
                  const char *title, CatalogDef *d) {
  cJSON *a = sb_addons();
  const cJSON *x, *ad = NULL, *cat = NULL;
  if (!a)
    return 0;
  cJSON_ArrayForEach(x, a) {
    if (!sb_addon_on(x))
      continue;
    char k[300];
    sb_addon_key(x, k, sizeof k);
    if (!strcmp(k, addonId)) {
      ad = x;
      break;
    }
  }
  if (!ad && *baseUrl)
    cJSON_ArrayForEach(x, a) {
      if (!sb_addon_on(x))
        continue;
      char b[ADDON_URL_MAX];
      addon_base(x, b, sizeof b);
      if (!strcmp(b, baseUrl)) {
        ad = x;
        break;
      }
    }
  if (ad) {
    cat = cat_find(ad, catalog, type, 0);
    if (!cat)
      cat = cat_find(ad, catalog, type, 1);
  }
  if (!cat)
    cJSON_ArrayForEach(x, a) {
      if (!sb_addon_on(x))
        continue;
      const cJSON *c = cat_find(x, catalog, type, 0);
      if (c) {
        ad = x;
        cat = c;
        break;
      }
    }
  if (!ad)
    return 0;
  char ex[200] = "", t2[96];
  if (*genre)
    addon_extra_add(ex, sizeof ex, "genre", genre);
  if (cat) {
    const char *nm = js_str(cat, "name", "");
    snprintf(t2, sizeof t2, "%s · %s", *nm ? nm : title, type_label(js_str(cat, "type", type)));
    title = t2;
  }
  cat_def(d, ad, cat ? js_str(cat, "type", type) : type, cat ? js_str(cat, "id", catalog) : catalog, ex,
          cat ? addon_cat_extra(cat, "skip", NULL, NULL, NULL) : 1, title);
  return 1;
}
static void name_norm(const char *s, char *out, size_t cap) {
  size_t n = 0;
  for (; *s && n + 1 < cap; s++) {
    unsigned char c = (unsigned char)*s;
    if (c >= 'A' && c <= 'Z')
      c = (unsigned char)(c + 32);
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))
      out[n++] = (char)c;
  }
  out[n] = 0;
}
static int has_word(const char *s, const char *w) {
  size_t l = strlen(w);
  for (const char *p = s; *p;) {
    char t[64];
    size_t n = 0;
    while (*p && !isalnum((unsigned char)*p))
      p++;
    while (*p && isalnum((unsigned char)*p)) {
      if (n + 1 < sizeof t)
        t[n++] = (char)tolower((unsigned char)*p);
      p++;
    }
    t[n] = 0;
    if (n == l && !strcmp(t, w))
      return 1;
  }
  return 0;
}
/* the installed catalogs that carry a tile's name, from any addon: "HBO Max" finds HBO and HBO Latest. Whole words of
   the catalog's id or name, so War does not find Award; only catalogs a board can ask for with nothing chosen */
int sb_name_defs(const char *title, CatalogDef *out, int max) {
  static const char *const AL[][2] = { { "hbomax", "hbo" },         { "max", "hbo" },
                                       { "appletv", "apple" },      { "primevideo", "amazon" },
                                       { "amazonprime", "amazon" }, { "prime", "amazon" },
                                       { "disneyplus", "disney" },  { "paramountplus", "paramount" } };
  char t[96], t2[96] = "";
  name_norm(title, t, sizeof t);
  if (strlen(t) < 3)
    return 0;
  for (size_t i = 0; i < sizeof AL / sizeof *AL; i++)
    if (!strcmp(t, AL[i][0]))
      snprintf(t2, sizeof t2, "%s", AL[i][1]);
  int n = 0;
  cJSON *a = sb_addons();
  const cJSON *ad;
  if (!a)
    return 0;
  cJSON_ArrayForEach(ad, a) {
    if (!sb_addon_on(ad))
      continue;
    const cJSON *cats = js_arr(js_obj(ad, "manifest"), "catalogs"), *cat;
    if (!cats)
      continue;
    cJSON_ArrayForEach(cat, cats) {
      if (n >= max)
        return n;
      const char *ct = js_str(cat, "type", ""), *ci = js_str(cat, "id", ""), *nm = js_str(cat, "name", "");
      char ex[200], nn[96];
      if (!*ct || !*ci || addon_cat_default_extra(cat, ex, sizeof ex))
        continue;
      name_norm(nm, nn, sizeof nn);
      if (!strcmp(nn, t) || has_word(ci, t) || has_word(nm, t) || (*t2 && (has_word(ci, t2) || has_word(nm, t2)))) {
        char ti[96];
        snprintf(ti, sizeof ti, "%s%s%s", nm, *nm ? " · " : "", type_label(ct));
        cat_def(&out[n++], ad, ct, ci, ex, addon_cat_extra(cat, "skip", NULL, NULL, NULL), ti);
      }
    }
  }
  return n;
}
void sb_meta_line(const cJSON *m, char *out, size_t cap) {
  const char *rel = js_str(m, "releaseInfo", NULL);
  char yr[32] = "";
  if (rel)
    copy_str(yr, sizeof yr, rel);
  else {
    double y = js_num(m, "year", 0);
    if (y)
      snprintf(yr, sizeof yr, "%d", (int)y);
    else
      copy_str(yr, sizeof yr, js_str(m, "year", ""));
  }
  const char *rt = js_str(m, "runtime", "");
  const cJSON *ir = cJSON_GetObjectItemCaseSensitive(m, "imdbRating");
  char irs[16] = "";
  if (cJSON_IsNumber(ir))
    snprintf(irs, sizeof irs, "%.1f", ir->valuedouble);
  else if (cJSON_IsString(ir) && ir->valuestring[0])
    copy_str(irs, sizeof irs, ir->valuestring);
  snprintf(out, cap, "%s%s%s%s%s%s", yr, (*yr && (*rt || *irs)) ? "   " : "", rt, (*rt && *irs) ? "   " : "",
           *irs ? "IMDb " : "", irs);
}
static int meta_is_anime(const cJSON *m) {
  if (js_bool(m, "anime", 0))
    return 1;
  if (!strstr(js_str(m, "country", ""), "Japan"))
    return 0;
  const cJSON *g;
  cJSON_ArrayForEach(g, js_arr(m, "genres"))
    if (cJSON_IsString(g) && !strcmp(g->valuestring, "Animation"))
      return 1;
  return 0;
}
void sb_fill_item(Item *it, const cJSON *m, const char *type) {
  memset(it, 0, sizeof *it);
  copy_str(it->id, sizeof it->id, js_str(m, "id", js_str(m, "_id", "")));
  copy_str(it->type, sizeof it->type, js_str(m, "type", type ? type : ""));
  it->anime = lib_id_is_anime(it->type, it->id) || meta_is_anime(m);
  copy_str(it->name, sizeof it->name, js_str(m, "name", ""));
  copy_str(it->poster, sizeof it->poster, js_str(m, "poster", ""));
  copy_str(it->background, sizeof it->background, js_str(m, "background", ""));
  copy_str(it->logo, sizeof it->logo, js_str(m, "logo", ""));
  copy_str(it->description, sizeof it->description, js_str(m, "description", ""));
  const char *ml = js_str(m, "metaLine", NULL);
  if (ml)
    copy_str(it->metaLine, sizeof it->metaLine, ml);
  else
    sb_meta_line(m, it->metaLine, sizeof it->metaLine); /* the cached slim list keeps it ready-made */
}
void itemlist_free(ItemList *l) {
  if (l) {
    free(l->items);
    free(l);
  }
}
void itemlist_clear(ItemList *l) {
  if (l) {
    free(l->items);
    l->items = NULL;
    l->n = 0;
  }
} /* a list that lives in its owner */
static ItemList *list_from_metas(const cJSON *metas, const char *type, int max) {
  ItemList *l = calloc(1, sizeof *l);
  int n = cJSON_GetArraySize(metas);
  l->total = n;
  if (n > max)
    n = max;
  l->items = calloc(n ? n : 1, sizeof(Item));
  const cJSON *m;
  cJSON_ArrayForEach(m, metas) {
    if (l->n >= n)
      break;
    sb_fill_item(&l->items[l->n], m, type);
    if (l->items[l->n].id[0])
      l->n++;
  }
  return l;
}
typedef struct {
  char url[ADDON_URL_MAX + 256], type[16], key[ADDON_URL_MAX + 270];
  int n, nocache, noAnime;
  void (*cb)(ItemList *, int, void *);
  void *ud;
  char *cachedJson;
} CatReq;
static void exclude_anime(ItemList *l) {
  int n = 0;
  for (int i = 0; i < l->n; i++)
    if (!l->items[i].anime)
      l->items[n++] = l->items[i];
  l->n = n;
}
static void cat_answer(const CatReq *r, ItemList *l, int cached) {
  if (r->noAnime)
    exclude_anime(l);
  r->cb(l, cached, r->ud);
}
static void on_catalog(int st, const unsigned char *b, size_t len, void *ud) {
  CatReq *r = ud;
  Uint32 tq0 = SDL_GetTicks();
  cJSON *j = st == 200 ? net_json(b) : NULL;
  const cJSON *metas = js_arr(j, "metas");
  if (metas && cJSON_GetArraySize(metas) && r->nocache)
    r->cb(list_from_metas(metas, r->type, r->n), 0, r->ud); /* a search: no disk copy */
  else if (metas && cJSON_GetArraySize(metas)) {
    ItemList *l = list_from_metas(metas, r->type, r->n);
    Uint32 tq1 = SDL_GetTicks();
    /* the slim list is what is cached; a copy under 12 h old stays on screen (the fresh order shows next launch) */
    cJSON *slim = cJSON_CreateArray();
    for (int i = 0; i < l->n; i++) {
      Item *it = &l->items[i];
      cJSON *o = cJSON_CreateObject();
      cJSON_AddStringToObject(o, "id", it->id);
      cJSON_AddStringToObject(o, "type", it->type);
      cJSON_AddStringToObject(o, "name", it->name);
      cJSON_AddStringToObject(o, "poster", it->poster);
      cJSON_AddStringToObject(o, "background", it->background);
      cJSON_AddStringToObject(o, "logo", it->logo);
      cJSON_AddStringToObject(o, "description", it->description);
      cJSON_AddStringToObject(o, "metaLine", it->metaLine);
      if (it->anime)
        cJSON_AddBoolToObject(o, "anime", 1);
      cJSON_AddItemToArray(slim, o);
    }
    char *txt = cJSON_PrintUnformatted(slim);
    cJSON_Delete(slim);
    int same = r->cachedJson && !strcmp(r->cachedJson, txt);
    char cp[1200];
    int fresh = r->cachedJson && cache_file(r->key, 43200, cp, sizeof cp);
    if (!fresh)
      cache_write(r->key, (unsigned char *)txt, strlen(txt));
    {
      AddonCache h;
      addon_cache_hints(j, &h);
      char hk[ADDON_URL_MAX + 270], v[24];
      snprintf(hk, sizeof hk, "cah:%s", r->url);
      int k = snprintf(v, sizeof v, "%ld", h.maxAge > 0 ? h.maxAge : 0);
      cache_write(hk, (unsigned char *)v, (size_t)k);
    } /* how long the addon says it holds */
    Uint32 tq2 = SDL_GetTicks();
    if (!same && !fresh)
      cat_answer(r, l, 0);
    else
      itemlist_free(l);
    if (getenv("SB_SLOWLOG"))
      fprintf(stderr, "[cat] %d metas, %d kept: list %u ms, slim %u ms, page %u ms (%s)\n", cJSON_GetArraySize(metas),
              r->n, tq1 - tq0, tq2 - tq1, SDL_GetTicks() - tq2,
              same    ? "same"
              : fresh ? "fresh copy shown"
                      : "new");
    free(txt);
  } else if (!r->cachedJson) {
    ItemList *l = calloc(1, sizeof *l);
    l->items = calloc(1, sizeof(Item));
    l->total = metas ? 0 : -1;
    r->cb(l, 0, r->ud);
  } /* no answer at all: -1 */
  net_json_free(j);
  free(r->cachedJson);
  free(r);
}
static void catalog_url(const char *url, const char *type, int n, int noAnime, void (*cb)(ItemList *, int, void *),
                        void *ud) {
  CatReq *r = calloc(1, sizeof *r);
  copy_str(r->url, sizeof r->url, url);
  copy_str(r->type, sizeof r->type, type);
  /* Older slim lists lack anime metadata. Keep Home's cache and build a separate typed copy as needed. */
  snprintf(r->key, sizeof r->key, "%s:%s", noAnime ? "cat2" : "cat", url);
  r->n = n;
  r->noAnime = noAnime;
  r->cb = cb;
  r->ud = ud;
  size_t cl;
  unsigned char *t = cache_read(r->key, 0, &cl);
  if (t) {
    cJSON *c = cJSON_Parse((const char *)t);
    if (cJSON_IsArray(c) && cJSON_GetArraySize(c)) {
      r->cachedJson = (char *)t;
      cat_answer(r, list_from_metas(c, type, n), 1);
    } else
      free(t);
    cJSON_Delete(c);
  }
  /* the addon's own cacheMaxAge: a copy younger than that is the answer (no request) */
  if (r->cachedJson) {
    char hk[ADDON_URL_MAX + 270], cp[1200];
    snprintf(hk, sizeof hk, "cah:%s", url);
    size_t hl;
    unsigned char *h = cache_read(hk, 0, &hl);
    long age = h ? atol((const char *)h) : 0;
    free(h);
    if (age > 0 && cache_file(r->key, age, cp, sizeof cp)) {
      free(r->cachedJson);
      free(r);
      return;
    }
  }
  net_get(url, on_catalog, r);
}
void sb_catalog_url(const char *url, const char *type, int n, void (*cb)(ItemList *, int, void *), void *ud) {
  catalog_url(url, type, n, 0, cb, ud);
}
void sb_catalog_url_no_anime(const char *url, const char *type, int n, void (*cb)(ItemList *, int, void *), void *ud) {
  catalog_url(url, type, n, 1, cb, ud);
}
/* a search's catalog: no disk copy read or written (one-off queries; Search keeps its own in memory), asked on the
   quick lane or (bg) the previews' lane, which sits idle while Search is up; timeoutMs at most. The request's id, for
   net_cancel */
unsigned sb_search_catalog(const char *url, const char *type, int n, int bg, int timeoutMs,
                           void (*cb)(ItemList *, int, void *), void *ud) {
  CatReq *r = calloc(1, sizeof *r);
  copy_str(r->url, sizeof r->url, url);
  copy_str(r->type, sizeof r->type, type);
  r->n = n;
  r->nocache = 1;
  r->cb = cb;
  r->ud = ud;
  return bg ? net_get_bg(url, timeoutMs, on_catalog, r) : net_get_timeout(url, timeoutMs, on_catalog, r);
}
void sb_catalog(const CatalogDef *d, void (*cb)(ItemList *, int, void *), void *ud) {
  catalog_url(d->url, d->type, 16, d->noAnime, cb, ud);
}
/* a further page: the extra the catalog is shown with, and skip */
typedef struct {
  char type[16];
  int noAnime;
  void (*cb)(ItemList *, int, void *);
  void *ud;
} PageReq;
static void on_page(int st, const unsigned char *b, size_t len, void *ud) {
  (void)len;
  PageReq *r = ud;
  cJSON *j = st == 200 ? net_json(b) : NULL;
  const cJSON *metas = js_arr(j, "metas");
  const cJSON *hm = cJSON_GetObjectItemCaseSensitive(j, "hasMore");
  int more = cJSON_IsBool(hm) ? cJSON_IsTrue(hm) : -1;
  if (st == 200 && !j)
    fprintf(stderr, "[addon] a catalog page that is not JSON\n");
  ItemList *l = st == 200 || st == 404 ? list_from_metas(metas, r->type, 200) : NULL;
  if (l && r->noAnime)
    exclude_anime(l);
  r->cb(l, more, r->ud);
  net_json_free(j);
  free(r);
}
void sb_catalog_page(const CatalogDef *d, int skip, void (*cb)(ItemList *, int, void *), void *ud) {
  char ex[260], sk[16], t[280], url[ADDON_URL_MAX + 300];
  copy_str(ex, sizeof ex, d->extra);
  snprintf(sk, sizeof sk, "%d", skip);
  addon_extra_add(ex, sizeof ex, "skip", sk);
  snprintf(t, sizeof t, "/%s.json", ex);
  addon_join(url, sizeof url, d->path, t);
  PageReq *r = calloc(1, sizeof *r);
  copy_str(r->type, sizeof r->type, d->type);
  r->noAnime = d->noAnime;
  r->cb = cb;
  r->ud = ud;
  net_get(url, on_page, r);
}
/* an addon whose search takes a description ("a film where he dodges bullets"): its manifest says so */
static int addon_ai(const cJSON *ad) {
  static const char *const W[] = { "scoutsearch", "aisearch", "ai search", "natural-language", "natural language" };
  const cJSON *m = js_obj(ad, "manifest");
  const char *f[3] = { js_str(m, "id", ""), js_str(m, "name", ""), js_str(m, "description", "") };
  for (int i = 0; i < 3; i++)
    for (size_t k = 0; k < sizeof W / sizeof *W; k++) {
      size_t L = strlen(W[k]);
      for (const char *p = f[i]; *p; p++)
        if (!strncasecmp(p, W[k], L))
          return 1;
    }
  return 0;
}
/* Cinemeta's films and series whatever the account holds (its Cinemeta may have had its search taken out, and another
   addon that searches does not have to know films), then every catalog that takes a search (and needs nothing else), in
   addon order */
int sb_search_defs(const char *q, CatalogDef *out, int max) {
  int n = 0;
  static const char *const CT[2] = { "movie", "series" };
  for (int i = 0; i < 2 && n < max; i++) {
    char path[80], ex[300] = "";
    snprintf(path, sizeof path, CINEMETA "/catalog/%s/top", CT[i]);
    addon_extra_add(ex, sizeof ex, "search", q);
    def_set(&out[n++], "Cinemeta", CT[i], path, ex, 0, "");
  }
  cJSON *a = sb_addons();
  const cJSON *ad;
  if (!a)
    return n;
  static const char *const SN[1] = { "search" };
  cJSON_ArrayForEach(ad, a) {
    if (!sb_addon_on(ad))
      continue;
    const cJSON *cats = js_arr(js_obj(ad, "manifest"), "catalogs"), *cat;
    char base[ADDON_URL_MAX];
    addon_base(ad, base, sizeof base);
    if (cats)
      cJSON_ArrayForEach(cat, cats) {
        const char *ctype = js_str(cat, "type", NULL), *cid = js_str(cat, "id", NULL);
        if (!ctype || !cid || !addon_cat_accepts(cat, SN, 1) || n >= max)
          continue;
        char path[ADDON_URL_MAX], te[96], ie[300], t[420], ex[300] = "";
        addon_urlenc(ctype, te, sizeof te);
        addon_urlenc(cid, ie, sizeof ie);
        snprintf(t, sizeof t, "/catalog/%s/%s", te, ie);
        addon_join(path, sizeof path, base, t);
        if (!strcmp(path, out[0].path) || (n > 1 && !strcmp(path, out[1].path)))
          continue; /* Cinemeta's own, asked already */
        addon_extra_add(ex, sizeof ex, "search", q);
        def_set(&out[n], js_str(cat, "name", ""), ctype, path, ex, addon_cat_extra(cat, "skip", NULL, NULL, NULL), "");
        out[n++].ai = addon_ai(ad);
      }
  }
  return n;
}

/* ---- pictures ------------------------------------------------------------------------------ */
const char *sb_poster_of(const Item *it, char *buf, size_t cap) {
  if (it->poster[0]) {
    copy_str(buf, cap, it->poster);
    if (find_in(buf, "images.metahub.space/poster/")) {
      replace_in(buf, cap, "/poster/small/", "/poster/medium/");
      replace_in(buf, cap, "/poster/large/", "/poster/medium/"); /* small is WebP; medium is JPEG */
    } else if (find_in(buf, "image.tmdb.org/t/p/")) {
      const char *k[] = { "/t/p/w500/", "/t/p/w780/", "/t/p/w1280/", "/t/p/original/" };
      for (int i = 0; i < 4; i++)
        replace_in(buf, cap, k[i], "/t/p/w342/");
    }
    return buf;
  }
  if (sb_is_imdb(it->id)) {
    snprintf(buf, cap, "https://images.metahub.space/poster/medium/%s/img", it->id);
    return buf;
  }
  buf[0] = 0;
  return buf;
}
static const char *bg_of(const Item *it, char *buf, size_t cap) {
  if (it->background[0])
    copy_str(buf, cap, it->background);
  else if (sb_is_imdb(it->id))
    snprintf(buf, cap, "https://images.metahub.space/background/medium/%s/img", it->id);
  else
    copy_str(buf, cap, it->poster);
  return buf;
}
const char *sb_bg_small(const Item *it, char *buf, size_t cap) {
  bg_of(it, buf, cap);
  if (find_in(buf, "images.metahub.space/background/")) {
    const char *k[] = { "/background/medium/", "/background/large/" };
    for (int i = 0; i < 2; i++)
      replace_in(buf, cap, k[i], "/background/small/");
  } else if (find_in(buf, "image.tmdb.org/t/p/")) {
    const char *k[] = { "/t/p/w500/", "/t/p/w780/", "/t/p/w1280/", "/t/p/original/" };
    for (int i = 0; i < 4; i++)
      replace_in(buf, cap, k[i], "/t/p/w300/");
  }
  return buf;
}
const char *sb_bg_mid(const Item *it, char *buf, size_t cap) {
  bg_of(it, buf, cap);
  if (find_in(buf, "images.metahub.space/background/")) {
    const char *k[] = { "/background/small/", "/background/large/" };
    for (int i = 0; i < 2; i++)
      replace_in(buf, cap, k[i], "/background/medium/");
  } else if (find_in(buf, "image.tmdb.org/t/p/"))
    replace_in(buf, cap, "/t/p/original/", "/t/p/w1280/");
  return buf;
}
/* a card open wide (800 px): TMDB's 780 px picture, a third of the pixels of 1280 to fetch and decode */
const char *sb_bg_card(const Item *it, char *buf, size_t cap) {
  sb_bg_mid(it, buf, cap);
  if (find_in(buf, "image.tmdb.org/t/p/"))
    replace_in(buf, cap, "/t/p/w1280/", "/t/p/w780/");
  return buf;
}
const char *sb_bg_large(const Item *it, char *buf, size_t cap) {
  bg_of(it, buf, cap);
  if (find_in(buf, "images.metahub.space/background/")) {
    const char *k[] = { "/background/small/", "/background/medium/" };
    for (int i = 0; i < 2; i++)
      replace_in(buf, cap, k[i], "/background/large/");
  } else if (find_in(buf, "image.tmdb.org/t/p/")) {
    const char *k[] = { "/t/p/w300/", "/t/p/w500/", "/t/p/w780/", "/t/p/w1280/" };
    for (int i = 0; i < 4; i++)
      replace_in(buf, cap, k[i], "/t/p/original/");
  }
  return buf;
}
const char *sb_logo_of(const Item *it, char *buf, size_t cap) {
  if (it->logo[0])
    copy_str(buf, cap, it->logo);
  else if (sb_is_imdb(it->id))
    snprintf(buf, cap, "https://images.metahub.space/logo/medium/%s/img", it->id);
  else
    buf[0] = 0;
  return buf;
}
/* "2h 10min", "130 min", "1 h 5 m" (a year or a year span is not a count of minutes) */
static int unit_at(const char *q, char u, const char *longs[]) {
  if (*q != u)
    return 0;
  q++;
  for (int i = 0; longs[i]; i++) {
    size_t n = strlen(longs[i]);
    if (!strncmp(q, longs[i], n)) {
      q += n;
      break;
    }
  }
  return !(*q >= 'a' && *q <= 'z');
}
int sb_runtime_min(const char *s) {
  if (!s)
    return 0;
  char buf[128];
  copy_str(buf, sizeof buf, s);
  for (char *q = buf; *q; q++)
    if (*q >= 'A' && *q <= 'Z')
      *q += 32;
  /* blank out "2019 - 2021" / "2019-" */
  for (char *q = buf; *q; q++) {
    int i = 0;
    while (q[i] >= '0' && q[i] <= '9')
      i++;
    if (i == 4 && (q == buf || !(q[-1] >= '0' && q[-1] <= '9'))) {
      char *e = q + 4;
      while (*e == ' ')
        e++;
      if (*e == '-' || !strncmp(e, "\xe2\x80\x93", 3)) {
        e += *e == '-' ? 1 : 3;
        while (*e == ' ')
          e++;
        int j = 0;
        while (e[j] >= '0' && e[j] <= '9')
          j++;
        if (j == 4)
          e += 4;
        memset(q, ' ', e - q);
        q = e - 1;
      }
    }
  }
  static const char *HL[] = { "ours", "our", "rs", "r", NULL }, *ML[] = { "inutes", "inute", "ins", "in", NULL };
  int h = -1, m = -1;
  for (const char *q = buf; *q; q++) {
    if (!(*q >= '0' && *q <= '9') || (q > buf && q[-1] >= '0' && q[-1] <= '9'))
      continue;
    int v = atoi(q);
    const char *e = q;
    while (*e >= '0' && *e <= '9')
      e++;
    while (*e == ' ')
      e++;
    if (h < 0 && unit_at(e, 'h', HL))
      h = v;
    else if (m < 0 && unit_at(e, 'm', ML))
      m = v;
  }
  if (h < 0 && m < 0)
    return 0;
  return (h > 0 ? h * 60 : 0) + (m > 0 ? m : 0);
}
void sb_fmt_runtime(int mn, char *out, size_t cap) {
  if (mn <= 0) {
    out[0] = 0;
    return;
  }
  char h[8], m[8];
  snprintf(h, sizeof h, "%d", mn / 60);
  snprintf(m, sizeof m, "%d", mn % 60);
  if (mn / 60)
    copy_str(out, cap, mn % 60 ? T2("{h}h {m}min", "h", h, "m", m) : T1("{h}h", "h", h));
  else
    copy_str(out, cap, T1("{m}min", "m", m));
}

/* ---- metadata cache ------------------------------------------------------------------------ */
typedef struct {
  char key[96];
  cJSON *meta;
  unsigned use;
} MetaEnt;
static MetaEnt metaMem[40];
static unsigned metaUse, metaVer = 1; /* metaVer: bumps whenever an entry comes or goes */
static int meta_slot(const char *type, const char *id) {
  char k[96];
  snprintf(k, sizeof k, "%s_%s", type, id);
  for (int i = 0; i < 40; i++)
    if (metaMem[i].meta && !strcmp(metaMem[i].key, k)) {
      metaMem[i].use = ++metaUse;
      return i;
    }
  return -1;
}
cJSON *sb_meta_cached(const char *type, const char *id) {
  int i = meta_slot(type, id);
  return i >= 0 ? metaMem[i].meta : NULL;
}
static void meta_put(const char *k, cJSON *m) {
  metaVer++;
  int slot = 0;
  unsigned old = 0xffffffffu;
  for (int i = 0; i < 40; i++) {
    if (!metaMem[i].meta) {
      slot = i;
      break;
    }
    if (metaMem[i].use < old) {
      old = metaMem[i].use;
      slot = i;
    }
  }
  if (metaMem[slot].meta)
    cJSON_Delete(metaMem[slot].meta);
  copy_str(metaMem[slot].key, sizeof metaMem[slot].key, k);
  metaMem[slot].meta = m;
  metaMem[slot].use = ++metaUse;
}
#define META_BASES 8
typedef struct {
  char type[16], id[64], key[96];
  void (*cb)(cJSON *, void *);
  void *ud;
  int fresh;
  char bases[META_BASES][ADDON_URL_MAX];
  int nb, bi;
} MetaReq;
static void meta_try(MetaReq *r);
static void on_meta(int st, const unsigned char *b, size_t n, void *ud) {
  MetaReq *r = ud;
  cJSON *j = st == 200 ? net_json(b) : NULL;
  cJSON *m = j ? cJSON_DetachItemFromObjectCaseSensitive(j, "meta") : NULL;
  net_json_free(j);
  if (!cJSON_IsObject(m)) {
    cJSON_Delete(m);
    meta_try(r);
    return;
  }
  char ck[128];
  snprintf(ck, sizeof ck, "meta:%s", r->key);
  cache_write(ck, b, n); /* the answer as it came ({"meta":...}): printing a series' tree again took a frame */
  meta_put(r->key, m);
  if (!r->fresh)
    r->cb(m, r->ud);
  free(r);
}
static void meta_try(MetaReq *r) {
  if (r->bi >= r->nb) {
    if (!r->fresh)
      r->cb(NULL, r->ud);
    free(r);
    return;
  }
  char url[ADDON_URL_MAX + 512];
  addon_url(url, sizeof url, r->bases[r->bi++], "meta", r->type, r->id, NULL);
  net_get(url, on_meta, r);
}
static void meta_go(MetaReq *r) {
  if (!r->nb && !r->fresh) {
    r->cb(NULL, r->ud);
    free(r);
    return;
  }
  if (!r->nb) {
    free(r);
    return;
  }
  meta_try(r);
}
static void on_meta_disk(int st, const unsigned char *b, size_t n, void *ud) {
  MetaReq *r = ud;
  (void)n;
  cJSON *c = st == 200 ? net_json(b) : NULL;
  AddonCache h;
  addon_cache_hints(c, &h);
  if (cJSON_IsObject(cJSON_GetObjectItemCaseSensitive(c, "meta"))) {
    cJSON *m = cJSON_DetachItemFromObjectCaseSensitive(c, "meta");
    cJSON_Delete(c);
    c = m;
  } /* written as the answer came */
  if (h.maxAge > 0 && cJSON_IsObject(c)) {
    char ck[128], cp[1200];
    snprintf(ck, sizeof ck, "meta:%s", r->key);
    if (cache_file(ck, h.maxAge, cp, sizeof cp))
      r->nb = 0;
  } /* younger than the addon's cacheMaxAge: no request */
  cJSON *m = sb_meta_cached(r->type, r->id); /* asked again meanwhile and answered from the addons */
  if (m) {
    cJSON_Delete(c);
    r->fresh = 1;
    r->cb(m, r->ud);
  } else if (cJSON_IsObject(c)) {
    meta_put(r->key, c);
    r->fresh = 1;
    r->cb(c, r->ud);
  } else
    cJSON_Delete(c);
  meta_go(r);
}
/* the addons that describe this id, in addon order (as the official core picks them), each asked in turn until one
   answers; Cinemeta last for an IMDb id when it is not among them */
void sb_meta(const char *type, const char *id, void (*cb)(cJSON *, void *), void *ud) {
  cJSON *m = sb_meta_cached(type, id);
  if (m) {
    cb(m, ud);
    return;
  }
  MetaReq *r = calloc(1, sizeof *r);
  copy_str(r->type, sizeof r->type, type);
  copy_str(r->id, sizeof r->id, id);
  snprintf(r->key, sizeof r->key, "%s_%s", type, id);
  r->cb = cb;
  r->ud = ud;
  cJSON *a = sb_addons();
  const cJSON *ad;
  int cine = 0;
  if (a)
    cJSON_ArrayForEach(ad, a) {
      if (r->nb >= META_BASES || !addon_serves(ad, "meta", type, id))
        continue;
      addon_base(ad, r->bases[r->nb], sizeof r->bases[r->nb]);
      if (!strcmp(r->bases[r->nb], CINEMETA))
        cine = 1;
      r->nb++;
    }
  if (sb_is_imdb(id) && !cine && r->nb < META_BASES && (!strcmp(type, "movie") || !strcmp(type, "series")))
    copy_str(r->bases[r->nb++], sizeof r->bases[0], CINEMETA);
  /* a disk copy under 12 h old shows first (read and parsed on the file thread: a series' copy is a tree of hundreds of
     episodes), then the addons are asked anyway so the next visit is current */
  char ck[128], cp[1200];
  snprintf(ck, sizeof ck, "meta:%s", r->key);
  if (cache_file(ck, 43200, cp, sizeof cp)) {
    net_file(cp, on_meta_disk, r);
    return;
  }
  meta_go(r);
}

/* ---- library ------------------------------------------------------------------------------- */
static cJSON *lib_arr(void) {
  cJSON *l = store_node("lib");
  if (!cJSON_IsObject(l)) {
    l = cJSON_CreateObject();
    store_set_node("lib", l);
  }
  return l;
}
cJSON *lib_all(void) {
  return lib_arr();
}
cJSON *lib_get(const char *id) {
  return cJSON_GetObjectItemCaseSensitive(lib_arr(), id);
}
int lib_has(const char *id) {
  cJSON *it = lib_get(id);
  return it && !js_bool(it, "removed", 1);
}
void lib_invalidate(void) {
  libVer++;
}
void lib_commit(void) {
  libVer++;
  store_set_node("lib", store_node("lib"));
}
unsigned lib_version(void) {
  return libVer;
}
static void push_item(cJSON *it) {
  if (acct_is_nuvio()) {
    nv_push_soon();
    return;
  } /* Nuvio takes whole lists: the next sync carries it */
  const char *ak = sb_auth_key();
  if (!ak)
    return;
  cJSON *o = cJSON_CreateObject();
  cJSON_AddStringToObject(o, "authKey", ak);
  cJSON_AddStringToObject(o, "collection", "libraryItem");
  cJSON *ch = cJSON_CreateArray();
  cJSON_AddItemToArray(ch, cJSON_Duplicate(it, 1));
  cJSON_AddItemToObject(o, "changes", ch);
  char *body = cJSON_PrintUnformatted(o);
  cJSON_Delete(o);
  net_post_json(STREMIO_API "/api/datastorePut", body, NULL, NULL);
  free(body);
}
static void lib_store(cJSON *it, int push) {
  char iso[40];
  now_iso(iso, sizeof iso);
  cJSON_DeleteItemFromObjectCaseSensitive(it, "_mtime");
  cJSON_AddStringToObject(it, "_mtime", iso);
  /* local-only mark (never sent): this save did not go to the account, so the account's copy may be the true one */
  cJSON_DeleteItemFromObjectCaseSensitive(it, "_unpushed");
  if (!push)
    cJSON_AddBoolToObject(it, "_unpushed", 1);
  libVer++;
  store_set_node("lib", store_node("lib"));
  if (push)
    push_item(it);
}
void lib_save(cJSON *it) {
  lib_store(it, 1);
}
static void set_str(cJSON *o, const char *k, const char *v) {
  cJSON_DeleteItemFromObjectCaseSensitive(o, k);
  cJSON_AddStringToObject(o, k, v ? v : "");
}
static void set_bool(cJSON *o, const char *k, int v) {
  cJSON_DeleteItemFromObjectCaseSensitive(o, k);
  cJSON_AddBoolToObject(o, k, v);
}
/* the year as the title's metadata gives it ("2019", "2019–2021"), when that metadata is at hand */
static void meta_year(const Item *it, char *out, size_t cap) {
  out[0] = 0;
  const cJSON *m = sb_meta_cached(it->type, it->id), *y = cJSON_GetObjectItemCaseSensitive(m, "year");
  if (cJSON_IsString(y) && y->valuestring)
    copy_str(out, cap, y->valuestring);
  else if (cJSON_IsNumber(y))
    snprintf(out, cap, "%d", (int)y->valuedouble);
}
cJSON *lib_new_item(const Item *it) {
  char iso[40];
  now_iso(iso, sizeof iso);
  cJSON *o = cJSON_CreateObject();
  cJSON_AddStringToObject(o, "_id", it->id);
  cJSON_AddStringToObject(o, "name", it->name);
  cJSON_AddStringToObject(o, "type", it->type);
  cJSON_AddStringToObject(o, "poster", it->poster);
  cJSON_AddStringToObject(o, "posterShape", "poster");
  cJSON_AddStringToObject(o, "background", it->background);
  cJSON_AddStringToObject(o, "logo", it->logo);
  cJSON_AddStringToObject(o, "year", "");
  cJSON_AddBoolToObject(o, "removed", 1);
  cJSON_AddBoolToObject(o, "temp", 1);
  cJSON_AddStringToObject(o, "_ctime", iso);
  cJSON_AddStringToObject(o, "_mtime", iso);
  cJSON *s = cJSON_CreateObject();
  cJSON_AddStringToObject(s, "lastWatched", iso);
  cJSON_AddNumberToObject(s, "timeWatched", 0);
  cJSON_AddNumberToObject(s, "timeOffset", 0);
  cJSON_AddNumberToObject(s, "overallTimeWatched", 0);
  cJSON_AddNumberToObject(s, "timesWatched", 0);
  cJSON_AddNumberToObject(s, "flaggedWatched", 0);
  cJSON_AddNumberToObject(s, "duration", 0);
  cJSON_AddStringToObject(s, "video_id", "");
  cJSON_AddStringToObject(s, "watched", "");
  cJSON_AddBoolToObject(s, "noNotif", 0);
  cJSON_AddItemToObject(o, "state", s);
  cJSON_AddItemToObject(lib_arr(), it->id, o);
  return o;
}
void lib_toggle(const Item *it) {
  cJSON *l = lib_get(it->id);
  const cJSON *rm = cJSON_GetObjectItemCaseSensitive(l, "removed");
  if (l && cJSON_IsFalse(rm)) {
    set_bool(l, "removed", 1);
    lib_save(l);
    return;
  } /* removing leaves temp as it was */
  if (!l)
    l = lib_new_item(it);
  set_bool(l, "removed", 0);
  set_bool(l, "temp", 0);
  /* what the title page knows wins over what the item had */
  char yr[32];
  meta_year(it, yr, sizeof yr);
  set_str(l, "name", it->name[0] ? it->name : js_str(l, "name", ""));
  set_str(l, "type", it->type[0] ? it->type : js_str(l, "type", ""));
  set_str(l, "poster", it->poster[0] ? it->poster : js_str(l, "poster", ""));
  set_str(l, "posterShape", "poster");
  set_str(l, "background", it->background[0] ? it->background : js_str(l, "background", ""));
  set_str(l, "logo", it->logo[0] ? it->logo : js_str(l, "logo", ""));
  set_str(l, "year", yr[0] ? yr : js_str(l, "year", ""));
  lib_save(l);
}
static void item_from_lib(Item *out, const cJSON *l) {
  memset(out, 0, sizeof *out);
  const cJSON *s = js_obj(l, "state");
  copy_str(out->id, sizeof out->id, js_str(l, "_id", ""));
  copy_str(out->type, sizeof out->type, js_str(l, "type", "movie"));
  copy_str(out->name, sizeof out->name, js_str(l, "name", ""));
  copy_str(out->poster, sizeof out->poster, js_str(l, "poster", ""));
  copy_str(out->background, sizeof out->background, js_str(l, "background", ""));
  copy_str(out->logo, sizeof out->logo, js_str(l, "logo", ""));
  const char *vid = js_str(s, "video_id", "");
  copy_str(out->videoId, sizeof out->videoId, *vid ? vid : out->id);
  double d = js_num(s, "duration", 0), t = js_num(s, "timeOffset", 0);
  out->progress = d > 0 ? (float)(t / d) : 0;
  out->left = d > 0 ? (float)((d - t) / 60000.0) : 0;
}
int cmp_cw(const void *a, const void *b) {
  const CwPick *x = a, *y = b;
  if (x->watched < y->watched)
    return 1;
  if (x->watched > y->watched)
    return -1;
  return strcmp(js_str(x->item, "_id", ""), js_str(y->item, "_id", ""));
}
int lib_id_is_anime(const char *type, const char *id) {
  if (type && !strcmp(type, "anime"))
    return 1;
  if (!id)
    return 0;
  if (!strncmp(id, "kitsu:", 6) || !strncmp(id, "anilist:", 8) || !strncmp(id, "mal:", 4) || !strncmp(id, "anidb:", 6))
    return 1;
  return !strncmp(id, "tt", 2) && app_anime_on() && anime_map_alid(id) > 0;
}
#define ANIME_LIBRARY_KINDS "animeLibraryCinemeta"
int lib_item_is_anime(const cJSON *it) {
  const char *type = js_str(it, "type", ""), *id = js_str(it, "_id", "");
  return lib_id_is_anime(type, id) || lib_id_is_anime(NULL, js_str(js_obj(it, "state"), "video_id", "")) ||
         meta_is_anime(it) || js_bool(store_node(ANIME_LIBRARY_KINDS), id, 0) ||
         meta_is_anime(sb_meta_cached(type, id));
}
/* Old library records often contain just an IMDb ID and artwork. Resolve their in-progress titles in the
   background and remember the classification on this device. */
static unsigned animeLibraryVer, animeProbeLibVer;
static Uint32 animeProbeAt;
static int animeProbeOffset, animeProbePending;
void lib_anime_changed(void) {
  animeLibraryVer++;
}
unsigned lib_anime_version(void) {
  return animeLibraryVer;
}
static int anime_probe_save(const char *id, const cJSON *meta) {
  if (!js_str(meta, "country", "")[0] || !js_arr(meta, "genres"))
    return 0;
  int anime = meta_is_anime(meta);
  cJSON *known = store_node(ANIME_LIBRARY_KINDS);
  if (!cJSON_IsObject(known))
    known = cJSON_CreateObject();
  cJSON_DeleteItemFromObjectCaseSensitive(known, id);
  cJSON_AddBoolToObject(known, id, anime);
  store_set_node(ANIME_LIBRARY_KINDS, known);
  if (anime) {
    animeLibraryVer++;
    if (getenv("SB_ROWLOG"))
      fprintf(stderr, "[anime] classified library title %s\n", id);
  }
  return 1;
}
static void anime_probe_cinemeta(int status, const unsigned char *body, size_t len, void *ud) {
  (void)len;
  char *id = ud;
  cJSON *answer = status == 200 ? net_json(body) : NULL;
  anime_probe_save(id, js_obj(answer, "meta"));
  net_json_free(answer);
  animeProbePending = 0;
  free(id);
}
void lib_anime_tick(void) {
  if (animeProbePending)
    return;
  Uint32 now = SDL_GetTicks();
  if (animeProbeLibVer != libVer) {
    animeProbeLibVer = libVer;
    animeProbeOffset = 0;
    animeProbeAt = now + 250;
  }
  if ((Sint32)(now - animeProbeAt) < 0)
    return;
  const cJSON *known = store_node(ANIME_LIBRARY_KINDS), *it;
  int i = 0;
  cJSON_ArrayForEach(it, lib_arr()) {
    if (i++ < animeProbeOffset)
      continue;
    const char *type = js_str(it, "type", ""), *id = js_str(it, "_id", "");
    const cJSON *state = js_obj(it, "state");
    double progress = js_num(state, "timeOffset", 0), duration = js_num(state, "duration", 0);
    if ((!sb_is_imdb(id) || id[2] == 0 || id[strspn(id + 2, "0123456789") + 2]) ||
        (strcmp(type, "movie") && strcmp(type, "series")) || (js_bool(it, "removed", 0) && !js_bool(it, "temp", 0)) ||
        progress <= 0 || (duration > 0 && progress > duration * 0.96) ||
        cJSON_IsBool(cJSON_GetObjectItemCaseSensitive(known, id)) ||
        lib_id_is_anime(NULL, js_str(state, "video_id", "")))
      continue;
    const cJSON *cached = sb_meta_cached(type, id);
    if (meta_is_anime(cached) && anime_probe_save(id, cached))
      continue;
    /* Account addons may list only one country for co-productions. Use Cinemeta to classify IMDb titles. */
    char *probe = strdup(id), url[160];
    if (!probe)
      break;
    snprintf(url, sizeof url, CINEMETA "/meta/%s/%s.json", type, id);
    animeProbePending = 1;
    animeProbeOffset = i;
    animeProbeAt = now + 250;
    net_get_timeout(url, 6000, anime_probe_cinemeta, probe);
    return;
  }
  animeProbeOffset = 0;
  animeProbeAt = now + 60000;
}
int lib_cw_items_k(ItemList *out, int kind) {
  const cJSON *lib = lib_arr(), *dismissed = store_node("cwDismissed");
  int base = kind & 7, noAnime = kind & LIB_CW_NO_ANIME;
  CwPick *picks = NULL;
  int n = 0, cap = 0;
  const cJSON *it;
  cJSON_ArrayForEach(it, lib) {
    const cJSON *s = js_obj(it, "state");
    const char *ty = js_str(it, "type", "");
    if (!strcmp(ty, "other") || (js_bool(it, "removed", 0) && !js_bool(it, "temp", 0)))
      continue;
    double to = js_num(s, "timeOffset", 0), d = js_num(s, "duration", 0);
    if (to <= 0)
      continue;
    if (d > 0 && to > d * 0.96)
      continue;
    if (!js_str(it, "name", "")[0])
      continue;
    double watched = tms(cJSON_GetObjectItemCaseSensitive(s, "lastWatched"));
    const cJSON *mark = cJSON_GetObjectItemCaseSensitive(dismissed, js_str(it, "_id", ""));
    if (mark) {
      const char *vid = js_str(s, "video_id", "");
      if (watched <= js_num(mark, "at", 0) ||
          (to == js_num(mark, "offset", 0) && !strcmp(vid, js_str(mark, "vid", ""))))
        continue;
    }
    int anime = (noAnime || base == LIB_CW_ANIME) && lib_item_is_anime(it);
    int want;
    if (base == LIB_CW_SERIES)
      want = !strcmp(ty, "series") && !(noAnime && anime);
    else if (base == LIB_CW_MOVIES)
      want = !strcmp(ty, "movie") && !(noAnime && anime);
    else if (base == LIB_CW_ANIME)
      want = anime;
    else
      want = !(noAnime && anime);
    if (!want)
      continue;
    if (n == cap) {
      int ncap = cap ? cap * 2 : 32;
      CwPick *grow = realloc(picks, sizeof *picks * (size_t)ncap);
      if (!grow)
        break; /* out of memory: the ones found so far */
      picks = grow;
      cap = ncap;
    }
    /* actual last watch time only, as Stremio Web orders it; _mtime moves on any edit or sync, so it is no fallback
       (a title with no lastWatched sorts last) */
    picks[n++] = (CwPick){ it, watched };
  }
  if (n)
    qsort(picks, n, sizeof *picks, cmp_cw);
  out->items = calloc(n ? n : 1, sizeof(Item));
  if (!out->items)
    n = 0;
  out->n = n;
  out->total = n;
  for (int i = 0; i < n; i++) {
    item_from_lib(&out->items[i], picks[i].item);
    out->items[i].cw = 1;
    out->items[i].anime = base == LIB_CW_ANIME;
  }
  free(picks);
  return n;
}
int lib_cw_items(ItemList *out) {
  return lib_cw_items_k(out, LIB_CW_ALL);
}
/* Dismissal stays with the profile on this device. Account sync can update the resume position independently. */
int lib_cw_remove(const char *id) {
  const cJSON *state = js_obj(lib_get(id), "state");
  if (!state)
    return 0;
  cJSON *dismissed = store_node("cwDismissed");
  if (!cJSON_IsObject(dismissed)) {
    dismissed = cJSON_CreateObject();
    if (!dismissed)
      return 0;
    store_set_node("cwDismissed", dismissed);
  }
  double now = (double)time(NULL) * 1000;
  double watched = tms(cJSON_GetObjectItemCaseSensitive(state, "lastWatched"));
  cJSON *mark = cJSON_CreateObject();
  if (!mark)
    return 0;
  int saved =
      cJSON_AddNumberToObject(mark, "at", watched > now ? watched : now) &&
      cJSON_AddNumberToObject(mark, "offset", js_num(state, "timeOffset", 0)) &&
      cJSON_AddStringToObject(mark, "vid", js_str(state, "video_id", "")) &&
      (cJSON_GetObjectItemCaseSensitive(dismissed, id) ? cJSON_ReplaceItemInObjectCaseSensitive(dismissed, id, mark)
                                                       : cJSON_AddItemToObject(dismissed, id, mark));
  if (!saved) {
    cJSON_Delete(mark);
    return 0;
  }
  store_set_node("cwDismissed", dismissed);
  lib_invalidate();
  return 1;
}
int lib_watch_again_items(ItemList *out, int noAnime, int max) {
  *out = (ItemList){ 0 };
  const cJSON *lib = lib_arr(), *it;
  int count = cJSON_GetArraySize(lib);
  if (count <= 0 || max <= 0)
    return 0;
  struct WatchPick {
    const cJSON *item;
    double watched;
  } *picks = calloc((size_t)max, sizeof *picks);
  if (!picks)
    return 0;
  int n = 0;
  double cutoff = ((double)time(NULL) - 60.0 * 24 * 60 * 60) * 1000;
  cJSON_ArrayForEach(it, lib) {
    const char *type = js_str(it, "type", "");
    const char *id = js_str(it, "_id", "");
    if (strcmp(type, "movie") || !id[0] || !js_str(it, "name", "")[0] || (noAnime && lib_item_is_anime(it)) ||
        !lib_movie_watched(it))
      continue;
    const cJSON *s = js_obj(it, "state");
    double watched = tms(cJSON_GetObjectItemCaseSensitive(s, "lastWatched"));
    if (watched <= 0 || watched >= cutoff || (n == max && watched <= picks[n - 1].watched))
      continue;
    int at = n < max ? n++ : n - 1;
    while (at > 0 && watched > picks[at - 1].watched) {
      picks[at] = picks[at - 1];
      at--;
    }
    picks[at] = (struct WatchPick){ it, watched };
  }
  if (n > 0 && (out->items = calloc((size_t)n, sizeof *out->items))) {
    out->n = out->total = n;
    for (int i = 0; i < n; i++) {
      Item *item = &out->items[i];
      item_from_lib(item, picks[i].item);
      copy_str(item->videoId, sizeof item->videoId, item->id);
      item->progress = item->left = 0;
    }
  }
  free(picks);
  return out->n;
}
int lib_cw_info(const Item *it, CwInfo *out) {
  cJSON *l = lib_get(it->id);
  const cJSON *s = js_obj(l, "state");
  if (!s)
    return 0;
  double to = js_num(s, "timeOffset", 0), d = js_num(s, "duration", 0);
  if (!(to > 0) || !(d > 0) || to > d * 0.96)
    return 0;
  const char *vid = js_str(s, "video_id", "");
  if (!strcmp(it->type, "series") && !*vid)
    return 0;
  copy_str(out->vid, sizeof out->vid, *vid ? vid : it->id);
  out->pct = (float)(to / d);
  out->leftMin = (float)((d - to) / 60000.0);
  return 1;
}
static char progId[64];
static Uint32 progPushT;
void lib_set_progress(const char *id, const Item *it, const char *vid, double to, double dur, int force) {
  cJSON *l = lib_get(id);
  if (!l)
    l = lib_new_item(it);
  cJSON *s = cJSON_GetObjectItemCaseSensitive(l, "state");
  if (!s) {
    s = cJSON_CreateObject();
    cJSON_AddItemToObject(l, "state", s);
  }
  if (it && !strcmp(it->id, id)) { /* its pictures and name from the title playing now: art kept wrong once (a title
                                      cast over another) is put right */
    const char *k[4] = { "name", "poster", "background", "logo" },
               *v[4] = { it->name, it->poster, it->background, it->logo };
    for (int i = 0; i < 4; i++)
      if (v[i][0] && strcmp(js_str(l, k[i], ""), v[i])) {
        cJSON_DeleteItemFromObjectCaseSensitive(l, k[i]);
        cJSON_AddStringToObject(l, k[i], v[i]);
      }
  }
  char iso[40];
  now_iso(iso, sizeof iso);
  cJSON_DeleteItemFromObjectCaseSensitive(s, "timeOffset");
  cJSON_AddNumberToObject(s, "timeOffset", to);
  cJSON_DeleteItemFromObjectCaseSensitive(s, "duration");
  cJSON_AddNumberToObject(s, "duration", dur);
  cJSON_DeleteItemFromObjectCaseSensitive(s, "video_id");
  cJSON_AddStringToObject(s, "video_id", vid ? vid : "");
  cJSON_DeleteItemFromObjectCaseSensitive(s, "lastWatched");
  cJSON_AddStringToObject(s, "lastWatched", iso);
  cJSON *dismissed = store_node("cwDismissed");
  if (to > 0 && cJSON_GetObjectItemCaseSensitive(dismissed, id)) {
    cJSON_DeleteItemFromObjectCaseSensitive(dismissed, id);
    store_set_node("cwDismissed", dismissed);
  }
  /* kept here every time; sent to the account at most once a minute, and at a pause, the close and the end
     (the sync picks up anything that did not go) */
  int push = force || strcmp(progId, id) || SDL_GetTicks() - progPushT >= 60000;
  if (push) {
    copy_str(progId, sizeof progId, id);
    progPushT = SDL_GetTicks();
  }
  lib_store(l, push);
}
/* the record's lastWatched made fresh and nothing else (a save in an episode's end zone, after the pointer has moved
   on: the position must not move it back). Sent on the same rules as a progress save */
void lib_touch_last_watched(const char *id, int force) {
  cJSON *l = lib_get(id);
  cJSON *s = l ? cJSON_GetObjectItemCaseSensitive(l, "state") : NULL;
  if (!s)
    return;
  char iso[40];
  now_iso(iso, sizeof iso);
  cJSON_DeleteItemFromObjectCaseSensitive(s, "lastWatched");
  cJSON_AddStringToObject(s, "lastWatched", iso);
  int push = force || strcmp(progId, id) || SDL_GetTicks() - progPushT >= 60000;
  if (push) {
    copy_str(progId, sizeof progId, id);
    progPushT = SDL_GetTicks();
  }
  lib_store(l, push);
}

/* the watched bitfield (stremio-core's format): "<anchor video id>:<anchor index+1>:<base64(zlib(bits))>" */
static int cmp_vid(const void *a, const void *b) {
  const double *x = a, *y = b;
  if (x[0] != y[0])
    return x[0] < y[0] ? -1 : 1;
  if (x[1] != y[1])
    return x[1] < y[1] ? -1 : 1;
  return x[2] < y[2] ? -1 : x[2] > y[2] ? 1 : 0;
}
static int ordered_ids(const cJSON *videos, char ids[][80],
                       int max) { /* (season, episode) order, those without both first, stable */
  int n = 0;
  const cJSON *v;
  double keys[1024][3];
  const cJSON *ptr[1024];
  cJSON_ArrayForEach(v, videos) {
    if (n >= max || n >= 1024)
      break;
    const cJSON *s = cJSON_GetObjectItemCaseSensitive(v, "season"), *e = cJSON_GetObjectItemCaseSensitive(v, "episode");
    int both = cJSON_IsNumber(s) && cJSON_IsNumber(e);
    keys[n][0] = both ? s->valuedouble : -1e18;
    keys[n][1] = both ? e->valuedouble : -1e18;
    keys[n][2] = n;
    ptr[n] = v;
    n++;
  }
  int idx[1024];
  for (int i = 0; i < n; i++)
    idx[i] = i;
  /* sort indices by keys */
  double tmp[1024][3];
  for (int i = 0; i < n; i++) {
    tmp[i][0] = keys[i][0];
    tmp[i][1] = keys[i][1];
    tmp[i][2] = keys[i][2];
  }
  qsort(tmp, n, sizeof tmp[0], cmp_vid);
  for (int i = 0; i < n; i++)
    copy_str(ids[i], 80, js_str(ptr[(int)tmp[i][2]], "id", ""));
  (void)idx;
  return n;
}
static int b64dec(const char *s, unsigned char *out, int cap) {
  static const char *A = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  int val = 0, bits = -8, o = 0;
  for (; *s && *s != '='; s++) {
    const char *p = strchr(A, *s);
    if (!p)
      continue;
    val = (val << 6) | (int)(p - A);
    bits += 6;
    if (bits >= 0) {
      if (o < cap)
        out[o++] = (unsigned char)((val >> bits) & 255);
      bits -= 8;
    }
  }
  return o;
}
static void b64enc(const unsigned char *in, int n, char *out) {
  static const char *A = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  int o = 0;
  for (int i = 0; i < n; i += 3) {
    unsigned v = (in[i] << 16) | (i + 1 < n ? in[i + 1] << 8 : 0) | (i + 2 < n ? in[i + 2] : 0);
    out[o++] = A[(v >> 18) & 63];
    out[o++] = A[(v >> 12) & 63];
    out[o++] = i + 1 < n ? A[(v >> 6) & 63] : '=';
    out[o++] = i + 2 < n ? A[v & 63] : '=';
  }
  out[o] = 0;
}
void lib_ep_watched_map(const cJSON *lit, const cJSON *videos, int *flags) {
  int n = cJSON_GetArraySize(videos);
  for (int i = 0; i < n; i++)
    flags[i] = 0;
  const cJSON *s = js_obj(lit, "state");
  const char *str = js_str(s, "watched", "");
  static char ids[1024][80];
  int nid = ordered_ids(videos, ids, 1024);
  if (*str && nid) {
    char buf[4096];
    copy_str(buf, sizeof buf, str);
    char *last = strrchr(buf, ':');
    if (last) {
      *last = 0;
      char *b64 = last + 1;
      char *c2 = strrchr(buf, ':');
      if (c2) {
        *c2 = 0;
        int alen = atoi(c2 + 1);
        const char *anchor = buf;
        unsigned char comp[4096];
        int cn = b64dec(b64, comp, sizeof comp);
        unsigned char bytes[4096];
        uLongf bn = sizeof bytes;
        if (cn > 0 && uncompress(bytes, &bn, comp, cn) == Z_OK) {
          int ai = -1;
          for (int i = 0; i < nid; i++)
            if (!strcmp(ids[i], anchor)) {
              ai = i;
              break;
            }
          if (ai >= 0) {
            int off = alen - ai - 1;
            static int w[1024];
            for (int i = 0; i < nid; i++) {
              int p = i + off;
              w[i] = p >= 0 && p < nid && (p >> 3) < (int)bn && ((bytes[p >> 3] >> (p & 7)) & 1);
            }
            /* map back from ordered ids to the videos' order */
            int k = 0;
            const cJSON *v;
            cJSON_ArrayForEach(v, videos) {
              const char *id = js_str(v, "id", "");
              for (int i = 0; i < nid; i++)
                if (w[i] && !strcmp(ids[i], id)) {
                  flags[k] = 1;
                  break;
                }
              k++;
            }
          }
        }
      }
    }
  }
  {
    const cJSON *ne = js_arr(s, "nvEps");
    if (ne && cJSON_GetArraySize(ne)) {
      int k = 0;
      const cJSON *v;
      cJSON_ArrayForEach(v, videos) {
        const cJSON *se = cJSON_GetObjectItemCaseSensitive(v, "season"),
                    *ep = cJSON_GetObjectItemCaseSensitive(v, "episode");
        if (cJSON_IsNumber(se) && cJSON_IsNumber(ep)) {
          char key[24];
          snprintf(key, sizeof key, "%d:%d", (int)se->valuedouble, (int)ep->valuedouble);
          const cJSON *e;
          cJSON_ArrayForEach(e, ne)
            if (cJSON_IsString(e) && !strcmp(e->valuestring, key))
              flags[k] = 1;
        }
        k++;
      }
    }
  }
  const cJSON *we = js_arr(s, "watchedEpisodes");
  if (we) {
    int k = 0;
    const cJSON *v;
    cJSON_ArrayForEach(v, videos) {
      const cJSON *e;
      cJSON_ArrayForEach(e, we)
        if (cJSON_IsString(e) && !strcmp(e->valuestring, js_str(v, "id", "")))
          flags[k] = 1;
      k++;
    }
  }
}
static void ep_encode(cJSON *s, const cJSON *videos, const int *flags) {
  static char ids[1024][80];
  int nid = ordered_ids(videos, ids, 1024);
  unsigned char bytes[128] = { 0 };
  int last = -1;
  for (int i = 0; i < nid; i++) {
    int k = 0;
    const cJSON *v;
    int on = 0;
    cJSON_ArrayForEach(v, videos) {
      if (!strcmp(js_str(v, "id", ""), ids[i]))
        on = flags[k];
      k++;
    }
    if (on) {
      bytes[i >> 3] |= 1 << (i & 7);
      last = i;
    }
  }
  if (last < 0)
    last = 0;
  int nb = (nid + 7) / 8;
  unsigned char comp[256];
  uLongf cn = sizeof comp;
  compress(comp, &cn, bytes, nb);
  char b64[400];
  b64enc(comp, (int)cn, b64);
  char out[512];
  snprintf(out, sizeof out, "%s:%d:%s", nid ? ids[last] : "undefined", last + 1, b64);
  cJSON_DeleteItemFromObjectCaseSensitive(s, "watched");
  cJSON_AddStringToObject(s, "watched", out);
  cJSON_DeleteItemFromObjectCaseSensitive(s, "watchedEpisodes");
}
/* the videos' indices in (season, episode) order (ordered_ids' order, as indices into the array) */
static int ordered_idx(const cJSON *videos, int *out, int max) {
  static double tmp[1024][3];
  int n = 0;
  const cJSON *v;
  cJSON_ArrayForEach(v, videos) {
    if (n >= max || n >= 1024)
      break;
    const cJSON *se = cJSON_GetObjectItemCaseSensitive(v, "season"),
                *ep = cJSON_GetObjectItemCaseSensitive(v, "episode");
    int both = cJSON_IsNumber(se) && cJSON_IsNumber(ep);
    tmp[n][0] = both ? se->valuedouble : -1e18;
    tmp[n][1] = both ? ep->valuedouble : -1e18;
    tmp[n][2] = n;
    n++;
  }
  qsort(tmp, n, sizeof tmp[0], cmp_vid);
  for (int i = 0; i < n; i++)
    out[i] = (int)tmp[i][2];
  return n;
}
/* aired as lib_series_watched counts it: a season above 0 and a release date that is not in the future */
static int video_aired(const cJSON *v, double nowMs) {
  const cJSON *se = cJSON_GetObjectItemCaseSensitive(v, "season");
  if (!cJSON_IsNumber(se) || se->valuedouble <= 0)
    return 0;
  const char *rel = js_str(v, "released", js_str(v, "firstAired", NULL));
  if (!rel)
    return 0;
  cJSON tmp = { 0 };
  tmp.type = cJSON_String;
  tmp.valuestring = (char *)rel;
  double r = tms(&tmp);
  return r && r <= nowMs;
}
/* Stremio's advance_to_video: with the current episode watched, the pointer moves to the next aired episode that is
   not watched, at offset 1, so the series stays in Continue Watching as up next. The duration is left as it was
   (the previous episode's: In progress needs it above 0). flags: per video, as lib_ep_watched_map. 1 when moved */
int lib_advance_pointer(cJSON *lit, const cJSON *videos, const int *flags) {
  cJSON *s = cJSON_GetObjectItemCaseSensitive(lit, "state");
  if (!s || !videos)
    return 0;
  int nv = cJSON_GetArraySize(videos);
  if (nv <= 0 || nv > 1024)
    return 0;
  static int ord[1024];
  int n = ordered_idx(videos, ord, 1024);
  char cur[80];
  copy_str(cur, sizeof cur, js_str(s, "video_id", ""));
  int at = -1;
  for (int i = 0; i < n && at < 0; i++)
    if (!strcmp(js_str(cJSON_GetArrayItem(videos, ord[i]), "id", ""), cur))
      at = i;
  if (at < 0)
    return 0;
  double nowMs = (double)time(NULL) * 1000;
  for (int i = at + 1; i < n; i++) {
    const cJSON *v = cJSON_GetArrayItem(videos, ord[i]);
    if (flags[ord[i]] || !video_aired(v, nowMs))
      continue;
    const char *id = js_str(v, "id", "");
    if (!id[0])
      continue;
    char nid[80];
    copy_str(nid, sizeof nid, id);
    cJSON_DeleteItemFromObjectCaseSensitive(s, "video_id");
    cJSON_AddStringToObject(s, "video_id", nid);
    cJSON_DeleteItemFromObjectCaseSensitive(s, "timeOffset");
    cJSON_AddNumberToObject(s, "timeOffset", 1);
    return 1;
  }
  return 0;
}
int lib_ep_is_watched(const cJSON *lit, const cJSON *videos, const char *vid) {
  int nv = cJSON_GetArraySize(videos);
  if (nv <= 0 || !vid || !vid[0])
    return 0;
  int *flags = calloc(nv, sizeof *flags);
  if (!flags)
    return 0;
  lib_ep_watched_map(lit, videos, flags);
  int k = 0, on = 0;
  const cJSON *v;
  cJSON_ArrayForEach(v, videos) {
    if (!strcmp(js_str(v, "id", ""), vid)) {
      on = flags[k];
      break;
    }
    k++;
  }
  free(flags);
  return on;
}
void lib_set_eps_watched(cJSON *lit, const cJSON *videos, const char **epIds, int n, int on) {
  int nv = cJSON_GetArraySize(videos);
  int *flags = calloc(nv ? nv : 1, sizeof *flags);
  if (!flags)
    return;
  lib_ep_watched_map(lit, videos, flags);
  int k = 0;
  const cJSON *v;
  cJSON_ArrayForEach(v, videos) {
    const char *id = js_str(v, "id", "");
    for (int i = 0; i < n; i++)
      if (!strcmp(epIds[i], id))
        flags[k] = on;
    k++;
  }
  cJSON *s = cJSON_GetObjectItemCaseSensitive(lit, "state");
  ep_encode(s, videos, flags);
  if (acct_is_nuvio()) {
    cJSON *ne = cJSON_GetObjectItemCaseSensitive(s, "nvEps");
    if (!cJSON_IsArray(ne)) {
      cJSON_DeleteItemFromObjectCaseSensitive(s, "nvEps");
      ne = cJSON_AddArrayToObject(s, "nvEps");
    }
    while (cJSON_GetArraySize(ne))
      cJSON_DeleteItemFromArray(ne, 0); /* the whole list again from the flags: Nuvio's watched rows come from it */
    int k2 = 0;
    const cJSON *v2;
    cJSON_ArrayForEach(v2, videos) {
      const cJSON *se = cJSON_GetObjectItemCaseSensitive(v2, "season"),
                  *ep = cJSON_GetObjectItemCaseSensitive(v2, "episode");
      if (flags[k2] && cJSON_IsNumber(se) && cJSON_IsNumber(ep) && se->valuedouble > 0) {
        char key[24];
        snprintf(key, sizeof key, "%d:%d", (int)se->valuedouble, (int)ep->valuedouble);
        cJSON_AddItemToArray(ne, cJSON_CreateString(key));
      }
      k2++;
    }
  }
  if (on) {
    char iso[40];
    now_iso(iso, sizeof iso);
    cJSON_DeleteItemFromObjectCaseSensitive(s, "lastWatched");
    cJSON_AddStringToObject(s, "lastWatched", iso);
    int hit = 0;
    const char *cur = js_str(s, "video_id", "");
    for (int i = 0; i < n; i++)
      if (!strcmp(epIds[i], cur))
        hit = 1;
    /* the pointer's own episode marked: on to the next aired, unwatched one (up next), else the offset is cleared.
       A mark of any other episode, or an unmark, moves nothing */
    if (hit && !lib_advance_pointer(lit, videos, flags)) {
      cJSON_DeleteItemFromObjectCaseSensitive(s, "timeOffset");
      cJSON_AddNumberToObject(s, "timeOffset", 0);
    }
  }
  free(flags);
  lib_save(lit);
}
void lib_set_movie_watched(cJSON *lit, int on) {
  cJSON *s = cJSON_GetObjectItemCaseSensitive(lit, "state");
  if (!s)
    return;
  if (on) {
    double tw = js_num(s, "timesWatched", 0) + 1;
    char iso[40];
    now_iso(iso, sizeof iso);
    cJSON_DeleteItemFromObjectCaseSensitive(s, "timesWatched");
    cJSON_AddNumberToObject(s, "timesWatched", tw);
    cJSON_DeleteItemFromObjectCaseSensitive(s, "lastWatched");
    cJSON_AddStringToObject(s, "lastWatched", iso);
    cJSON_DeleteItemFromObjectCaseSensitive(s, "timeOffset");
    cJSON_AddNumberToObject(s, "timeOffset", 0);
  } else {
    cJSON_DeleteItemFromObjectCaseSensitive(s, "timesWatched");
    cJSON_AddNumberToObject(s, "timesWatched", 0);
    cJSON_DeleteItemFromObjectCaseSensitive(s, "flaggedWatched");
    cJSON_AddNumberToObject(s, "flaggedWatched", 0);
  }
  cJSON_DeleteItemFromObjectCaseSensitive(s, "watchedEpisodes");
  lib_save(lit);
}
int lib_movie_watched(const cJSON *l) {
  const cJSON *s = js_obj(l, "state");
  if (!s)
    return 0;
  if (js_num(s, "timesWatched", 0) > 0)
    return 1;
  const cJSON *we = js_arr(s, "watchedEpisodes"), *e;
  const char *id = js_str(l, "_id", "");
  if (we)
    cJSON_ArrayForEach(e, we)
      if (cJSON_IsString(e) && !strcmp(e->valuestring, id))
        return 1;
  return 0;
}
int lib_series_watched(const cJSON *l, const cJSON *videos) {
  const cJSON *s = js_obj(l, "state");
  if (!s || (!js_str(s, "watched", "")[0] && !js_arr(s, "watchedEpisodes") && !cJSON_GetArraySize(js_arr(s, "nvEps"))))
    return 0;
  if (!videos || !cJSON_GetArraySize(videos))
    return 0;
  int nv = cJSON_GetArraySize(videos);
  int *flags = calloc(nv ? nv : 1, sizeof *flags);
  if (!flags)
    return 0;
  lib_ep_watched_map(l, videos, flags);
  int k = 0, n = 0;
  const cJSON *v;
  time_t now = time(NULL);
  cJSON_ArrayForEach(v, videos) {
    const cJSON *se = cJSON_GetObjectItemCaseSensitive(v, "season");
    if (!cJSON_IsNumber(se) || se->valuedouble == 0) {
      k++;
      continue;
    }
    const char *rel = js_str(v, "released", js_str(v, "firstAired", NULL));
    double r = 0;
    if (rel) {
      cJSON tmp = { 0 };
      tmp.type = cJSON_String;
      tmp.valuestring = (char *)rel;
      r = tms(&tmp);
    }
    if (!r || r > (double)now * 1000) {
      k++;
      continue;
    }
    n++;
    if (!flags[k]) {
      free(flags);
      return 0;
    }
    k++;
  }
  free(flags);
  return n > 0;
}
/* the badge is asked for every card in every frame and a series' answer decodes its bitfield against every episode:
   it is kept per title until the library or the metadata cache moves (a series: also each minute, it counts only
   the episodes aired by now). A hit touches the metadata as the lookup did, so the titles on screen stay cached. */
typedef struct {
  char id[64];
  unsigned char series, on;
  unsigned lv, mv;
  long mn;
  int slot;
} WMemo;
static WMemo wMemo[256];
int lib_item_watched(const Item *it) {
  int series = !strcmp(it->type, "series");
  long mn = series ? (long)(time(NULL) / 60) : 0;
  unsigned h = 2166136261u;
  for (const char *p = it->id; *p; p++)
    h = (h ^ (unsigned char)*p) * 16777619u;
  WMemo *w = NULL;
  for (int k = 0; k < 8; k++) {
    WMemo *e = &wMemo[(h + k) & 255];
    if (!e->id[0] || (!strcmp(e->id, it->id) && e->series == series)) {
      w = e;
      break;
    }
  }
  if (!w)
    w = &wMemo[h & 255];
  if (w->id[0] && w->lv == libVer && w->mv == metaVer && w->mn == mn && !strcmp(w->id, it->id) && w->series == series) {
    if (w->slot >= 0)
      metaMem[w->slot].use = ++metaUse;
    return w->on;
  }
  cJSON *l = lib_get(it->id);
  int on = 0, slot = -1;
  if (l) {
    if (series) {
      slot = meta_slot("series", it->id);
      on = lib_series_watched(l, js_arr(slot >= 0 ? metaMem[slot].meta : NULL, "videos"));
    } else
      on = lib_movie_watched(l);
  }
  copy_str(w->id, sizeof w->id, it->id);
  w->series = (unsigned char)series;
  w->on = (unsigned char)on;
  w->lv = libVer;
  w->mv = metaVer;
  w->mn = mn;
  w->slot = slot;
  return on;
}
int lib_is_marked_watched(const Item *it) {
  cJSON *l = lib_get(it->id);
  if (!l)
    return 0;
  if (!strcmp(it->type, "series") && strchr(it->videoId, ':')) {
    cJSON *m = sb_meta_cached("series", it->id);
    const cJSON *videos = js_arr(m, "videos");
    if (!videos)
      return 0;
    int nv = cJSON_GetArraySize(videos);
    int *flags = calloc(nv ? nv : 1, sizeof *flags);
    if (!flags)
      return 0;
    lib_ep_watched_map(l, videos, flags);
    int k = 0;
    const cJSON *v;
    cJSON_ArrayForEach(v, videos) {
      if (!strcmp(js_str(v, "id", ""), it->videoId)) {
        int on = flags[k];
        free(flags);
        return on;
      }
      k++;
    }
    free(flags);
    return 0;
  }
  return lib_movie_watched(l);
}
void lib_toggle_watched(const Item *it, const cJSON *videos) {
  cJSON *l = lib_get(it->id);
  if (!l)
    l = lib_new_item(it);
  int on = !lib_is_marked_watched(it);
  if (!strcmp(it->type, "series") && strchr(it->videoId, ':')) {
    const char *ids[1] = { it->videoId };
    if (videos)
      lib_set_eps_watched(l, videos, ids, 1, on);
  } else
    lib_set_movie_watched(l, on);
}

/* the series' episode list from the memory or the disk copy of its metadata (any age); *own = what to free */
static const cJSON *videos_cached(const char *id, cJSON **own) {
  *own = NULL;
  cJSON *m = sb_meta_cached("series", id);
  if (m)
    return js_arr(m, "videos");
  char ck[128];
  snprintf(ck, sizeof ck, "meta:series_%s", id);
  size_t cl;
  unsigned char *t = cache_read(ck, 0, &cl);
  if (!t)
    return NULL;
  *own = cJSON_Parse((const char *)t);
  free(t);
  const cJSON *mo = js_obj(*own, "meta");
  return js_arr(mo ? mo : *own, "videos");
}
/* one-time fixes for items older builds wrote: the private watched list goes into the shared bitfield, and
   removed:false + temp:true (which every app shows in the Library) becomes the official removed:true + temp:true */
static int lib_migrate_legacy(void) {
  cJSON *lib = lib_arr(), *it;
  int ch = 0;
  cJSON_ArrayForEach(it, lib) {
    cJSON *s = cJSON_GetObjectItemCaseSensitive(it, "state");
    if (cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(it, "removed")) &&
        cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(it, "temp"))) {
      set_bool(it, "removed", 1);
      lib_save(it);
      ch = 1;
    }
    const cJSON *we = js_arr(s, "watchedEpisodes");
    if (!we || !cJSON_GetArraySize(we))
      continue;
    const char *id = js_str(it, "_id", "");
    if (!strcmp(js_str(it, "type", ""), "series")) {
      cJSON *own;
      const cJSON *vids = videos_cached(id, &own);
      int n = cJSON_GetArraySize(vids);
      if (!vids || !n) {
        cJSON_Delete(own);
        continue;
      }
      int *flags = calloc(n ? n : 1, sizeof *flags);
      if (!flags) {
        cJSON_Delete(own);
        continue;
      }
      lib_ep_watched_map(it, vids, flags);
      ep_encode(s, vids, flags);
      free(flags);
      cJSON_Delete(own);
    } else {
      int mine = 0;
      const cJSON *e;
      cJSON_ArrayForEach(e, we)
        if (cJSON_IsString(e) && !strcmp(e->valuestring, id))
          mine = 1;
      if (mine && !(js_num(s, "timesWatched", 0) > 0)) {
        cJSON_DeleteItemFromObjectCaseSensitive(s, "timesWatched");
        cJSON_AddNumberToObject(s, "timesWatched", 1);
      }
    }
    cJSON_DeleteItemFromObjectCaseSensitive(s, "watchedEpisodes");
    lib_save(it);
    ch = 1;
  }
  return ch;
}
unsigned sb_lib_sync_age(void) {
  if (acct_is_nuvio())
    return nv_lib_sync_age();
  return libSyncT ? SDL_GetTicks() - libSyncT : 0xffffffffu;
}

/* two-way sync with the account, newest _mtime wins, except that progress saved here and never sent does not win:
   a local copy newer than the account's is the account's to replace when it is only such progress (the _unpushed
   mark), or on the first pull after the 3.0.35 update (syncFix35), which repairs libraries already diverged. A copy
   saved in the last two minutes is left alone: it is being played, or its push is on the way */
static int account_wins(const cJSON *loc, double rm) {
  double lm = tms(cJSON_GetObjectItemCaseSensitive(loc, "_mtime"));
  if (lm <= rm || (double)time(NULL) * 1000 - lm < 120000)
    return 0;
  return js_bool(loc, "_unpushed", 0) || !strcmp(store_get("syncFix35", ""), "");
}
/* "<anchor>:<count>:<b64(zlib(bits))>" taken apart: the anchor id, its index + 1, the bits */
static int wbits_parse(const char *str, char *anchor, size_t acap, int *alen, unsigned char *bytes, int *bn) {
  char buf[4096];
  copy_str(buf, sizeof buf, str);
  char *last = strrchr(buf, ':');
  if (!last)
    return 0;
  *last = 0;
  char *c2 = strrchr(buf, ':');
  if (!c2)
    return 0;
  *c2 = 0;
  unsigned char comp[4096];
  int cn = b64dec(last + 1, comp, sizeof comp);
  uLongf n = 4096;
  if (cn <= 0 || uncompress(bytes, &n, comp, cn) != Z_OK)
    return 0;
  copy_str(anchor, acap, buf);
  *alen = atoi(c2 + 1);
  *bn = (int)n;
  return 1;
}
/* both bitfields on one anchor and count: the bit arrays OR straight into out */
static int wbits_or(const char *a, const char *b, char *out, size_t cap) {
  char an1[80], an2[80];
  int l1, l2, n1, n2;
  static unsigned char b1[4096], b2[4096];
  if (!wbits_parse(a, an1, sizeof an1, &l1, b1, &n1) || !wbits_parse(b, an2, sizeof an2, &l2, b2, &n2) ||
      strcmp(an1, an2) || l1 != l2)
    return 0;
  int n = n1 > n2 ? n1 : n2;
  for (int i = 0; i < n; i++)
    b1[i] = (i < n1 ? b1[i] : 0) | (i < n2 ? b2[i] : 0);
  unsigned char comp[4096];
  uLongf cn = sizeof comp;
  char b64[6000];
  if (compress(comp, &cn, b1, n) != Z_OK || cn > 3000)
    return 0;
  b64enc(comp, (int)cn, b64);
  snprintf(out, cap, "%s:%d:%s", an1, l1, b64);
  return 1;
}
/* The pull replaces a local item with the account's copy wholesale. One narrow guard: the account copy has no
   resume offset while the local one has progress saved later (the 95% mark pushed a cleared offset, the real
   position stayed local and unsent). The local progress fields carry over into the incoming copy and the watched
   bitfields are united, and the result is stamped as new and not "unpushed" so the next sync sends it to the account.
   Nothing else about the merge changes (account_wins, _unpushed, _mtime and the push selection are as they were) */
static void pull_guard(const cJSON *loc, cJSON *inc) {
  const cJSON *ls = js_obj(loc, "state");
  cJSON *is = cJSON_GetObjectItemCaseSensitive(inc, "state");
  if (!ls || !is || js_num(is, "timeOffset", 0) != 0 || js_num(ls, "timeOffset", 0) <= 0 ||
      tms(cJSON_GetObjectItemCaseSensitive(ls, "lastWatched")) <=
          tms(cJSON_GetObjectItemCaseSensitive(is, "lastWatched")))
    return;
  /* the watched bitfields first (from the incoming copy's own state, before the progress fields move) */
  const char *lw = js_str(ls, "watched", ""), *iw = js_str(is, "watched", "");
  if (lw[0] && strcmp(lw, iw)) {
    char merged[6200];
    int ok = 0;
    if (!iw[0]) {
      copy_str(merged, sizeof merged, lw);
      ok = 1;
    } else if (wbits_or(lw, iw, merged, sizeof merged))
      ok = 1;
    else if (!strcmp(js_str(inc, "type", ""), "series")) {
      /* different anchors or counts: united through the episodes' flags and re-encoded */
      cJSON *own = NULL;
      const cJSON *vids = videos_cached(js_str(inc, "_id", ""), &own);
      int nv = cJSON_GetArraySize(vids);
      int *f1 = nv > 0 ? calloc(nv, sizeof *f1) : NULL, *f2 = nv > 0 ? calloc(nv, sizeof *f2) : NULL;
      if (f1 && f2) {
        lib_ep_watched_map(loc, vids, f1);
        lib_ep_watched_map(inc, vids, f2);
        for (int i = 0; i < nv; i++)
          f2[i] |= f1[i];
        ep_encode(is, vids, f2);
        iw = NULL; /* the encoded value is in place */
      }
      free(f1);
      free(f2);
      cJSON_Delete(own);
      /* videos not at hand: the local bitfield stands in (it belongs to the copy with the later lastWatched) */
      if (iw) {
        copy_str(merged, sizeof merged, lw);
        ok = 1;
      }
    } else {
      copy_str(merged, sizeof merged, lw);
      ok = 1;
    }
    if (ok) {
      cJSON_DeleteItemFromObjectCaseSensitive(is, "watched");
      cJSON_AddStringToObject(is, "watched", merged);
    }
  }
  static const char *K[4] = { "timeOffset", "video_id", "duration", "lastWatched" };
  for (int i = 0; i < 4; i++) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(ls, K[i]);
    if (!v)
      continue;
    cJSON_DeleteItemFromObjectCaseSensitive(is, K[i]);
    cJSON_AddItemToObject(is, K[i], cJSON_Duplicate(v, 1));
  }
  char iso[40];
  now_iso(iso, sizeof iso);
  cJSON_DeleteItemFromObjectCaseSensitive(inc, "_mtime");
  cJSON_AddStringToObject(inc, "_mtime", iso);
  cJSON_DeleteItemFromObjectCaseSensitive(inc, "_unpushed");
}
typedef struct {
  void (*cb)(int, void *);
  void *ud;
  int changed, gen, bad;
  char ids[500][64];
  int nwant, at;
} PullReq;
static void pull_next(PullReq *r);
static void on_pull_get(int st, const unsigned char *b, size_t n, void *ud) {
  PullReq *r = ud;
  if (r->gen != acctGen) {
    if (r->cb)
      r->cb(0, r->ud);
    free(r);
    return;
  }
  cJSON *j = st == 200 ? net_json(b) : NULL;
  const cJSON *items = js_arr(j, "result"), *it;
  if (!items)
    r->bad = 1;
  if (items)
    cJSON_ArrayForEach(it, items) {
      const char *id = js_str(it, "_id", NULL);
      if (id) {
        cJSON *dup = cJSON_Duplicate(it, 1);
        const cJSON *loc = cJSON_GetObjectItemCaseSensitive(lib_arr(), id);
        if (loc && dup)
          pull_guard(loc, dup);
        cJSON_DeleteItemFromObjectCaseSensitive(lib_arr(), id);
        cJSON_AddItemToObject(lib_arr(), id, dup);
        r->changed = 1;
      }
    }
  net_json_free(j);
  pull_next(r);
}
static void pull_next(PullReq *r) {
  if (r->at >= r->nwant) {
    if (lib_migrate_legacy())
      r->changed = 1;
    if (!r->bad && strcmp(store_get("syncFix35", ""), "1")) /* the one-time repair is done only when every fetch came */
      store_set("syncFix35", "1");
    if (r->changed) {
      libVer++;
      store_set_node("lib", store_node("lib"));
      store_flush();
    }
    libSyncing = 0;
    if (r->cb)
      r->cb(r->changed, r->ud);
    free(r);
    return;
  }
  cJSON *o = cJSON_CreateObject();
  cJSON_AddStringToObject(o, "authKey", sb_auth_key());
  cJSON_AddStringToObject(o, "collection", "libraryItem");
  cJSON *ids = cJSON_CreateArray();
  for (int k = 0; k < 100 && r->at < r->nwant; k++, r->at++)
    cJSON_AddItemToArray(ids, cJSON_CreateString(r->ids[r->at]));
  cJSON_AddItemToObject(o, "ids", ids);
  cJSON_AddBoolToObject(o, "all", 0);
  char *body = cJSON_PrintUnformatted(o);
  cJSON_Delete(o);
  net_post_json(STREMIO_API "/api/datastoreGet", body, on_pull_get, r);
  free(body);
}
static void on_pull_meta(int st, const unsigned char *b, size_t n, void *ud) {
  PullReq *r = ud;
  if (r->gen != acctGen) {
    if (r->cb)
      r->cb(0, r->ud);
    free(r);
    return;
  }
  cJSON *j = st == 200 ? net_json(b) : NULL;
  const cJSON *rows = js_arr(j, "result");
  if (!rows) {
    net_json_free(j);
    libSyncing = 0;
    int ch = lib_migrate_legacy();
    if (r->cb)
      r->cb(ch, r->ud);
    free(r);
    return;
  }
  cJSON *lib = lib_arr();
  const cJSON *row;
  cJSON *remote = cJSON_CreateObject();
  /* what the account has newer than us */
  typedef struct {
    char id[64];
    double mt;
  } Want;
  static Want wants[2000];
  int nw = 0;
  cJSON_ArrayForEach(row, rows) {
    if (!cJSON_IsArray(row) || cJSON_GetArraySize(row) < 2)
      continue;
    const char *id = cJSON_GetArrayItem(row, 0)->valuestring;
    double mt = tms(cJSON_GetArrayItem(row, 1));
    if (!id)
      continue;
    cJSON_AddNumberToObject(remote, id, mt);
    cJSON *loc = cJSON_GetObjectItemCaseSensitive(lib, id);
    if ((!loc || tms(cJSON_GetObjectItemCaseSensitive(loc, "_mtime")) < mt || account_wins(loc, mt)) && nw < 2000) {
      copy_str(wants[nw].id, 64, id);
      wants[nw].mt = mt;
      nw++;
    }
  }
  /* what we have newer than the account (or it never saw) */
  cJSON *push = cJSON_CreateArray();
  int np = 0;
  const cJSON *it;
  cJSON_ArrayForEach(it, lib) {
    const char *id = js_str(it, "_id", NULL);
    if (!id || !strcmp(js_str(it, "type", ""), "other"))
      continue;
    const cJSON *rm = cJSON_GetObjectItemCaseSensitive(remote, id);
    int go =
        rm ? tms(cJSON_GetObjectItemCaseSensitive(it, "_mtime")) > rm->valuedouble && !account_wins(it, rm->valuedouble)
           : (!js_bool(it, "removed", 0) || js_bool(it, "temp", 0));
    if (go && np < 100) {
      cJSON *cp = cJSON_Duplicate(it, 1);
      cJSON_DeleteItemFromObjectCaseSensitive(cp, "_unpushed");
      cJSON_AddItemToArray(push, cp);
      np++;
    }
  }
  if (np) {
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "authKey", sb_auth_key());
    cJSON_AddStringToObject(o, "collection", "libraryItem");
    cJSON_AddItemToObject(o, "changes", push);
    char *body = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    net_post_json(STREMIO_API "/api/datastorePut", body, NULL, NULL);
    free(body);
  } else
    cJSON_Delete(push);
  cJSON_Delete(remote);
  /* newest first, at most 500 */
  for (int i = 1; i < nw; i++) {
    Want w = wants[i];
    int k = i - 1;
    while (k >= 0 && wants[k].mt < w.mt) {
      wants[k + 1] = wants[k];
      k--;
    }
    wants[k + 1] = w;
  }
  r->nwant = nw > 500 ? 500 : nw;
  if (nw > 500)
    r->bad = 1; /* not all fetched this time: the one-time repair waits for the next pull */
  for (int i = 0; i < r->nwant; i++)
    copy_str(r->ids[i], 64, wants[i].id);
  r->at = 0;
  net_json_free(j);
  pull_next(r);
}
void sb_pull_library(void (*cb)(int, void *), void *ud) {
  if (acct_is_nuvio()) {
    nv_sync_library(cb, ud);
    return;
  }
  const char *ak = sb_auth_key();
  if (!ak || libSyncing) {
    if (cb)
      cb(0, ud);
    return;
  }
  libSyncing = 1;
  libSyncT = SDL_GetTicks();
  cJSON *o = cJSON_CreateObject();
  cJSON_AddStringToObject(o, "authKey", ak);
  cJSON_AddStringToObject(o, "collection", "libraryItem");
  char *body = cJSON_PrintUnformatted(o);
  cJSON_Delete(o);
  PullReq *r = calloc(1, sizeof *r);
  r->cb = cb;
  r->ud = ud;
  r->gen = acctGen;
  net_post_json(STREMIO_API "/api/datastoreMeta", body, on_pull_meta, r);
  free(body);
}
void sb_account_moved(void) {
  acctGen++;
  libSyncing = 0;
}

/* ---- streams ------------------------------------------------------------------------------- */
/* the subtitles stream objects carried (stream.subtitles), by the stream's address: the player asks for them */
typedef struct {
  unsigned long long h;
  SubEntry *subs;
  int n;
} StreamSubs;
static StreamSubs ssubs[128];
static int ssubsAt;
static unsigned long long str_hash(const char *s) {
  unsigned long long h = 1469598103934665603ULL;
  for (; s && *s; s++)
    h = (h ^ (unsigned char)*s) * 1099511628211ULL;
  return h;
}
static void stream_subs_keep(const char *key, const cJSON *arr, const char *addon) {
  int n = cJSON_GetArraySize(arr);
  if (!key[0] || n <= 0)
    return;
  if (n > 40)
    n = 40;
  unsigned long long h = str_hash(key);
  StreamSubs *e = NULL;
  for (int i = 0; i < 128; i++)
    if (ssubs[i].h == h)
      e = &ssubs[i];
  if (!e) {
    e = &ssubs[ssubsAt];
    ssubsAt = (ssubsAt + 1) % 128;
  }
  free(e->subs);
  e->h = h;
  e->subs = calloc(n, sizeof *e->subs);
  e->n = 0;
  const cJSON *x;
  cJSON_ArrayForEach(x, arr) {
    if (e->n >= n)
      break;
    const char *u = js_str(x, "url", NULL);
    if (!u || !*u)
      continue;
    SubEntry *o = &e->subs[e->n++];
    copy_str(o->url, sizeof o->url, u);
    copy_str(o->lang, sizeof o->lang, js_str(x, "lang", "und"));
    for (char *p = o->lang; *p; p++)
      if (*p >= 'A' && *p <= 'Z')
        *p += 32;
    copy_str(o->label, sizeof o->label, js_str(x, "label", ""));
    copy_str(o->addon, sizeof o->addon, addon);
    o->from = SUB_STREAM;
    o->n = e->n;
  }
}
int sb_stream_subs(const Stream *s, SubEntry **out) {
  *out = NULL;
  unsigned long long h = str_hash(s->url[0] ? s->url : s->ext);
  for (int i = 0; i < 128; i++)
    if (ssubs[i].h == h && ssubs[i].n) {
      *out = malloc(ssubs[i].n * sizeof **out);
      memcpy(*out, ssubs[i].subs, ssubs[i].n * sizeof **out);
      return ssubs[i].n;
    }
  return 0;
}
static void hdr_lines(const cJSON *o, char *out, size_t cap) { /* {"User-Agent": "x"} -> "User-Agent: x\n" */
  out[0] = 0;
  size_t l = 0;
  const cJSON *h;
  if (cJSON_IsObject(o))
    cJSON_ArrayForEach(h, o) {
      if (!cJSON_IsString(h) || !h->string || strpbrk(h->string, "\r\n:") || strpbrk(h->valuestring, "\r\n"))
        continue; /* no header smuggling */
      int k = snprintf(out + l, cap - l, "%s: %s\n", h->string, h->valuestring);
      if (k < 0 || (size_t)k >= cap - l) {
        out[l] = 0;
        break;
      }
      l += (size_t)k;
    }
}
/* a magnet link as the engine's address: its hash and trackers */
static int magnet_url(const char *m, char *out, size_t cap) {
  const char *x = strstr(m, "xt=urn:btih:");
  if (!x)
    return 0;
  x += 12;
  int n = 0;
  while (n < 40 && ((x[n] >= '0' && x[n] <= '9') || (x[n] >= 'a' && x[n] <= 'f') || (x[n] >= 'A' && x[n] <= 'F')))
    n++;
  if (n != 40)
    return 0;
  int o = snprintf(out, cap, "p2p://%.40s/?", x), nt = 0;
  for (const char *t = strstr(m, "tr="); t && nt < 12; t = strstr(t + 3, "tr=")) {
    if (t[-1] != '&' && t[-1] != '?')
      continue;
    size_t l = strcspn(t + 3, "&");
    if (o + l + 5 < cap) {
      o += snprintf(out + o, cap - o, "%str=%.*s", nt ? "&" : "", (int)l, t + 3);
      nt++;
    }
  }
  return 1;
}
/* one stream object as the app keeps it; 0 when it has nothing to play or open */
static int stream_parse(Stream *o, const cJSON *s, const char *addon) {
  memset(o, 0, sizeof *o);
  if (!cJSON_IsObject(s))
    return 0;
  const char *url = js_str(s, "url", NULL), *yt = js_str(s, "ytId", NULL), *ih = js_str(s, "infoHash", NULL),
             *ext = js_str(s, "externalUrl", NULL);
  if (url && !strncmp(url, "magnet:", 7)) {
    if (!magnet_url(url, o->url, sizeof o->url))
      return 0;
    o->p2p = 1;
  } else if (url && *url) {
    if (strlen(url) >= sizeof o->url) {
      fprintf(stderr, "[streams] %s: a %u-byte address is too long to keep, left out\n", addon, (unsigned)strlen(url));
      return 0;
    }
    copy_str(o->url, sizeof o->url, url);
  } /* cut short it would only ever 404 */
  else if (yt && *yt)
    snprintf(o->url, sizeof o->url, "ytid:%s", yt); /* played through the trailers' YouTube path */
  else if (ih && *ih) {
    const cJSON *fi = cJSON_GetObjectItemCaseSensitive(s, "fileIdx");
    int o2 = cJSON_IsNumber(fi) ? snprintf(o->url, sizeof o->url, "p2p://%s/%d?", ih, (int)fi->valuedouble)
                                : snprintf(o->url, sizeof o->url, "p2p://%s/?", ih);
    const cJSON *src = js_arr(s, "sources"), *t;
    int nt = 0;
    if (src)
      cJSON_ArrayForEach(t, src) {
        if (nt >= 12 || !cJSON_IsString(t))
          continue;
        if (!strncmp(t->valuestring, "tracker:", 8)) {
          char e[512];
          urlenc(t->valuestring + 8, e, sizeof e);
          o2 += snprintf(o->url + o2, sizeof o->url - o2, "%str=%s", nt ? "&" : "", e);
          nt++;
        }
      }
    o->p2p = 1;
  } else if (ext && *ext)
    copy_str(o->ext, sizeof o->ext, ext); /* a web page (or a stremio:// link): another device opens it */
  else
    return 0;
  copy_str(o->addon, sizeof o->addon, addon);
  copy_str(o->name, sizeof o->name, js_str(s, "name", ""));
  copy_str(o->title, sizeof o->title, js_str(s, "description", js_str(s, "title", "")));
  const cJSON *bh = js_obj(s, "behaviorHints");
  const cJSON *cached = cJSON_GetObjectItemCaseSensitive(bh, "cached");
  if (o->url[0] && !o->p2p && strncmp(o->url, "ytid:", 5)) {
    if (cJSON_IsBool(cached))
      o->cache = cJSON_IsTrue(cached) ? STREAM_CACHE_READY : STREAM_CACHE_PENDING;
    else
      o->cache = best_stream_cache_label(o->name, o->title);
  }
  copy_str(o->filename, sizeof o->filename, js_str(bh, "filename", ""));
  copy_str(o->binge, sizeof o->binge, js_str(bh, "bingeGroup", ""));
  o->notWeb = js_bool(bh, "notWebReady", 0);
  o->size = js_numstr(bh, "videoSize", 0);
  copy_str(o->hash, sizeof o->hash, js_str(bh, "videoHash", ""));
  const cJSON *ph = js_obj(bh, "proxyHeaders");
  if (o->url[0] && !o->p2p && strncmp(o->url, "ytid:", 5)) {
    hdr_lines(js_obj(ph, "request"), o->hdrs, sizeof o->hdrs);
    hdr_lines(js_obj(ph, "response"), o->rhdrs, sizeof o->rhdrs);
  }
  const cJSON *subs = js_arr(s, "subtitles");
  o->nsubs = subs ? cJSON_GetArraySize(subs) : 0;
  if (o->nsubs)
    stream_subs_keep(o->url[0] ? o->url : o->ext, subs, addon);
  return 1;
}
/* an addon saying its rate limit is reached, as a stream entry (ElfHosted's "public rate-limit exceeded") */
static int ci_has(const char *s, const char *w) {
  size_t n = strlen(w);
  for (; *s; s++)
    if (!strncasecmp(s, w, n))
      return 1;
  return 0;
}
int sb_stream_is_limit(const Stream *s) {
  const char *f[] = { s->name, s->title, s->filename };
  for (int i = 0; i < 3; i++)
    if (ci_has(f[i], "rate-limit") || ci_has(f[i], "rate limit") || ci_has(f[i], "too many requests"))
      return 1;
  return 0;
}
typedef struct {
  unsigned tok;
  int pending, total, cancelled, count;
  StreamPartCb part;
  StreamDoneCb done;
  StreamAnsCb ans;
  void *ud;
  cJSON *own;
  int bg, nids;
  unsigned ids[ADDONS_MAX];
} StreamReq;
/* previews: the requests still out (to cancel), and the addons that gave no answer twice running (left out 10 min) */
static StreamReq *bgLive[8];
static int bgReq;
static struct {
  char name[96];
  int fails;
  time_t until;
} deadAd[16];
static int addon_dead(const char *nm) {
  for (int i = 0; i < 16; i++)
    if (!strcmp(deadAd[i].name, nm))
      return deadAd[i].until > time(NULL);
  return 0;
}
static void addon_outcome(const char *nm, int ok) {
  int k = -1;
  for (int i = 0; i < 16 && k < 0; i++)
    if (!strcmp(deadAd[i].name, nm))
      k = i;
  if (k < 0) {
    if (ok)
      return;
    for (int i = 0; i < 16 && k < 0; i++)
      if (!deadAd[i].name[0] || deadAd[i].until < time(NULL) - 3600)
        k = i;
    if (k < 0)
      return;
    memset(&deadAd[k], 0, sizeof deadAd[k]);
    copy_str(deadAd[k].name, sizeof deadAd[k].name, nm);
  }
  if (ok) {
    deadAd[k].fails = 0;
    return;
  }
  if (++deadAd[k].fails >= 2) {
    deadAd[k].fails = 0;
    deadAd[k].until = time(NULL) + 600;
    fprintf(stderr, "[addon] %s left out of previews for 10 min (no answer twice)\n", nm);
  }
}
typedef struct {
  StreamReq *req;
  int idx;
  char name[96];
  unsigned long long addonKey;
} StreamPart;
static unsigned long long stream_addon_key(const cJSON *addon) {
  const char *url = js_str(addon, "transportUrl", "");
  return url[0] ? str_hash(url) : 0;
}
static unsigned streamTok;
static void streams_answer(StreamPart *p, const cJSON *arr) {
  StreamReq *r = p->req;
  const cJSON *s;
  StreamGroup g;
  copy_str(g.name, sizeof g.name, p->name);
  int na = arr ? cJSON_GetArraySize(arr) : 0;
  if (!r->ans && na > 40)
    na = 40; /* the best-stream pick reads all of them, as the web does: a 4K-first addon lists its 1080p files late */
  g.items = calloc(na ? na : 1, sizeof(Stream));
  if (!g.items)
    return;
  g.n = 0;
  if (arr)
    cJSON_ArrayForEach(s, arr) {
      if (g.n >= na)
        break;
      if (stream_parse(&g.items[g.n], s, p->name)) {
        g.items[g.n].addonKey = p->addonKey;
        g.n++;
      }
    }
  for (int i = 0; i < g.n; i++)
    if (sb_stream_is_limit(&g.items[i])) {
      bgt_addons_limited(p->name, "said so in its list");
      break;
    }
  r->total += g.n;
  if (g.n)
    r->part(&g, p->idx, r->ud);
  else
    free(g.items);
}
static void stream_part_done(StreamPart *p) {
  StreamReq *r = p->req;
  --r->pending;
  if (!r->cancelled && r->ans)
    r->ans(r->pending, r->count, r->ud);
  if (r->pending <= 0) {
    if (!r->cancelled)
      r->done(r->total, r->ud);
    for (int i = 0; i < 8; i++)
      if (bgLive[i] == r)
        bgLive[i] = NULL;
    cJSON_Delete(r->own);
    free(r);
  }
  free(p);
}
static void on_streams(int st, const unsigned char *b, size_t n, void *ud) {
  StreamPart *p = ud;
  StreamReq *r = p->req;
  if (st == 429)
    bgt_addons_limited(p->name, "HTTP 429");
  if (r->bg && st != -1)
    addon_outcome(p->name, st == 200);
  if (!r->cancelled) {
    cJSON *j = st == 200 ? net_json(b) : NULL;
    if (st != 200 || !j)
      fprintf(stderr, "[addon] streams from %s: %s%s\n", p->name,
              st == 200 ? "not JSON"
              : st > 0  ? "HTTP error"
                        : "no answer",
              r->bg ? " (preview)" : "");
    streams_answer(p, js_arr(j, "streams"));
    net_json_free(j);
  }
  stream_part_done(p);
}
/* a title's own video streams (meta.videos[].streams): they replace the addons' for that video, as the official apps do
 */
static const cJSON *video_streams(const char *type, const char *vid) {
  for (int i = 0; i < 40; i++) {
    const cJSON *m = metaMem[i].meta;
    if (!m || strncmp(metaMem[i].key, type, strlen(type)) || metaMem[i].key[strlen(type)] != '_')
      continue;
    const cJSON *v;
    cJSON_ArrayForEach(v, js_arr(m, "videos"))
      if (!strcmp(js_str(v, "id", ""), vid)) {
        const cJSON *ss = js_arr(v, "streams");
        if (ss && cJSON_GetArraySize(ss))
          return ss;
      }
  }
  return NULL;
}
static void on_own_streams(int st, const unsigned char *b, size_t n, void *ud) {
  (void)st;
  (void)b;
  (void)n;
  StreamPart *p = ud;
  if (!p->req->cancelled)
    streams_answer(p, p->req->own);
  stream_part_done(p);
}
unsigned sb_streams(const char *type, const char *vid, StreamPartCb part, StreamDoneCb done, void *ud) {
  return sb_streams_ex(type, vid, part, done, NULL, ud);
}
static unsigned streams_req(const char *type, const char *vid, int only, StreamPartCb part, StreamDoneCb done,
                            StreamAnsCb ans, void *ud);
unsigned sb_streams_bg(const char *type, const char *vid, StreamPartCb part, StreamDoneCb done, void *ud) {
  bgReq = 1;
  return streams_req(type, vid, -1, part, done, NULL, ud);
}
void sb_streams_cancel(unsigned tok) {
  for (int i = 0; i < 8; i++) {
    StreamReq *r = bgLive[i];
    if (!r || r->tok != tok || r->cancelled)
      continue;
    r->cancelled = 1;
    for (int k = 0; k < r->nids; k++)
      net_cancel(r->ids[k]);
  }
}
static unsigned streams_req(const char *type, const char *vid, int only, StreamPartCb part, StreamDoneCb done,
                            StreamAnsCb ans, void *ud);
unsigned sb_streams_ex(const char *type, const char *vid, StreamPartCb part, StreamDoneCb done, StreamAnsCb ans,
                       void *ud) {
  return streams_req(type, vid, -1, part, done, ans, ud);
}
unsigned sb_streams_one(const char *type, const char *vid, int which, StreamPartCb part, StreamDoneCb done, void *ud) {
  return streams_req(type, vid, which, part, done, NULL, ud);
}
int sb_stream_addons(const char *type, const char *vid, StreamAddon *out, int max) {
  if (video_streams(type, vid)) {
    if (out && max > 0) {
      copy_str(out[0].name, sizeof out[0].name, T("This title"));
      out[0].key = 0;
    }
    return max > 0;
  }
  cJSON *a = sb_addons();
  const cJSON *ad;
  int n = 0;
  if (a)
    cJSON_ArrayForEach(ad, a) {
      if (n >= max)
        break;
      if (!addon_serves(ad, "stream", type, vid))
        continue;
      if (out) {
        copy_str(out[n].name, sizeof out[n].name, addon_name(ad));
        out[n].key = stream_addon_key(ad);
      }
      n++;
    }
  return n;
}
/* only >= 0: that one of the addons serving the video (in the user's order), alone */
static unsigned streams_req(const char *type, const char *vid, int only, StreamPartCb part, StreamDoneCb done,
                            StreamAnsCb ans, void *ud) {
  cJSON *a = sb_addons();
  StreamReq *r = calloc(1, sizeof *r);
  r->tok = ++streamTok;
  r->part = part;
  r->done = done;
  r->ans = ans;
  r->ud = ud;
  r->bg = bgReq;
  bgReq = 0;
  const cJSON *own = video_streams(type, vid);
  if (own && only > 0)
    own = NULL, a = NULL; /* (its own list is the one group) */
  if (own) {
    r->own = cJSON_Duplicate(own, 1);
    StreamPart *p = calloc(1, sizeof *p);
    p->req = r;
    copy_str(p->name, sizeof p->name, T("This title"));
    r->pending = r->count = 1;
    net_file("", on_own_streams, p);
    return r->tok;
  } /* (a file that is not there: answered on the next frame, never inside this call) */
  int idx = 0;
  const cJSON *ad;
  if (a)
    cJSON_ArrayForEach(ad, a) {
      if (idx >= ADDONS_MAX)
        break;
      if (!addon_serves(ad, "stream", type, vid))
        continue;
      if (only >= 0 && idx != only) {
        idx++;
        continue;
      }
      if (r->bg && addon_dead(addon_name(ad))) {
        idx++;
        continue;
      } /* (a preview: an addon that keeps failing is not waited for) */
      StreamPart *p = calloc(1, sizeof *p);
      p->req = r;
      p->idx = idx++;
      copy_str(p->name, sizeof p->name, addon_name(ad));
      p->addonKey = stream_addon_key(ad);
      char base[ADDON_URL_MAX], url[ADDON_URL_MAX + 512];
      addon_base(ad, base, sizeof base);
      addon_url(url, sizeof url, base, "stream", type, vid, NULL);
      r->pending++;
      unsigned id = r->bg ? net_get_bg(url, 5000, on_streams, p)
                          : net_get_timeout(url, 45000, on_streams,
                                            p); /* slow debrid addons can take 20-30 s: the phone and PC apps wait as
                                                   long (a preview: 5 s, it would be too late anyway) */
      r->ids[r->nids++] = id;
    }
  r->count = r->pending;
  if (!r->pending) {
    done(0, ud);
    free(r);
    return 0;
  }
  if (r->bg) {
    int k = 0;
    while (k < 8 && bgLive[k])
      k++;
    if (k < 8)
      bgLive[k] = r;
  }
  return r->tok;
}
void sb_stream_info(const Stream *s, char *out, size_t cap) {
  snprintf(out, cap, "%s %s %s", s->name[0] ? s->name : s->addon, s->title, s->filename);
  for (char *p = out; *p; p++)
    if (*p == '\n' || *p == '\r' || *p == '\t')
      *p = ' ';
}
/* a remembered stream is only offered again to the account that played it, and only while the addon it came from is
   still installed and on (another account's, an older one's or a removed addon's streams never come back) */
static int resume_valid(const cJSON *s) {
  const char *acct = js_str(s, "acct", NULL);
  if (!acct || strcmp(acct, sb_user_id()))
    return 0;
  const char *an = js_str(s, "addon", "");
  cJSON *a = sb_addons();
  const cJSON *ad;
  if (!a || !an[0])
    return 0;
  cJSON_ArrayForEach(ad, a)
    if (sb_addon_on(ad) && !strcmp(addon_name(ad), an))
      return 1;
  return 0;
}
int sb_resume_stream(const char *id, const char *vid, Stream *out) {
  char k[200];
  snprintf(k, sizeof k, "%s_%s", id, vid);
  const cJSON *all = store_node("streams"), *s = all ? cJSON_GetObjectItemCaseSensitive(all, k) : NULL;
  if (!s)
    return 0;
  if (!resume_valid(s)) {
    fprintf(stderr, "[resume] %s: the remembered stream (%s) is not this account's or its addon is gone: not used\n", k,
            js_str(s, "addon", "?"));
    return 0;
  }
  memset(out, 0, sizeof *out);
  copy_str(out->url, sizeof out->url, js_str(s, "url", ""));
  copy_str(out->name, sizeof out->name, js_str(s, "name", ""));
  copy_str(out->addon, sizeof out->addon, js_str(s, "addon", ""));
  copy_str(out->title, sizeof out->title, js_str(s, "title", ""));
  out->p2p = !strncmp(out->url, "p2p://", 6);
  out->addonKey = strtoull(js_str(s, "addonKey", ""), NULL, 16);
  int cache = (int)js_num(s, "cache", STREAM_CACHE_UNKNOWN);
  if (cache == STREAM_CACHE_READY || cache == STREAM_CACHE_PENDING)
    out->cache = cache;
  else if (out->url[0] && !out->p2p && strncmp(out->url, "ytid:", 5))
    out->cache = best_stream_cache_label(out->name, out->title);
  copy_str(out->hdrs, sizeof out->hdrs, js_str(s, "hdrs", ""));
  copy_str(out->rhdrs, sizeof out->rhdrs, js_str(s, "rhdrs", ""));
  copy_str(out->binge, sizeof out->binge, js_str(s, "binge", ""));
  copy_str(out->filename, sizeof out->filename, js_str(s, "filename", ""));
  copy_str(out->hash, sizeof out->hash, js_str(s, "hash", ""));
  out->size = js_num(s, "size", 0);
  /* a stream this device can't play (a 4K or AV1 file remembered from a choice made by hand, a device that changed) is
     not resumed: the best stream for this device is chosen instead */
  {
    const TvCaps *c = best_caps();
    if (out->url[0] && c && !best_rate(out, c, -1, 100, NULL)) {
      fprintf(stderr, "[resume] %s: the remembered stream does not suit this device (%dp max): choosing again\n", k,
              c->maxRes);
      return 0;
    }
  }
  return out->url[0] != 0;
}
void sb_remember_stream(const char *id, const char *vid, const Stream *s) {
  if (!s->url[0])
    return;
  cJSON *all = store_node("streams");
  if (!cJSON_IsObject(all)) {
    all = cJSON_CreateObject();
    store_set_node("streams", all);
  }
  char k[200];
  snprintf(k, sizeof k, "%s_%s", id, vid);
  cJSON_DeleteItemFromObjectCaseSensitive(all, k);
  cJSON *o = cJSON_CreateObject();
  cJSON_AddStringToObject(o, "url", s->url);
  cJSON_AddStringToObject(o, "name", s->name);
  cJSON_AddStringToObject(o, "addon", s->addon);
  cJSON_AddStringToObject(o, "title", s->title);
  cJSON_AddStringToObject(o, "acct", sb_user_id()); /* whose it is */
  if (s->addonKey) {
    char key[17];
    snprintf(key, sizeof key, "%llx", s->addonKey);
    cJSON_AddStringToObject(o, "addonKey", key);
  }
  if (s->cache != STREAM_CACHE_UNKNOWN)
    cJSON_AddNumberToObject(o, "cache", s->cache);
  /* what the stream needs again to play the same way: its headers, its group for the next episode, its file's facts */
  if (s->hdrs[0])
    cJSON_AddStringToObject(o, "hdrs", s->hdrs);
  if (s->rhdrs[0])
    cJSON_AddStringToObject(o, "rhdrs", s->rhdrs);
  if (s->binge[0])
    cJSON_AddStringToObject(o, "binge", s->binge);
  if (s->filename[0])
    cJSON_AddStringToObject(o, "filename", s->filename);
  if (s->hash[0])
    cJSON_AddStringToObject(o, "hash", s->hash);
  if (s->size > 0)
    cJSON_AddNumberToObject(o, "size", s->size);
  cJSON_AddItemToObject(all, k, o);
  if (cJSON_GetArraySize(all) > 60)
    cJSON_DeleteItemFromArray(all, 0);
  store_set_node("streams", all);
}

/* ---- search suggestions (IMDb's autocomplete) ----------------------------------------------- */
typedef struct {
  void (*cb)(ItemList *, char[6][128], int, void *);
  void *ud;
} SugReq;
static void on_sug(int st, const unsigned char *b, size_t n, void *ud) {
  SugReq *r = ud;
  cJSON *j = st == 200 ? net_json(b) : NULL;
  const cJSON *d = js_arr(j, "d"), *x;
  ItemList *l = calloc(1, sizeof *l);
  l->items = calloc(16, sizeof(Item));
  char names[6][128];
  int nn = 0;
  if (d)
    cJSON_ArrayForEach(x, d) {
      if (l->n >= 12)
        break;
      const char *id = js_str(x, "id", ""), *qid = js_str(x, "qid", "");
      if (strncmp(id, "tt", 2))
        continue;
      const char *type = (!strcmp(qid, "tvSeries") || !strcmp(qid, "tvMiniSeries")) ? "series"
                         : (!strcmp(qid, "movie") || !strcmp(qid, "tvMovie") || !strcmp(qid, "tvSpecial") ||
                            !strcmp(qid, "short") || !strcmp(qid, "video") || !strcmp(qid, "tvShort"))
                             ? "movie"
                             : NULL;
      if (!type)
        continue;
      Item *it = &l->items[l->n++];
      memset(it, 0, sizeof *it);
      copy_str(it->id, sizeof it->id, id);
      copy_str(it->type, sizeof it->type, type);
      copy_str(it->name, sizeof it->name, js_str(x, "l", ""));
      const char *img = js_str(js_obj(x, "i"), "imageUrl", NULL);
      if (img) {
        copy_str(it->poster, sizeof it->poster, img);
        char *v = strstr(it->poster, "._V1_.");
        if (v) {
          char ext[8];
          copy_str(ext, sizeof ext, v + 5);
          snprintf(v, sizeof it->poster - (v - it->poster), "._V1_QL75_UX300_%s", ext);
        }
      } else
        snprintf(it->poster, sizeof it->poster, "https://images.metahub.space/poster/medium/%s/img", id);
      double y = js_num(x, "y", 0);
      if (y)
        snprintf(it->metaLine, sizeof it->metaLine, "%d", (int)y);
      if (nn < 6) {
        int dup = 0;
        for (int i = 0; i < nn; i++)
          if (!strcasecmp(names[i], it->name))
            dup = 1;
        if (!dup)
          copy_str(names[nn++], 128, it->name);
      }
    }
  if (!d)
    l->total = -1; /* no answer */
  net_json_free(j);
  r->cb(l, names, nn, r->ud);
  free(r);
}
unsigned sb_suggest(const char *q, void (*cb)(ItemList *, char[6][128], int, void *), void *ud) {
  char s[128];
  copy_str(s, sizeof s, q);
  for (char *p = s; *p; p++)
    if (*p >= 'A' && *p <= 'Z')
      *p += 32;
  char first = (s[0] >= 'a' && s[0] <= 'z') || (s[0] >= '0' && s[0] <= '9') ? s[0] : 'x';
  char enc[400];
  urlenc(s, enc, sizeof enc);
  char url[600];
  snprintf(url, sizeof url, "https://v3.sg.media-imdb.com/suggestion/%c/%s.json", first, enc);
  SugReq *r = malloc(sizeof *r);
  r->cb = cb;
  r->ud = ud;
  return net_get_timeout(url, 8000, on_sug, r);
}
