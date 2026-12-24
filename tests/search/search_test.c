/* The order of Search's results (core/searchrank.c). */
#include "core/searchrank.h"
#include <stdio.h>
static int bad;
static void is(const char *name, const char *year, const char *q, int src, int want) {
  int got = search_tier(name, year, q, src);
  if (got != want) {
    bad++;
    printf("FAIL \"%s\" for \"%s\": %d, not %d\n", name, q, got, want);
  }
}
int main(void) {
  is("The Matrix", "1999", "matrix", SR_IMDB, 0);
  is("The Matrix", "1999", "The Matrix ", SR_ADDON, 0);
  is("The Matrix Reloaded", "2003", "matrix", SR_IMDB, 1);
  is("The Matrix", "1999", "matrix 1999", SR_IMDB, 1);
  is("Titanic", "1999", "1999", SR_IMDB, 3);
  is("The Matrix", "1999", "movie with bullet dodge", SR_AI, 2);
  is("Dodge", "2017", "movie with bullet dodge", SR_ADDON, 4);
  is("A Charlie Brown Christmas", "1965", "charlie brown", SR_IMDB, 1);
  is("It's the Great Pumpkin, Charlie Brown", "1966", "charlie brown", SR_ADDON, 1);
  is("The Peanuts Movie", "2015", "charlie brown", SR_IMDB, 3);
  is("Spider-Man: Homecoming", "2017", "spiderman", SR_IMDB, 1);
  is("Spider-Man", "2002", "spider man", SR_IMDB, 0);
  is("Schindler\xe2\x80\x99s List", "1993", "schindlers list", SR_IMDB, 0);
  is("Am\xc3\xa9lie", "2001", "amelie", SR_ADDON, 0);
  is("It", "2017", "it", SR_ADDON, 0);
  is("The Other Woman", "2014", "her", SR_ADDON, 4);
  is("Anything", NULL, "", SR_IMDB, 3);
  is("", NULL, "x", SR_IMDB, 3);
  if (search_words("  movie with  bullet dodge ") != 4 || search_words(" ") != 0 || search_words("Matrix") != 1) {
    bad++;
    puts("FAIL words");
  }
  puts(bad ? "FAILED" : "search order: all right");
  return bad != 0;
}
