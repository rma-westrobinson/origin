/* Search: our own keyboard on the left (no system keyboard over the app), suggestions under
   it, a small results grid on the right. Results follow the typing: IMDb's suggestions first
   (its first answer is nearly always the one meant), then Cinemeta's films and series
   and every installed catalog that searches, each answering on its own time. An addon that understands descriptions
   (CatalogDef.ai) is asked last, once the typing rests: it is slow and its answers are counted. The order is by how
   well a title fits what was typed (core/searchrank.c). */
#include "screens/search.h"
#include "core/keys.h"
#include "core/i18n.h"
#include "ui/gfx.h"
#include "ui/text.h"
#include "ui/img.h"
#include "ui/icon.h"
#include "ui/widgets.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/hit.h"
#include "core/httpd.h"
#include "core/tmdb.h"
#include "ui/qr.h"
#include "core/net.h"
#include "platform/plat.h"
#include "core/form.h"
#include "core/searchrank.h"

#define SKEYS SEARCH_KEYS
#define NK SEARCH_NK
#define SMAX \
  60 /* results kept: 15 rows of four. Appended pages stop here (an Item is ~3 KB, its poster address 0.5 KB) */
#define SMEMMAX \
  24 /* what the in-memory search cache keeps of a query (its first pages): unchanged from before paging */
#define SPAGE 10 /* a catalog's page: fewer than this and it has no more (when it does not say hasMore) */
#define NCAT 24
#define QMAX 80 /* bytes typed at most (the phone's page sends no more) */
#define QCAP (QMAX + 8)
#define SGC 4
#define SROWH 456.0f /* the scroll step per row (the web's; its rows lie 420 apart) */
#define SPITCH 420.0f /* a poster (354) and the space under it (66) */
#define LEFT_X 72.0f
#define TOP_Y 132.0f
#define RIGHT_X (72.0f + 620)
#define GRID_W (SB_W - 72 - RIGHT_X)
static struct {
  int zone; /* 0 kb, 1 sug, 2 res */
  int kr, kc, si, ri;
  char q[QCAP];
  unsigned tok;
  int built;
  ItemList items;
  char sug[6][128];
  int nsug;
  int loading, final;
  ItemList top, cat[NCAT];
  CatalogDef defs[NCAT]; /* what each catalog was asked with, for its further pages */
  struct {
    int got, n0, busy, done; /* raw items received (the next skip), kept in the first page, page out, no more */
  } pg[NCAT];
  int topDone, ncat, catDone[NCAT], topFail, catFail[NCAT], allFailed;
  double liveAt, catAt, aiAt;
  int livePending, catPending, aiPending;
  Tween kfx, kfy, kfw, caretX;
  double caretAt;
  int caretSeen; /* (the text cursor's glide and breath) */
  Tween sugX;
  Ring ring;
  Tween gridY;
  Timer1 in;
  Timer1 gridIn;
  Nudge nudge;
  int kfShown;
  int drawn; /* a search ran once: the hint line speaks from then on */
  char qrUrl[300];
  int qrOk;
  double qrAt, typedAt;
  int seq, seqKnown, phone; /* typing on the phone */
  char pu[SMAX][512]; /* each result's poster address, resolved when the results change */
  unsigned reqSug,
      reqCat[NCAT]; /* the requests out for the query asked (dropped from their queues when a newer one is asked) */
  char askedQ[QCAP]; /* the query those answers are for */
  int catGone; /* its catalogs were asked (until then it is not whole) */
  int tImdb, tFirst, tCats, tSlow, slowC,
      nEmpty; /* for the one line each search leaves in the log (ms after the last key) */
} S;
#define TYPE_PAUSE 0.15 /* IMDb is asked once the typing pauses this long (it answers in ~0.2 s and costs little) */
#define CAT_PAUSE \
  0.35 /* the catalogs (up to 16 addons) once it pauses this long: not on every letter of a word being typed */
#define AI_PAUSE 1.2 /* an addon that understands descriptions, once the sentence is finished */
/* SB_SLOWLOG: how long each part of a search took, counted from the key that made the query */
static double qAt;
static int qLogged;
static int slowlog(void) {
  static int v = -1;
  if (v < 0)
    v = getenv("SB_SLOWLOG") != NULL;
  return v;
}
#define SSTAT(...)                                                          \
  do {                                                                      \
    if (slowlog()) {                                                        \
      fprintf(stderr, "[sstat] +%4d ms ", (int)((app_now() - qAt) * 1000)); \
      fprintf(stderr, __VA_ARGS__);                                         \
      fputc('\n', stderr);                                                  \
    }                                                                       \
  } while (0)
/* the keyboard (search.h): where each row starts in SEARCH_KEYS, and how far in it sits, in keys */
static const int KROW0[SEARCH_KROWS + 1] = { 0, 10, 19, 26, 36 };
static const float KOFF[SEARCH_KROWS] = { 0, 0.5f, 1.0f, 0 };
int search_key_row_len(int r) {
  if (r < 0)
    return plat_voice_available() ? 1 : 0;
  return r < SEARCH_KROWS ? KROW0[r + 1] - KROW0[r] : 3;
} /* (row -1: the microphone beside the query box, where the system has a speech recognizer; the last row: Space,
     Backspace, Clear) */
int search_key_index(int r, int c) {
  return r < 0 ? NK + 3 : r < SEARCH_KROWS ? KROW0[r] + c : NK + c;
}
void search_key_rc(int ki, int *r, int *c) {
  if (ki == NK + 3) {
    *r = -1;
    *c = 0;
    return;
  }
  if (ki >= NK) {
    *r = SEARCH_KROWS;
    *c = ki - NK;
    return;
  }
  int k = 0;
  while (k + 1 < SEARCH_KROWS && ki >= KROW0[k + 1])
    k++;
  *r = k;
  *c = ki - KROW0[k];
}
void search_key_pos(int ki, float *x, float *y, float *w) {
  int r, c;
  search_key_rc(ki, &r, &c);
  if (r < 0) { /* the microphone: right of the query box (76 high, the key 66 in its middle) */
    *x = 9 * SEARCH_KPITCH + SEARCH_KW - SEARCH_MICW;
    *w = SEARCH_MICW;
    *y = -(76 + 18) + 5;
    return;
  }
  if (r < SEARCH_KROWS) {
    *x = (KOFF[r] + c) * SEARCH_KPITCH;
    *w = SEARCH_KW;
  } else {
    int nk = 3;
    float bw = (9 * SEARCH_KPITCH + SEARCH_KW - (nk - 1) * 8) / nk;
    *x = c * (bw + 8);
    *w = bw;
  } /* Space, Backspace, Clear (and the microphone): an equal share each */
  *y = r * SEARCH_KROWH;
}
static int rows_of(void) {
  return SEARCH_KROWS;
}
static int key_at(int r, int c) {
  return search_key_index(r, c);
}
/* Up or Down: the key in row r whose middle is nearest mx */
static int key_near(int r, float mx) {
  int best = 0;
  float bd = 1e9f;
  for (int c = 0; c < search_key_row_len(r); c++) {
    float x, y, w;
    search_key_pos(search_key_index(r, c), &x, &y, &w);
    float d = fabsf(x + w / 2 - mx);
    if (d < bd) {
      bd = d;
      best = c;
    }
  }
  return best;
}
static void live(void);
/* ---- the searches of this session, kept in memory: Backspace and a query typed again show their results at once ----
 */
typedef struct {
  char q[QCAP];
  Item *items;
  int n;
  char sug[6][128];
  int nsug;
  double at;
} SMem;
static SMem smem[12];
static int smemN = -1;
static void q_key(const char *q, char *out, size_t cap) { /* trimmed, lower case */
  while (*q == ' ')
    q++;
  size_t n = 0;
  for (; *q && n + 1 < cap; q++)
    out[n++] = (*q >= 'A' && *q <= 'Z') ? *q + 32 : *q;
  while (n && out[n - 1] == ' ')
    n--;
  out[n] = 0;
}
static void smem_put(const char *q, const ItemList *l) {
  if (smemN < 0) {
    int mb = plat_mem_total_mb();
    smemN = mb > 0 && mb < 1200 ? 6 : 12;
  } /* about 85 KB each; a Firestick keeps half */
  char k[QCAP];
  q_key(q, k, sizeof k);
  if (!*k || !l->n)
    return;
  int at = 0;
  for (int i = 0; i < smemN; i++) {
    if (!strcmp(smem[i].q, k)) {
      at = i;
      break;
    }
    if (smem[i].at < smem[at].at)
      at = i;
  } /* the same query, else the oldest */
  SMem *m = &smem[at];
  free(m->items);
  int kn = l->n < SMEMMAX ? l->n : SMEMMAX;
  m->items = malloc(kn * sizeof(Item));
  memcpy(m->items, l->items, kn * sizeof(Item));
  m->n = kn;
  snprintf(m->q, sizeof m->q, "%s", k);
  memcpy(m->sug, S.sug, sizeof m->sug);
  m->nsug = S.nsug;
  m->at = app_now();
}
static const SMem *smem_get(const char *q) {
  char k[QCAP];
  q_key(q, k, sizeof k);
  if (!*k)
    return NULL;
  for (int i = 0; i < 12; i++)
    if (smem[i].items && !strcmp(smem[i].q, k) && app_now() - smem[i].at < 600)
      return &smem[i];
  return NULL;
} /* (10 minutes) */
/* a name holding every word of the query (any case): what is kept on screen while the new answers are on their way */
static int ci_has(const char *s, const char *w, size_t L) {
  for (; *s; s++)
    if (!strncasecmp(s, w, L))
      return 1;
  return 0;
}
static int name_fits(const char *name, const char *q) {
  for (const char *p = q; *p;) {
    while (*p == ' ')
      p++;
    const char *e = p;
    while (*e && *e != ' ')
      e++;
    if (e > p && !ci_has(name, p, (size_t)(e - p)))
      return 0;
    p = e;
  }
  return 1;
}
static void results_draw_state(void);
static void keep_fitting(void) {
  int k = 0;
  for (int i = 0; i < S.items.n; i++)
    if (name_fits(S.items.items[i].name, S.q)) {
      if (k != i) {
        S.items.items[k] = S.items.items[i];
        memcpy(S.pu[k], S.pu[i], sizeof S.pu[k]);
      }
      k++;
    }
  S.items.n = k;
  int j = 0;
  for (int i = 0; i < S.nsug; i++)
    if (name_fits(S.sug[i], S.q)) {
      if (j != i)
        memcpy(S.sug[j], S.sug[i], sizeof S.sug[j]);
      j++;
    }
  S.nsug = j;
  results_draw_state();
}
static void cancel_asked(void) {
  if (S.reqSug)
    net_cancel_queued(S.reqSug);
  S.reqSug = 0;
  for (int c = 0; c < S.ncat && c < NCAT; c++) {
    if (S.reqCat[c])
      net_cancel_queued(S.reqCat[c]);
    S.reqCat[c] = 0;
  }
}
static int from_memory(void) {
  const SMem *m = smem_get(S.q);
  if (!m)
    return 0;
  cancel_asked();
  S.tok++;
  itemlist_clear(&S.top);
  for (int c = 0; c < S.ncat; c++)
    itemlist_clear(&S.cat[c]);
  S.ncat = 0;
  S.livePending = S.catPending = S.aiPending = 0;
  itemlist_clear(&S.items);
  S.items.items = malloc(m->n * sizeof(Item));
  memcpy(S.items.items, m->items, m->n * sizeof(Item));
  S.items.n = m->n;
  for (int i = 0; i < m->n && i < SMAX; i++)
    sb_poster_of(&S.items.items[i], S.pu[i], sizeof S.pu[i]);
  memcpy(S.sug, m->sug, sizeof S.sug);
  S.nsug = m->nsug;
  snprintf(S.askedQ, sizeof S.askedQ, "%s", S.q);
  S.topDone = 1;
  S.topFail = 0;
  S.allFailed = 0;
  S.final = 1;
  S.loading = 0;
  S.drawn = 1;
  timer_start(&S.gridIn, 0.3f);
  results_draw_state();
  qLogged |= 5;
  SSTAT("from memory for \"%s\", %d results", S.q, m->n);
  return 1;
}
static void set_q(const char *q) {
  snprintf(S.q, sizeof S.q, "%.*s", QMAX, q);
  qAt = app_now();
  qLogged = 0;
  if (from_memory())
    return;
  keep_fitting();
  S.liveAt = app_now() + TYPE_PAUSE;
  S.livePending = 1;
  S.catPending = S.aiPending = 0;
} /* (live() asks for the catalogs again) */
/* ---- voice search: the system's speech recognizer answers with text, which becomes the query as if typed ---- */
static int voiceOn; /* the recognizer is open */
static void voice_ask(void) {
  if (voiceOn)
    return;
  if (plat_voice_start())
    voiceOn = 1;
  else
    toast(T("Voice search isn’t available on this device"), 2500, NULL);
}
static void voice_tick(void) {
  char t[200];
  int r = plat_voice_poll(t, sizeof t);
  if (r == 2) { /* the remote's microphone key */
    voice_ask();
    return;
  }
  if (!r)
    return;
  voiceOn = 0;
  if (r < 0)
    return; /* cancelled, or nothing heard */
  size_t n = strlen(t); /* at most QMAX bytes, not through the middle of a character */
  if (n > QMAX) {
    n = QMAX;
    while (n && ((unsigned char)t[n] & 0xc0) == 0x80)
      n--;
    t[n] = 0;
  }
  fprintf(stderr, "[search] voice: \"%s\"\n", t);
  set_q(t);
  S.zone = 0;
  search_now(); /* spoken, so no pause for more letters: asked at once */
}
static void type_key(int ki) {
  char q[QCAP];
  snprintf(q, sizeof q, "%s", S.q);
  size_t n = strlen(q);
  if (ki < NK) {
    if (n < QMAX) {
      q[n] = SKEYS[ki];
      q[n + 1] = 0;
    }
  } else if (ki == NK) {
    if (n && n < QMAX && q[n - 1] != ' ') {
      q[n] = ' ';
      q[n + 1] = 0;
    }
  } /* space */
  else if (ki == NK + 1) {
    if (n) {
      n--;
      while (n && ((unsigned char)q[n] & 0xc0) == 0x80)
        n--;
      q[n] = 0;
    }
  } /* backspace */
  else if (ki == NK + 2)
    q[0] = 0; /* clear */
  else if (ki == NK + 3) {
    voice_ask(); /* the microphone: the query is spoken; what is typed so far stays until the answer comes */
    return;
  }
  set_q(q);
}
/* a keyboard: typed text goes straight into the query, Backspace ("\b") takes off a character; Enter after typing goes
   to the results instead of pressing the on-screen key under the highlight */
static int kbTyped;
static void text_in(const char *s) {
  if (s[0] == '\b') {
    type_key(NK + 1);
    kbTyped = 1;
    return;
  }
  char q[QCAP];
  size_t n = strlen(S.q), m = 0;
  while (s[m] && (unsigned char)s[m] >= ' ')
    m++;
  if (!m || n + m > QMAX)
    return;
  snprintf(q, sizeof q, "%s%.*s", S.q, (int)m, s);
  set_q(q);
  S.zone = 0;
  kbTyped = 1;
}
void search_start_typing(const char *s) {
  S.q[0] = 0;
  text_in(s);
} /* (typing on a tab opened Search) */
static void results_draw_state(void) {
  if (S.ri >= S.items.n)
    S.ri = S.items.n ? S.items.n - 1 : 0;
  if (S.si >= S.nsug)
    S.si = S.nsug ? S.nsug - 1 : 0;
  if (S.zone == 2 && !S.items.n)
    S.zone = 0;
  if (S.zone == 1 && !S.nsug)
    S.zone = 0;
}
/* the same title from two sources (an IMDb id and another addon's id): the same kind, name and year */
static int same_title(const Item *a, const Item *b) {
  return !strcmp(a->id, b->id) ||
         (!strcmp(a->type, b->type) && !strcasecmp(a->name, b->name) && !strncmp(a->metaLine, b->metaLine, 4));
}
/* a notice an addon sends as a result (its search failing, a missing key): not a title. Its id says so, or a name
   saying so on an id that is no title's */
static int has_word(const char *s, const char *const *w, int n) { /* w lower-case */
  for (int i = 0; i < n; i++) {
    size_t L = strlen(w[i]);
    for (const char *p = s; *p; p++)
      if (!strncasecmp(p, w[i], L))
        return 1;
  }
  return 0;
}
static int notice_item(const Item *it) {
  static const char *const ID[] = { "error", "unavailable", "notice", "placeholder", "failed" },
                           *NM[] = { "unavailable", "error", "failed", "api key", "not configured", "try again" };
  static const char *const TP[] = { "tt", "tmdb:", "tvdb:", "kitsu:", "mal:", "anilist:", "anidb:", "imdb" };
  if (has_word(it->id, ID, 5))
    return 1;
  for (int i = 0; i < 8; i++)
    if (!strncmp(it->id, TP[i], strlen(TP[i])) && (i || (it->id[2] >= '0' && it->id[2] <= '9')))
      return 0;
  return has_word(it->name, NM, 6);
}
static void merge(void) {
  Item *out = calloc(SMAX, sizeof(Item));
  int n = 0;
#define ADD(it)                          \
  do {                                   \
    int dup = notice_item(it);           \
    for (int d = 0; d < n; d++)          \
      if (same_title(&out[d], (it)))     \
        dup = 1;                         \
    if (!dup && (it)->id[0] && n < SMAX) \
      out[n++] = *(it);                  \
  } while (0)
  for (int i = 0; i < S.top.n && n < SMAX; i++)
    ADD(&S.top.items[i]);
  for (int j = 0; j < 40 && n < SMAX; j++)
    for (int c = 0; c < S.ncat && n < SMAX; c++)
      if (j < S.cat[c].n && j < S.pg[c].n0)
        ADD(&S.cat[c].items[j]); /* the catalogs take turns */
  for (int k = 0; k < SMAX && n < SMAX; k++) /* then the further pages, after everything the first ones gave */
    for (int c = 0; c < S.ncat && n < SMAX; c++)
      if (S.pg[c].n0 + k < S.cat[c].n)
        ADD(&S.cat[c].items[S.pg[c].n0 + k]);
#undef ADD
  { /* the best fits first; within a tier the order above stays */
    char tier[SMAX];
    for (int i = 0; i < n; i++) {
      int src = SR_ADDON;
      for (int k = 0; k < S.top.n && src != SR_IMDB; k++)
        if (same_title(&out[i], &S.top.items[k]))
          src = SR_IMDB;
      for (int c = 0; c < S.ncat && src != SR_AI; c++)
        if (S.defs[c].ai)
          for (int k = 0; k < S.cat[c].n && src != SR_AI; k++)
            if (same_title(&out[i], &S.cat[c].items[k]))
              src = SR_AI;
      tier[i] = (char)search_tier(out[i].name, out[i].metaLine, S.askedQ, src);
    }
    Item *by = calloc(SMAX, sizeof(Item));
    int m = 0;
    for (int t = 0; t < 5 && by; t++)
      for (int i = 0; i < n; i++)
        if (tier[i] == t)
          by[m++] = out[i];
    if (by) {
      free(out);
      out = by;
    }
  }
  if (strcmp(S.askedQ, S.q)) {
    int k = 0;
    for (int i = 0; i < n; i++)
      if (name_fits(out[i].name, S.q))
        out[k++] = out[i];
    n = k;
  } /* typed on since: what still fits */
  int fAt = -1; /* a page was appended or a later answer came: the focused poster is found again by its id */
  if (S.zone == 2 && S.ri < S.items.n)
    for (int i = 0; i < n; i++)
      if (!strcmp(out[i].id, S.items.items[S.ri].id)) {
        fAt = i;
        break;
      }
  int changed = n != S.items.n;
  for (int i = 0; !changed && i < n; i++)
    if (strcmp(out[i].id, S.items.items[i].id))
      changed = 1;
  itemlist_clear(&S.items);
  S.items.items = out;
  S.items.n = n;
  if (fAt >= 0)
    S.ri = fAt;
  for (int i = 0; i < n; i++)
    sb_poster_of(&out[i], S.pu[i], sizeof S.pu[i]);
  if (changed && n)
    timer_start(&S.gridIn, 0.3f); /* new results fade in */
  int all = S.topDone && S.catGone;
  for (int c = 0; c < S.ncat; c++)
    all = all && S.catDone[c];
  S.final = all;
  S.loading = !S.final;
  int mine = !strcmp(S.askedQ, S.q); /* answers for the query on screen (not one typed over since) */
  if (mine && n && !(qLogged & 4)) {
    qLogged |= 4;
    S.tFirst = (int)((app_now() - qAt) * 1000);
    SSTAT("first results on screen, %d", n);
  }
  if (mine && all && !(qLogged & 1)) {
    qLogged |= 1;
    SSTAT("all answered, %d results", n);
    /* one line per search, always (Share logs): where the time went, counted from the last key */
    fprintf(
        stderr,
        "[search] took: imdb %d ms, first results %d ms, %d catalogs asked at %d ms, %d empty or failed, slowest %d ms (catalog %d), %d results (%d MB device)\n",
        S.tImdb, S.tFirst, S.ncat, S.tCats, S.nEmpty, S.tSlow, S.slowC, n, plat_mem_total_mb());
  }
  if (mine && all && !S.topFail)
    smem_put(S.q, &S.items);
  int failed = all && S.topFail;
  for (int c = 0; c < S.ncat; c++)
    failed = failed && S.catFail[c];
  S.allFailed = failed && !n; /* every source failed: said in the hint line, never as a card */
  if (S.phone && n && SCR == SCR_SEARCH) {
    S.phone = 0;
    S.zone = 2;
    S.ri = 0;
    topNav.active = 0;
  } /* typed on the phone: the results take the focus */
  results_draw_state();
}
static void on_sug(ItemList *l, char names[6][128], int nn, void *ud) {
  if ((unsigned)(uintptr_t)ud != S.tok) {
    if (l)
      itemlist_free(l);
    return;
  }
  itemlist_clear(&S.top);
  S.topFail = !l || l->total < 0;
  if (l) {
    S.top = *l;
    free(l);
  }
  S.nsug = 0;
  for (int i = 0; i < nn && S.nsug < 6; i++) {
    int dup = 0;
    for (int k = 0; k < S.nsug; k++)
      if (!strcasecmp(S.sug[k], names[i]))
        dup = 1;
    if (!dup && names[i][0])
      snprintf(S.sug[S.nsug++], 128, "%s", names[i]);
  }
  SSTAT("imdb %s, %d titles", S.topFail ? "failed" : "answered", S.top.n);
  S.tImdb = (int)((app_now() - qAt) * 1000);
  S.topDone = 1;
  merge();
}
/* a catalog's answer: the query's token above, the catalog's place in the low 5 bits */
static void on_cat(ItemList *l, int cached, void *ud) {
  (void)cached;
  uintptr_t t = (uintptr_t)ud;
  int c = (int)(t & 31);
  if ((unsigned)(t >> 5) != (S.tok & 0x7ffffff) || c >= S.ncat) {
    itemlist_free(l);
    return;
  }
  itemlist_clear(&S.cat[c]);
  S.catFail[c] = l->total < 0;
  if (!S.catFail[c]) {
    int k = 0;
    for (int i = 0; i < l->n; i++)
      if (!notice_item(&l->items[i]))
        k++;
      else
        fprintf(stderr, "[search] catalog %d sent a notice, left out: %s (%s)\n", c, l->items[i].name, l->items[i].id);
    S.catFail[c] = l->n > 0 && !k;
  } /* only notices: failed too */
  SSTAT("catalog %d %s, %d titles", c, S.catFail[c] ? "failed" : "answered", l->n);
  {
    int t = (int)((app_now() - qAt) * 1000);
    if (t > S.tSlow) {
      S.tSlow = t;
      S.slowC = c;
    }
    if (!l->n || S.catFail[c])
      S.nEmpty++;
  }
  S.cat[c] = *l;
  S.pg[c].got = l->n;
  S.pg[c].n0 = l->n;
  S.pg[c].busy = 0;
  S.pg[c].done = S.catFail[c] || !S.defs[c].skip || l->n < SPAGE; /* no pages, or a short first one: nothing more */
  free(l);
  S.catDone[c] = 1;
  merge();
}
/* a further page of a catalog: appended after what it gave, the merge puts it after everything shown */
static void on_page(ItemList *l, int more, void *ud) {
  uintptr_t t = (uintptr_t)ud;
  int c = (int)(t & 31);
  if ((unsigned)(t >> 5) != (S.tok & 0x7ffffff) || c >= S.ncat || !S.pg[c].busy) {
    itemlist_free(l);
    return;
  }
  S.pg[c].busy = 0;
  if (!l || l->total < 0 || !l->n) { /* failed or empty: this catalog is finished (never asked again) */
    S.pg[c].done = 1;
    itemlist_free(l);
    return;
  }
  Item *grown = realloc(S.cat[c].items, (S.cat[c].n + l->n) * sizeof(Item));
  if (!grown) {
    S.pg[c].done = 1;
    itemlist_free(l);
    return;
  }
  memcpy(grown + S.cat[c].n, l->items, l->n * sizeof(Item));
  S.cat[c].items = grown;
  S.cat[c].n += l->n;
  S.pg[c].got += l->n;
  S.pg[c].done = more == 0 || (more < 0 && l->n < SPAGE);
  SSTAT("catalog %d page: %d more titles (%d so far)", c, l->n, S.pg[c].got);
  itemlist_free(l);
  merge();
}
/* the focus is in the last two rows: ask each catalog that has more for its next page (once each, all out together) */
static void page_more(void) {
  if (S.zone != 2 || !S.catGone || !S.final || S.ncat <= 0 || S.items.n >= SMAX || strcmp(S.askedQ, S.q))
    return;
  if (S.ri / SGC < (S.items.n - 1) / SGC - 1)
    return;
  int open = 0;
  for (int c = 0; c < S.ncat; c++) {
    if (S.pg[c].busy)
      return; /* a page is still out */
    if (!S.pg[c].done)
      open = 1;
  }
  if (!open)
    return;
  for (int c = 0; c < S.ncat; c++)
    if (!S.pg[c].done) {
      S.pg[c].busy = 1;
      sb_catalog_page(&S.defs[c], S.pg[c].got, on_page,
                      (void *)(uintptr_t)(((uintptr_t)(S.tok & 0x7ffffff) << 5) | (uintptr_t)c));
    }
}
static void urlenc(const char *s, char *out, size_t cap) {
  size_t o = 0;
  for (; *s && o + 4 < cap; s++) {
    unsigned char c = *s;
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.')
      out[o++] = c;
    else
      o += snprintf(out + o, cap - o, "%%%02X", c);
  }
  out[o] = 0;
}
static void live(void) {
  char q[QCAP];
  snprintf(q, sizeof q, "%s", S.q);
  char *e = q + strlen(q);
  while (e > q && e[-1] == ' ')
    *--e = 0;
  const char *p = q;
  while (*p == ' ')
    p++;
  cancel_asked();
  snprintf(S.askedQ, sizeof S.askedQ, "%s", S.q);
  S.catGone = 0;
  S.tImdb = S.tFirst = S.tCats = S.tSlow = S.nEmpty = 0;
  S.slowC = -1;
  S.tok++;
  S.topDone = 0;
  S.topFail = 0;
  S.allFailed = 0;
  for (int c = 0; c < S.ncat; c++) {
    S.catDone[c] = 0;
    S.catFail[c] = 0;
    itemlist_clear(&S.cat[c]);
  }
  S.ncat = 0;
  S.aiPending = 0;
  memset(S.pg, 0, sizeof S.pg); /* a new query: pagination starts over */
  S.drawn = 1;
  itemlist_clear(&S.top); /* the last query's IMDb titles must not sit ahead of the new results */
  if (!*p) {
    itemlist_clear(&S.items);
    S.nsug = 0;
    S.loading = 0;
    S.final = 1;
    results_draw_state();
    return;
  }
  S.loading = 1;
  S.final = 0;
  SSTAT("asked imdb for \"%s\"", p);
  S.reqSug = sb_suggest(p, on_sug, (void *)(uintptr_t)S.tok);
  S.catAt = qAt + CAT_PAUSE;
  S.catPending = 1; /* (cat_go at once when the query came whole: a suggestion, the phone, Enter) */
}
static void *cat_ud(int c) { /* what on_cat and on_page read: the query's token, the catalog's place */
  return (void *)(uintptr_t)(((uintptr_t)(S.tok & 0x7ffffff) << 5) | (uintptr_t)c);
}
static void cat_go(void) {
  char q[QCAP];
  snprintf(q, sizeof q, "%s", S.askedQ);
  char *e = q + strlen(q);
  while (e > q && e[-1] == ' ')
    *--e = 0;
  const char *p = q;
  while (*p == ' ')
    p++;
  static CatalogDef defs[NCAT]; /* (over 100 KB: not on the stack) */
  int n = sb_search_defs(p, defs, NCAT);
  for (int c = 0; c < S.ncat; c++)
    itemlist_clear(&S.cat[c]);
  S.ncat = n;
  memset(S.pg, 0, sizeof S.pg);
  memcpy(S.defs, defs, n * sizeof defs[0]);
  S.catGone = 1;
  S.tCats = (int)((app_now() - qAt) * 1000);
  for (int c = 0; c < n; c++)
    S.catDone[c] = S.catFail[c] = 0;
  fprintf(stderr, "[search] \"%s\" in %d catalog(s)\n", p, n);
  SSTAT("asked %d catalog(s)", n);
  int mb = plat_mem_total_mb(), two = !(mb > 0 && mb < 1200); /* a small device (Firestick): its previews' lane keeps no
                                                                 connections, so everything stays on the quick one */
  for (int c = 0; c < n; c++) {
    if (defs[c].ai) {
      S.aiPending = 1; /* asked in ai_go */
      continue;
    }
    S.reqCat[c] = sb_search_catalog(defs[c].url, defs[c].type, 20, two && (c & 1), 10000, on_cat,
                                    cat_ud(c)); /* else every other one on the previews' lane: idle on Search */
  }
  S.aiAt = qAt + AI_PAUSE;
}
/* the addons that understand descriptions. One word that is a title already needs none of them */
static void ai_go(void) {
  int known = 0;
  for (int i = 0; i < S.items.n; i++)
    known += search_tier(S.items.items[i].name, NULL, S.askedQ, SR_ADDON) < 2;
  int skip = known && search_words(S.askedQ) < 2;
  for (int c = 0; c < S.ncat; c++) {
    if (!S.defs[c].ai)
      continue;
    if (skip) {
      S.catDone[c] = 1;
      S.pg[c].done = 1;
    } else
      S.reqCat[c] = sb_search_catalog(S.defs[c].url, S.defs[c].type, 20, 0, 25000, on_cat, cat_ud(c));
  }
  fprintf(stderr, "[search] by description: %s\n", skip ? "not needed" : "asked");
  if (skip)
    merge();
}
static void cat_now(void) {
  if (S.catPending) {
    S.catPending = 0;
    cat_go();
  }
}
/* the QR for typing on the phone, and what arrives from it (asked only while Search is up) */
static void phone_ask(void) {
  if (!SB_PHONE_TYPE || form_touch())
    return; /* (a phone types on itself) */
  if (S.qrOk) {
    httpd_start();
    return;
  }
  S.qrAt = app_now();
  S.qrOk = httpd_url("", S.qrUrl, sizeof S.qrUrl);
}
static void phone_tick(void) {
  double now = app_now();
  if (!SB_PHONE_TYPE)
    return;
  if (!S.qrOk && now - S.qrAt >= 2.5)
    phone_ask(); /* no network address yet: again in a moment */
  if (!S.qrOk || now - S.typedAt < 0.1)
    return;
  S.typedAt = now; /* (a lock and a number: cheap. Every 2 s, as it was, a phone's search started up to 2 s late) */
  char t[96];
  int sq = httpd_typed(S.seqKnown ? S.seq : 0, t, sizeof t);
  if (!S.seqKnown) {
    S.seqKnown = 1;
    S.seq = sq;
    return;
  } /* what was typed before this visit stays out */
  if (sq > S.seq) {
    S.seq = sq;
    S.phone = 1;
    app_glow_kick();
    snprintf(S.q, sizeof S.q, "%.*s", QMAX, t);
    qAt = app_now();
    qLogged = 0;
    S.livePending = 0;
    if (!from_memory()) {
      live();
      cat_now();
    }
  }
}
/* Search opened: one small request to IMDb and to each searching addon's host, so the lookup and the TLS handshake are
   done before the first letter (the workers share DNS answers and TLS sessions). At most once a minute */
static void warm_done(int st, const unsigned char *b, size_t n, void *ud) {
  (void)st;
  (void)b;
  (void)n;
  (void)ud;
}
static void warm_hosts(void) {
  static double at = -100;
  if (app_now() - at < 60)
    return;
  at = app_now();
  net_get_bg("https://v3.sg.media-imdb.com/suggestion/a/a.json", 5000, warm_done,
             NULL); /* (on the previews' lane: never ahead of a query) */
  static CatalogDef d[NCAT];
  int n = sb_search_defs("a", d, NCAT);
  char seen[8][128];
  int ns = 0;
  for (int i = 0; i < n && ns < 8; i++) {
    const char *h = strstr(d[i].path, "://");
    if (!h)
      continue;
    h += 3;
    size_t L = strcspn(h, "/");
    if (L >= 128)
      continue;
    int dup = 0;
    for (int k = 0; k < ns; k++)
      if (strlen(seen[k]) == L && !strncmp(seen[k], h, L))
        dup = 1;
    if (dup)
      continue;
    snprintf(seen[ns++], 128, "%.*s", (int)L, h);
    char u[ADDON_URL_MAX];
    const char *c = strstr(d[i].path, "/catalog/"), *q = strchr(d[i].path, '?');
    snprintf(u, sizeof u, "%.*s/manifest.json%s",
             c   ? (int)(c - d[i].path)
             : q ? (int)(q - d[i].path)
                 : (int)strlen(d[i].path),
             d[i].path, q ? q : "");
    net_get_bg(u, 5000, warm_done, NULL);
  }
}
static void enter(const void *p) {
  (void)p;
  warm_hosts();
  S.zone = (S.zone == 2 && S.items.n) ? 2 : 0;
  timer_start(&S.in, 0.42f);
  results_draw_state();
  S.typedAt = app_now() - 0.8;
  phone_ask();
}
static void leave(void) {} /* Search keeps its query and results for when you come back */
static const Item *focused(void) {
  return S.zone == 2 && S.ri < S.items.n ? &S.items.items[S.ri] : NULL;
}
static int key(int k) {
  int rows = rows_of(), C = SGC;
  int z0 = S.zone, kr0 = S.kr, kc0 = S.kc, si0 = S.si, ri0 = S.ri;
  if (kbTyped && k == K_OK && S.zone == 0) {
    kbTyped = 0;
    if (S.livePending) {
      S.livePending = 0;
      live();
    }
    cat_now();
    if (S.items.n) {
      S.zone = 2;
      S.ri = 0;
    }
    return 1;
  }
  if (k != K_OK)
    kbTyped = 0;
  if (S.zone == 0) {
    /* the keys keep their left-to-right order in every language, so the arrows move the way they look; the side
       toward the results is the right (the left in a right-to-left language, where the keyboard sits on the right) */
    int rtl = app_rtl(), vk = rtl ? app_mirror_key(k) : k, last = search_key_row_len(S.kr) - 1;
    int out = rtl ? (vk == K_LEFT && S.kc == 0) : (vk == K_RIGHT && S.kc == last);
    float x, y, w;
    search_key_pos(key_at(S.kr, S.kc), &x, &y, &w);
    float mx = x + w / 2;
    if (out) {
      if (S.nsug) {
        S.zone = 1;
        S.si = 0;
      } else if (S.items.n) {
        S.zone = 2;
        S.ri = 0;
      }
    } else if (vk == K_LEFT) {
      if (S.kc > 0)
        S.kc--;
    } else if (vk == K_RIGHT) {
      if (S.kc < last)
        S.kc++;
    } else if (k == K_UP) {
      if (S.kr > 0) {
        S.kr--;
        S.kc = key_near(S.kr, mx);
      } else if (S.kr == 0 && plat_voice_available() && mx >= 9 * SEARCH_KPITCH + SEARCH_KW - 2.5f * SEARCH_KPITCH) {
        S.kr = -1; /* from the keys under it, the microphone beside the query box */
        S.kc = 0;
      } else {
        topnav_focus();
        return 1;
      }
    } else if (k == K_DOWN) {
      if (S.kr < rows) {
        S.kr++;
        S.kc = key_near(S.kr, mx);
      }
    } else if (k == K_OK)
      type_key(key_at(S.kr, S.kc));
    else if (k == K_BACK) {
      if (S.kr == -1 || !plat_voice_available())
        return 0; /* on the microphone (or none here): Back leaves Search, as it always did */
      S.kr = -1; /* from any key: Back is one press to the microphone (and the next Back leaves) */
      S.kc = 0;
    }
    if (k != K_OK && z0 == S.zone && kr0 == S.kr && kc0 == S.kc)
      nudge_start(&S.nudge, k); /* the key with its ring */
  } else if (S.zone == 1) {
    if (k == K_LEFT) {
      if (S.si > 0)
        S.si--;
      else
        S.zone = 0;
    } else if (k == K_RIGHT) {
      if (S.si < S.nsug - 1)
        S.si++;
    } else if (k == K_DOWN) {
      if (S.items.n) {
        S.zone = 2;
        S.ri = 0;
      }
    } else if (k == K_UP) {
      topnav_focus();
      return 1;
    } else if (k == K_OK) {
      snprintf(S.q, sizeof S.q, "%.*s", QMAX, S.sug[S.si]);
      qAt = app_now();
      qLogged = 0;
      S.livePending = 0;
      if (!from_memory()) {
        live();
        cat_now();
      }
    } else if (k == K_BACK) {
      S.zone = 0;
      return 1;
    }
    if (k != K_OK && z0 == S.zone && si0 == S.si)
      nudge_start(&S.nudge, k);
  } else {
    int r = S.ri / C, c = S.ri % C;
    if (k == K_LEFT) {
      if (c > 0)
        S.ri--;
      else
        S.zone = 0;
    } else if (k == K_RIGHT) {
      if (c < C - 1 && S.ri < S.items.n - 1)
        S.ri++;
    } else if (k == K_UP) {
      if (r > 0)
        S.ri -= C;
      else if (S.nsug)
        S.zone = 1;
    } else if (k == K_DOWN) {
      if (S.ri + C < S.items.n)
        S.ri += C;
      else if (r < (S.items.n - 1) / C)
        S.ri = S.items.n - 1;
    } else if (k == K_OK) {
      app_open_item(&S.items.items[S.ri]);
      return 1;
    } else if (k == K_BACK) {
      S.zone = 0;
      return 1;
    }
    if (z0 == S.zone && ri0 == S.ri)
      nudge_start(&S.nudge, k);
  }
  return 1;
}
static void key_rect(int ki, float *x, float *y, float *w) {
  search_key_pos(ki, x, y, w);
  *x += app_rtl() ? SB_W - LEFT_X - 552 : LEFT_X;
  *y += TOP_Y + 76 + 18; /* (on the right in a right-to-left language, the keys in the same order) */
}
/* the text art of the results around the focus, for their pages (drawn there at 520x175): ready when one opens */
static void logos_ahead(void) {
  static double at0;
  double now = app_now();
  if (now - at0 < 0.5 || S.zone != 2)
    return;
  at0 = now;
  for (int i = S.ri - SGC; i <= S.ri + SGC; i++) {
    if (i < 0 || i >= S.items.n)
      continue;
    char lu[512];
    sb_logo_of(&S.items.items[i], lu, sizeof lu);
    if (lu[0])
      img_prefetch_pri(lu, 520, 175);
  }
}
static void tick(float dt) {
  {
    static unsigned seen;
    unsigned h = httpd_hits();
    if (h != seen) {
      if (seen && SCR == SCR_SEARCH)
        app_glow_kick();
      seen = h;
    }
  } /* the phone opened the page: the glows feel it */
  logos_ahead();
  timer_tick(&S.in, dt);
  timer_tick(&S.gridIn, dt);
  nudge_tick(&S.nudge, dt);
  tween_tick(&S.kfx, dt);
  tween_tick(&S.caretX, dt);
  tween_tick(&S.kfy, dt);
  tween_tick(&S.kfw, dt);
  tween_tick(&S.sugX, dt);
  ring_tick(&S.ring, dt);
  tween_tick(&S.gridY, dt);
  if (S.livePending && app_now() >= S.liveAt) {
    S.livePending = 0;
    live();
  }
  if (S.catPending && app_now() >= S.catAt) {
    S.catPending = 0;
    cat_go();
  }
  if (S.aiPending && !S.catPending && app_now() >= S.aiAt) {
    int out = !S.topDone; /* the quick answers first (they tell whether it is needed), 3 s at most */
    for (int c = 0; c < 2 && c < S.ncat; c++)
      out |= !S.catDone[c];
    if (!out || app_now() >= S.aiAt + 3) {
      S.aiPending = 0;
      ai_go();
    }
  }
  phone_tick();
  voice_tick();
  page_more();
  int act = !topNav.active;
  float x, y, w;
  key_rect(key_at(S.kr, S.kc), &x, &y, &w);
  if (!S.kfShown) {
    tween_set(&S.kfx, x);
    tween_set(&S.kfy, y);
    tween_set(&S.kfw, w);
    S.kfShown = 1;
  } else {
    tween_to(&S.kfx, x, 0.14f, EASE_OUT);
    tween_to(&S.kfy, y, 0.14f, EASE_OUT);
    tween_to(&S.kfw, w, 0.14f, EASE_OUT);
  }
  int row = S.ri / SGC;
  if (!app_scroll_hold())
    tween_to(&S.gridY, -(row > 1 ? (row - 1) * SROWH : 0), 0.3f,
             EASE_OUT); /* (a desktop's hover: the results stay put) */
  if (act && S.zone == 2 && S.ri < S.items.n) {
    float gx = (app_rtl() ? SB_W - RIGHT_X - 236 - (S.ri % SGC) * 272 : RIGHT_X + (S.ri % SGC) * 272),
          gy = row * SPITCH;
    ring_to(&S.ring, gx, gy, 0);
  } else
    ring_hide(&S.ring);
}
/* a description typed (three words or more, and no title has them): 1 its addons are still at it, 2 they failed */
static int ai_state(void) {
  if (search_words(S.askedQ) < 3 || strcmp(S.askedQ, S.q))
    return 0;
  if (S.items.n && search_tier(S.items.items[0].name, S.items.items[0].metaLine, S.askedQ, SR_ADDON) < 2)
    return 0;
  int n = 0, busy = S.aiPending, bad = 0;
  for (int c = 0; c < S.ncat; c++)
    if (S.defs[c].ai) {
      n++;
      busy |= !S.catDone[c];
      bad += S.catFail[c];
    }
  return !n ? 0 : busy ? 1 : bad == n ? 2 : 0;
}
static void ptr_off(void) {
  topnav_leave();
}
static void key_focus(int ki, int b) {
  (void)b;
  int kr, kc;
  search_key_rc(ki, &kr, &kc);
  ptr_off();
  if (S.zone != 0 || S.kr != kr || S.kc != kc) {
    S.zone = 0;
    S.kr = kr;
    S.kc = kc;
  }
}
static void sug_focus(int i, int b) {
  (void)b;
  ptr_off();
  if (S.zone != 1 || S.si != i) {
    S.zone = 1;
    S.si = i;
  }
}
static void res_focus(int i, int b) {
  (void)b;
  ptr_off();
  if (S.zone != 2 || S.ri != i) {
    S.zone = 2;
    S.ri = i;
  }
}
/* The small dark pill on a result's poster that says what kind it is (drawn by the app from the result's type;
   other types get none). Drawn inside the card's lift, so the focused card's growth carries it. */
void search_type_badge(const char *type, float x, float y, float h, int px) {
  const char *lb = !strcmp(type, "movie")     ? "Movie"
                   : !strcmp(type, "series")  ? "TV"
                   : !strcmp(type, "youtube") ? "YouTube"
                                              : NULL;
  if (!lb)
    return;
  float w = text_width(lb, px, 700, 0) + px * 1.4f;
  gfx_rrect(x, y, w, h, h / 2, BLACK_A(185));
  text_draw(lb, x + w / 2, y + h / 2 - text_line_height(px) / 2.0f, px, 700, WHITE_A(245), 0, w, ALIGN_CENTER);
}
static void draw(void) {
  int rtl = app_rtl();
  float ia = ease_apply(EASE_CSS_EASE, timer_x(&S.in)), iy = 22 * (1 - ia);
  int act = !topNav.active;
  gfx_opacity_push(S.in.on ? ia : 1);
  gfx_offset_push(0, S.in.on ? iy : 0); /* the pieces rise in; the grid only fades (its own scroll stays) */
  /* the query box */
  float qw =
      552 - (plat_voice_available() ? SEARCH_MICW + SEARCH_MICGAP : 0); /* the microphone sits right of the box */
  float qx = rtl ? SB_W - LEFT_X - 552 : LEFT_X,
        qy = TOP_Y; /* (the keys keep their order in every language: the box is at the left of the panel) */
  gfx_rrect(qx, qy, qw, 76, 20, WHITE_A(18));
  gfx_ring(qx, qy, qw, 76, 20, 1, WHITE_A(26));
  icon_draw("search_box", rtl ? qx + qw - 24 - 32 : qx + 24, qy + 22, 32, WHITE_A(153));
  float tx = rtl ? qx + qw - 24 - 32 - 16 : qx + 24 + 32 + 16, th = text_line_height(32);
  /* the text cursor: rounded, gliding to where the next letter goes, solid while typing, else a soft slow breath */
  float cw = 0;
  const char *shown = S.q; /* a long one: its end, where the typing is */
  if (text_width(shown, 32, 600, 0) > qw - 120)
    for (shown++; *shown && (((unsigned char)*shown & 0xc0) == 0x80 || text_width(shown, 32, 600, 0) > qw - 120);)
      shown++;
  if (S.q[0])
    cw = text_draw(shown, tx, qy + (76 - th) / 2, 32, 600, WHITE_A(255), 0, qw - 120, rtl ? ALIGN_RIGHT : ALIGN_LEFT);
  else
    text_draw(T("Search films and series"), rtl ? tx - 14 : tx + 14, qy + (76 - th) / 2, 32, 500, WHITE_A(133), 0,
              qw - 120, rtl ? ALIGN_RIGHT : ALIGN_LEFT);
  {
    float want = S.q[0] ? cw + 4 : 0;
    if (S.caretX.to != want) {
      if (!S.caretSeen)
        tween_set(&S.caretX, want);
      else
        tween_to(&S.caretX, want, 0.12f, EASE_OUT);
      S.caretAt = app_now();
    }
    S.caretSeen = 1;
    double since = app_now() - S.caretAt;
    float ca = since < 0.6 ? 1 : 0.35f + 0.65f * (0.5f + 0.5f * cosf((float)((since - 0.6) * 6.2832 / 1.1)));
    float cx = rtl ? tx - S.caretX.v - 3 : tx + S.caretX.v;
    gfx_rrect(cx, qy + 20, 3, 36, 1.5f, col_alpha(ACC2 | 0xff000000u, ca));
  }
  /* the keyboard: the accent block slides under the focused key */
  for (int i = 0; i < NK + 3 + (plat_voice_available() ? 1 : 0); i++) {
    float x, y, w;
    key_rect(i, &x, &y, &w);
    hit_add(x, y, w, 66, key_focus, NULL, i, 0);
    gfx_rrect(x, y, w, 66, 14, WHITE_A(15));
  } /* every key's plate, under the accent too: no hole where it glides to */
  if (act && S.zone == 0) {
    gfx_offset_push(nudge_x(&S.nudge), nudge_y(&S.nudge));
    gfx_rrect(S.kfx.v, S.kfy.v, S.kfw.v, 66, 14, ACC);
    gfx_offset_pop();
  }
  for (int i = 0; i < NK + 3 + (plat_voice_available() ? 1 : 0); i++) {
    float x, y, w;
    key_rect(i, &x, &y, &w);
    int f = act && S.zone == 0 && key_at(S.kr, S.kc) == i;
    float nx = f ? nudge_x(&S.nudge) : 0, ny = f ? nudge_y(&S.nudge) : 0;
    uint32_t fg = f ? ACC_FG : WHITE_A(219);
    if (i < NK) {
      char s[2] = { (char)(SKEYS[i] >= 'a' ? SKEYS[i] - 32 : SKEYS[i]), 0 };
      text_draw(s, x + w / 2 + nx, y + (66 - text_line_height(28)) / 2 + ny, 28, 700, fg, 0, 0, ALIGN_CENTER);
    } else if (i == NK + 2)
      text_draw(T("Clear"), x + w / 2 + nx, y + (66 - text_line_height(24)) / 2 + ny, 24, 700, fg, 0.4f, w - 16,
                ALIGN_CENTER);
    else if (i == NK)
      text_draw(T("Space"), x + w / 2 + nx, y + (66 - text_line_height(24)) / 2 + ny, 24, 700, fg, 0.4f, w - 16,
                ALIGN_CENTER);
    else if (i == NK + 3)
      icon_draw("mic", x + w / 2 - 15 + nx, y + 18 + ny, 30, fg);
    else
      icon_draw("backspace", x + w / 2 - 15 + nx, y + 18 + ny, 30, fg);
  }
  /* the QR for typing on the phone, under the keyboard (the code only where the TV has a network address) */
  if (S.qrOk) {
    float qy = TOP_Y + 76 + 18 + (rows_of() + 1) * 74 + 30, qx = rtl ? SB_W - LEFT_X - 150 : LEFT_X;
    if (!qr_draw(S.qrUrl, qx, qy, 150, 14, 8))
      gfx_rrect(qx, qy, 150, 150, 14, WHITE_A(20));
    const char *t1 = T("Type on your phone"), *t2 = T("Scan with your phone's camera, then type there");
    float tw = 552 - 150 - 22, lh2 = 31;
    static int n2;
    static unsigned n2Lg;
    if (n2Lg != i18n_gen()) {
      n2Lg = i18n_gen();
      n2 = text_wrap_count(t2, tw, 3, 23, 400, 0);
    } /* once per language */
    float th = text_line_height(24) + 6 + n2 * lh2, ty = qy + 75 - th / 2, tx = rtl ? qx - 22 : qx + 150 + 22;
    text_draw(t1, tx, ty, 24, 700, WHITE_A(255), 0, tw, rtl ? ALIGN_RIGHT : ALIGN_LEFT);
    text_draw_wrapped(t2, tx, ty + text_line_height(24) + 6 + (lh2 - text_line_height(23)) / 2, tw, 3, 23, 400,
                      WHITE_A(191), 0, rtl ? ALIGN_RIGHT : ALIGN_LEFT, lh2);
  }
  /* the right side: hint, suggestions, the grid */
  float rx = rtl ? SB_W - RIGHT_X : RIGHT_X, ry = TOP_Y;
  int al = rtl ? ALIGN_RIGHT : ALIGN_LEFT;
  if (S.q[0] && !S.items.n && !S.final) { /* the loading line */
    float lx = rtl ? rx - 220 : rx, ly = ry + 14;
    gfx_rrect(lx, ly, 220, 3, 2, WHITE_A(31));
    gfx_clip_push(lx, ly, 220, 3);
    float ph = fmodf((float)app_now() / 1.1f, 1), p = ease_apply(EASE_IN_OUT, ph),
          sx = lx + 220 * 0.4f * (-1 + 3.5f * p);
    gfx_rrect_h(sx, ly, 44, 3, 2, col_alpha(ACC2, 0), ACC2);
    gfx_rrect_h(sx + 44, ly, 44, 3, 2, ACC2, col_alpha(ACC2, 0));
    gfx_clip_pop();
  } else if (S.drawn) {
    static char h[200], hq[QCAP];
    static int hn = -1;
    static unsigned hLg; /* the hint line: made when the query, the results or the language change */
    int ai = ai_state(), hs = ai == 1 ? 3 : ai == 2 ? 4 : S.items.n ? 1 : S.allFailed ? 2 : 0;
    if (hLg != i18n_gen() || hn != hs || strcmp(hq, S.q)) {
      hLg = i18n_gen();
      hn = hs;
      snprintf(hq, sizeof hq, "%s", S.q);
      if (!S.q[0])
        snprintf(h, sizeof h, "%s", T("Type to search films and series"));
      else if (hs == 2)
        snprintf(h, sizeof h, "%s", T("Search is unavailable right now. Try again in a moment"));
      else if (hs == 3)
        snprintf(h, sizeof h, "%s", T("Looking for what you described…"));
      else if (hs == 4)
        snprintf(h, sizeof h, "%s", T("Search by description isn’t answering right now. Titles still work"));
      else
        snprintf(h, sizeof h, "%s", T1(S.items.n ? "Results for “{q}”" : "No results for “{q}”", "q", S.q));
    }
    text_draw(h, rx, ry, 24, 600, WHITE_A(191), 0, GRID_W, al);
  }
  ry += text_line_height(24) + 18;
  if (S.nsug) {
    float cx = 0, xs[6], ws[6];
    static char sw[6][128];
    static float swW[6]; /* each suggestion measured once */
    for (int i = 0; i < S.nsug; i++) {
      if (strcmp(sw[i], S.sug[i])) {
        snprintf(sw[i], sizeof sw[i], "%s", S.sug[i]);
        swW[i] = text_width(S.sug[i], 24, 600, 0);
      }
      ws[i] = swW[i] + 40;
      if (ws[i] > 340)
        ws[i] = 340;
      xs[i] = cx;
      cx += ws[i] + 12;
    }
    float want = S.sugX.v;
    if (S.zone == 1) {
      float L = xs[S.si] + want;
      if (L < 0)
        want -= L;
      else if (L + ws[S.si] > GRID_W)
        want -= L + ws[S.si] - GRID_W;
    }
    tween_to(&S.sugX, want, 0.25f, EASE_OUT); /* the focused one whole */
    gfx_clip_push(rtl ? rx - GRID_W : rx, ry, GRID_W, 60);
    for (int i = 0; i < S.nsug; i++) {
      int f = act && S.zone == 1 && i == S.si;
      float x = rtl ? rx - xs[i] - S.sugX.v - ws[i] : rx + xs[i] + S.sugX.v, h = 20 + text_line_height(24);
      float nx = f ? nudge_x(&S.nudge) : 0;
      hit_add(x, ry, ws[i], h, sug_focus, NULL, i, 0);
      gfx_rrect(x + nx, ry, ws[i], h, 24, f ? WHITE_A(255) : WHITE_A(18));
      text_draw(S.sug[i], x + 20 + nx, ry + 10, 24, 600, f ? RGB(17, 17, 17) : WHITE_A(209), 0, ws[i] - 40, ALIGN_LEFT);
    }
    gfx_clip_pop();
    ry += 60;
  }
  gfx_offset_pop();
  gfx_offset_push(0, 0); /* the grid: no rise, it only fades in with the screen */
  float gy = ry + 10;
  gfx_clip_push(rtl ? rx - GRID_W - 22 : rx - 22, gy - 8, GRID_W + 44, 828); /* (room for the focused poster to grow) */
  float ga = S.gridIn.on ? 1 - powf(1 - timer_x(&S.gridIn), 2) : 1;
  gfx_opacity_push(ga);
  gfx_offset_push(nudge_x(&S.nudge) * (S.zone == 2), nudge_y(&S.nudge) * (S.zone == 2) + gy + 12 + S.gridY.v);
  int fi = act && S.zone == 2 && S.ri < S.items.n ? S.ri : -1;
  float hp = app_hold_progress();
  for (int pass = 0; pass < 2; pass++)
    for (int i = 0; i < S.items.n; i++) {
      if ((i == fi) != pass)
        continue; /* the focused poster last, over its neighbours as it grows */
      int row = i / SGC;
      float x = rtl ? SB_W - RIGHT_X - 236 - (i % SGC) * 272 : RIGHT_X + (i % SGC) * 272, y = row * SPITCH;
      const Item *it = &S.items.items[i];
      const TmdbLoc *L = tmdb_loc(it->type, it->id, 1); /* translated poster and name, in place when they land */
      const char *src = L && L->poster && L->poster[0] ? L->poster : i < SMAX ? S.pu[i] : "";
      unsigned long long lk = lift_key(&S, i);
      lift_begin(lk, pass, pass ? hp : 0, x, y, 236, 354, 16);
      GLuint t = src && *src ? img_get_shaped(src, 236, 354, 16, 0) : 0;
      if (t && i == 0 && (qLogged & 6) == 4) {
        qLogged |= 2;
        SSTAT("first poster on screen");
      }
      if (!t && (!src || !*src || img_shaped_failed(src, 236, 354, 16, 0)))
        ph_surface(x, y, 236, 354, 16);
      else
        ph_picture(t, x, y, 236, 354, 16, WHITE_A(255));
      search_type_badge(it->type, x + 10, y + 10, 28, 15);
      if (pass && hp > 0)
        hold_trace_draw(x, y, 236, 354, 16, ease_apply(EASE_IN_OUT, hp));
      lift_end(lk, x, y, 236, 354, 16);
      hit_add(x, y, 236, 354 + 12 + 32, res_focus, NULL, i, 0);
      text_draw(L && L->name && L->name[0] ? L->name : it->name, rtl ? x + 236 - 2 : x + 2, y + 354 + 12, 25, 600,
                pass ? WHITE_A(255) : WHITE_A(217), 0, 232, al);
    }

  gfx_offset_pop();
  gfx_opacity_pop();
  gfx_clip_pop();
  gfx_offset_pop();
  gfx_opacity_pop();
}
Screen searchScreen = { enter, leave, key, tick, draw, focused, NULL, text_in };

/* ---- phones (screens/phone_search.c): the same search, typed on the system's keyboard ---- */
const char *search_query(void) {
  return S.q;
}
void search_set_query(const char *q) {
  set_q(q ? q : "");
}
const ItemList *search_results(void) {
  return &S.items;
}
int search_busy(void) {
  return S.q[0] && (S.livePending || S.catPending || S.aiPending || S.loading);
}
int search_sug_list(const char **out, int max) {
  int n = 0;
  for (int i = 0; i < S.nsug && n < max; i++)
    out[n++] = S.sug[i];
  return n;
}
void search_now(void) {
  if (S.livePending) {
    S.livePending = 0;
    live();
  }
  cat_now();
}
