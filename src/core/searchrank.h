/* How well a title answers what was typed in Search (no network, no drawing: tests/search). */
#ifndef SB_SEARCHRANK_H
#define SB_SEARCHRANK_H
/* where a result came from */
enum { SR_IMDB = 0, SR_AI, SR_ADDON };
#define SR_TIERS 5 /* what search_tier gives: 0 to 4 */
/* the smaller, the higher in the results: 0 the title itself ("matrix": The Matrix), 1 a title with every word typed
   ("charlie brown": A Charlie Brown Christmas), 2 a pick of an addon that understands descriptions, 3 IMDb's other
   suggestions, 4 the rest. Accents, capitals and punctuation do not count; year (or NULL): "1999" typed matches it */
int search_tier(const char *name, const char *year, const char *q, int source);
int search_words(const char *q); /* the words typed */
#endif
