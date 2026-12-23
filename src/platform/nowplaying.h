/* What the film that plays tells the system (Android: a MediaSession, which Google TV passes on to Cast): its title,
   episode, place and length, and the system's play, pause, seek and stop given back to the player. A target that has it
   sets SB_NOWPLAYING in its target.h. */
#ifndef SB_NOWPLAYING_H
#define SB_NOWPLAYING_H
void nowplaying_tick(int away); /* every frame, on the app thread; away: the app is not on screen, nothing is told */
#endif
