/* The app: which screen is up, how screens change, the keys, the shared top bar, the backdrop,
   the accent colour, toasts. Screens are modules that register an enter/leave/key/tick/draw set. */
#ifndef SB_APP_H
#define SB_APP_H
#include <stdint.h>
#include "core/anim.h"
#include "core/stremio.h"

typedef enum {
  SCR_LOGIN = 0,
  SCR_HOME,
  SCR_DISC,
  SCR_LIB,
  SCR_DETAIL,
  SCR_SIM,
  SCR_SEARCH,
  SCR_SET,
  SCR_CAT,
  SCR_COL,
  SCR_N
} Scr;
typedef struct {
  void (*enter)(const void *params);
  void (*leave)(void);
  int (*key)(int k); /* 1 = handled (for Back: the screen stepped back inside itself) */
  void (*tick)(float dt);
  void (*draw)(void);
  const Item *(*focused)(void); /* the card under the highlight (hold OK opens its menu), or NULL */
  void (*open)(const Item *it); /* a short OK on that card (NULL = the default: resume or the title page) */
  void (*text)(const char *utf8); /* typed text (the sign-in fields) */
  int (*origin)(
      float *x,
      float *y); /* the centre of the focused element: the next screen grows out of it, Back shrinks toward it */
  void (*out)(
      float k); /* Back: the page drawn once more over the one it returns to, its entrance played backwards (k 0..1) */
  int (*menu)(
      void); /* a desktop's right button / menu key on the focused element: what holding OK does there (1), else 0 */
} Screen;

/* parameters for the title page */
typedef struct {
  Item it;
  int openStreams;
} DetailParams;

extern Scr SCR;
extern Screen *screens[SCR_N];
extern Screen *app_overlay;
void app_overlay_keep(Screen *s);
/* an overlay that draws something of its own while closed (an action's chip): drawn and ticked from now on */ /* a
                                                                                                                  sheet
                                                                                                                  or
                                                                                                                  menu
                                                                                                                  over
                                                                                                                  the
                                                                                                                  screen
                                                                                                                  (streams,
                                                                                                                  the
                                                                                                                  card
                                                                                                                  menu):
                                                                                                                  keys
                                                                                                                  go
                                                                                                                  there
                                                                                                                  first
                                                                                                                */
void app_init(void);
int app_away(void); /* the process is behind another app, hidden, minimised or screen-off */
void app_away_set(int away); /* platform lifecycle input; the transition is handled on the app thread */
int app_away_take_input_leave(void); /* 1 once, before queued input is filtered, for touch cleanup */
int app_away_take_leave(void); /* 1 once for each transition to away */
void app_away_tick(void); /* stop private playback once, before the away loop waits */
void app_register(Scr s, Screen *sc);
void app_go(Scr s, const void *params, int noStack);
void app_back(void);
void app_key(int k, int down, int repeat);
void app_text(const char *utf8);
void app_tick(float dt);
void app_draw(void);
void app_draw_under(void); /* the page under the sheets (for their glass): backdrop, screen, top bar */
float app_screen_alpha(void); /* the entrance fade of the current screen (0..1) */
int app_is_board(Scr s);
void app_open_item(const Item *it); /* resume where it was left, or the title page */
extern int (*app_resume_hook)(const Item *it); /* the player: 1 when it took the item */
extern void (*app_card_menu_hook)(const Item *it); /* the card menu */
extern void (*app_play_hook)(const Stream *s, const char *type, const char *id, const char *vid,
                             int fromStart); /* the player */
void app_play(const Stream *s, const char *type, const char *id, const char *vid, int fromStart);
void app_play_from_start(const Item *it);
void app_open_external(
    const char *url,
    const char *name); /* an addon's outside link: a stremio:///detail page here, else a code for the phone */
void app_refresh_boards(void); /* the library changed: the boards rebuild */
extern int app_splash_done;
void app_reveal_start(void); /* first launch: the page rises in once the splash goes */
float app_reveal_x(float delay, float dur); /* 0..1 of that entrance for a block with this delay (1 when none runs) */
int app_revealing(void);

/* frame */
float app_dt(void);
double app_now(void); /* seconds, monotonic */
unsigned app_frame(void);
void app_touch(void); /* a key arrived: idle timers restart */
void app_glow_kick(void);
/* the phone sent words: Search's glows surge and spring back */ /* bumps each time a new backdrop takes over */
float app_idle(void);
float app_trailer_idle(void);
/* seconds since a key other than OK (the background trailer's own idleness) */ /* seconds since the last key */
int app_rtl(void);
void app_occluder(float x, float y, float w,
                  float h); /* an opaque panel holding still: the backdrop is not drawn under it (next frame) */
void app_occluder_drop(
    void); /* it moves now: the backdrop under it from this frame on (no hole for the frame it takes) */
void app_rtl_hold(int on); /* app_rtl() answers 0 while on: a page drawn left to right for a mirrored picture */
int app_mirror_key(int k); /* Left<->Right in RTL */

/* the edge: a push that way and back, over the element's own place */
typedef struct {
  Timer1 t;
  float dx, dy;
} Nudge;
void nudge_start(Nudge *n, int k);
void nudge_tick(Nudge *n, float dt);
float nudge_x(const Nudge *n);
float nudge_y(const Nudge *n);

/* hold OK: 0..1 of the way to the card menu (the line that runs around the card) */
float app_hold_progress(void);
int app_key_held(void); /* the key being handled repeats a held one (screens glide instead of popping) */
int app_ok_down(void); /* OK is held down now (a sheet's own hold reads it) */
void app_clock_draw(float right, float y, float alpha); /* the pages' clock, its right edge at x (the player's too) */
float app_fs_button(
    float right, float cy); /* Windows: the fullscreen button, right edge at right; the room it takes (0 elsewhere) */
float app_hold_k(double since); /* 0..1 of a hold begun then, on the same clock as the card menu's line */

/* ---- the top bar ---- */
#define NAV_SEARCH 0 /* the bar reads Search, then the four tabs (as the page); the profile picture before them */
#define NAV_HOME 1
#define NAV_SHOWS 2 /* Shows and Movies: Discover's board, its titles of that kind (board_disc_type) */
#define NAV_MOVIES 3
#define NAV_ANIME 4 /* anime only (board_disc_type 4); a setting hides it (off by default) */
#define NAV_CATALOGUE 5 /* the collections and every addon catalogue (board_disc_type 3); a setting hides it */
#define NAV_LIB 6 /* My List */
#define NAV_SAVER 7 /* Android TV only: opens the Aerial Views preview on demand (not a page; nothing opens) */
#define NAV_SET 8 /* not an item: Settings (opened from the profile panel or the red key); its box is the picture's */
#define NAV_N 9
#define NAV_LAST NAV_SAVER /* the last word on the bar */
typedef struct {
  int idx, active;
  int want;
  double swAt;
  Nudge nudge;
  Tween px, pw, pill;
  float pillShown;
  float chipX[NAV_N], chipW[NAV_N];
  int laidOut;
} TopNav;
extern TopNav topNav;
int app_catalogue_on(void); /* the Catalogue tab is shown (Settings > Appearance) */
int app_anime_on(void); /* the Anime tab is shown (Settings > Appearance, off by default) */
void topnav_relayout(void); /* the bar's words changed (the Catalogue switch): laid out again */
void topnav_focus(void);
void topnav_leave(void); /* the content takes the focus (the pointer): the bar unlit */
void topnav_draw(void);
void topnav_tick(float dt);
void topnav_switch(int idx);
void app_color_key(int k); /* the remote's red (Settings, or the notice out) and green (Search) keys */
void app_open_settings(void); /* Settings (the profile panel's row) */
void app_profile_pic(float x, float y, float D, float r); /* the profile in use: its picture, or colour + initial */
int profpanel_open(void); /* the profile menu out of the picture (screens/profpanel.c); 0 when it cannot open */
float profpanel_k(void); /* 0 closed .. 1 open: the bar leaves its picture to the menu meanwhile */
int profpanel_is_open(void);

/* ---- the backdrop ---- */
void bg_set(const char *url, int delayMs,
            const char *alt); /* crossfades to the picture; alt = the poster when there is no backdrop */
void bg_clear(void);
void bg_draw(void);
void bg_tick(float dt);
void bg_set_mode(int detail); /* the shading: a title page shows more of the cover */
const char *bg_current(void);
void app_ambient_guide(int mode); /* the guide takes Settings' two glows for its page: 1 up, 2 fading out, 0 gone */
unsigned int
app_ambient_glass_tex(void); /* those glows, small, for glass over them (upside down, as targets are), 0 none */
void app_ambient_draw(void); /* ...and draws them over its base, once a frame */
unsigned
bg_glass_tex(float *alpha); /* the shown backdrop as drawn (upside down), 0 when none: the glass of the sheets */

/* ---- accent ---- */
extern uint32_t ACC, ACC2, ACC3, ACC_D, ACC_FG;
extern const char *ACCENT_KEYS[18];
void accent_apply(void); /* from the "accent" setting */
void accent_scope(const char *titleId, const char *poster,
                  const char *logo); /* dynamic modes: this title's colour (NULL = the default) */
void accent_tint_fetch(const char *id, const char *poster, const char *logo); /* ahead of time, for the focused card */
int accent_dynamic(void);
/* Sample colours and their foreground from the preview's poster and solid-colour logo. */
uint32_t accent_preview(const char *mode, const char *poster, uint32_t logo, uint32_t out[2]);
int accent_tint_of(const char *id, const char *poster, const char *logo,
                   uint32_t out[4]); /* a title's own accent: 1 ready, 0 being worked out */
uint32_t acc_a(float a); /* the accent with an alpha */

/* ---- the Magic Remote pointer ---- */
void app_pointer_move(float x, float y); /* layout units */
void app_pointer_button(int down, float x, float y);
void app_pointer_wheel(float dx, float dy);
void app_pointer_system(int show); /* the TV showed / hid its cursor */
int app_pointer_menu(float x, float y); /* a desktop's right button: the card menu there (1), or nothing to show (0) */
void app_menu_key(void); /* the keyboard's menu key: the focused card's menu */
int app_ptr_pressing(void); /* the OK being handled is the pointer's button, not a key */
int app_ptr_hold(void); /* the focus came from hovering (a desktop or a TV's pointer): rows keep their place */
int app_scroll_hold(void); /* a desktop: the focus came from hovering, the page keeps its scroll */
int app_ptr_over(float x, float y, float w, float h); /* the pointer is shown and inside that rectangle */
int app_ptr_hovers(void (*focus)(int, int),
                   int a); /* the pointer is over the element with that focus callback and first value */

/* ---- toast / notices ---- */
void toast(const char *msg, int ms, const char *key);
void exit_ask(void);
void app_quit(void);
int app_quitting(void);

/* the page colour */
#define PAGE RGB(30, 28, 42)
/* Stremio's own page background: linear-gradient(41deg, #0C0B11 0%, #1A173E 100%) (stremio-web styles.less) */
#define BG_GRAD_A RGB(12, 11, 17)
#define BG_GRAD_B RGB(26, 23, 62)
void app_bg_gradient(float alpha); /* the 41deg gradient over the whole layout, one quad */
#define UPD_DOT RGB(0xf2, 0xf2, 0xf2) /* an update waiting: a plain white dot, never a title's colour */
#endif
