#include "core/searchrank.h"
#include <stdio.h>
#include <string.h>

/* the plain letter of a two-byte Latin letter (U+00C0 to U+00FF), 0 when it has none */
static char latin(unsigned char b) {
  static const char F[] = "aaaaaaaceeeeiiiidnooooo\0ouuuuyts"; /* C3 80 to C3 9F, and the same letters small after it */
  if (b < 0x80 || b > 0xBF)
    return 0;
  if (b == 0xBF)
    return 'y';
  return F[(b - 0x80) & 31];
}
/* lower case, no accents, words with one space between; an apostrophe joins ("Schindler's": schindlers), any other sign
   parts. Letters of other scripts stay as they are */
static void plain(const char *s, char *out, size_t cap) {
  size_t o = 0;
  int gap = 0;
  for (const unsigned char *p = (const unsigned char *)s; *p && o + 6 < cap; p++) {
    unsigned char c = *p;
    char l = 0;
    if (c >= 'A' && c <= 'Z')
      l = (char)(c + 32);
    else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))
      l = (char)c;
    else if (c == 0xC3 && p[1] && (l = latin(p[1])))
      p++;
    else if (c == '\'')
      continue;
    else if (c == 0xE2 && p[1] == 0x80 && (p[2] == 0x99 || p[2] == 0x98)) { /* a curly apostrophe */
      p += 2;
      continue;
    } else if (c == 0xE2 && p[1] == 0x80 && p[2]) { /* a dash, an ellipsis, a quote */
      p += 2;
      gap = 1;
      continue;
    } else if (c >= 0x80)
      l = (char)c;
    else {
      gap = 1;
      continue;
    }
    if (gap && o)
      out[o++] = ' ';
    gap = 0;
    out[o++] = l;
  }
  out[o] = 0;
}
static void squeeze(const char *s, char *out) { /* the spaces out */
  for (; *s; s++)
    if (*s != ' ')
      *out++ = *s;
  *out = 0;
}
static const char *past_article(const char *s) {
  return !strncmp(s, "the ", 4) ? s + 4 : !strncmp(s, "a ", 2) ? s + 2 : !strncmp(s, "an ", 3) ? s + 3 : s;
}
static int word_starts(const char *name, const char *w, size_t L) { /* a word of the name begins with w */
  for (const char *p = name; *p;) {
    if (!strncmp(p, w, L))
      return 1;
    p = strchr(p, ' ');
    if (!p)
      return 0;
    p++;
  }
  return 0;
}
int search_words(const char *q) {
  char p[256];
  plain(q, p, sizeof p);
  int n = *p != 0;
  for (const char *s = p; *s; s++)
    n += *s == ' ';
  return n;
}
int search_tier(const char *name, const char *year, const char *q, int source) {
  char n[256], k[256], ns[256], ks[256];
  plain(name, n, sizeof n);
  plain(q, k, sizeof k);
  int rest = source == SR_AI ? 2 : source == SR_IMDB ? 3 : 4;
  if (!*k || !*n)
    return rest;
  squeeze(past_article(n), ns);
  squeeze(past_article(k), ks);
  if (!strcmp(ns, ks))
    return 0;
  if (strlen(ks) >= 5 && strstr(ns, ks)) /* "spiderman": Spider-Man */
    return 1;
  int titled = 0;
  for (const char *p = k; *p;) {
    size_t L = strcspn(p, " ");
    int yr = year && L == 4 && !strncmp(year, p, 4);
    if (word_starts(n, p, L))
      titled = 1;
    else if (!yr)
      return rest;
    p += L;
    while (*p == ' ')
      p++;
  }
  return titled ? 1 : rest;
}
