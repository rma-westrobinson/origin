/* Android's now playing: the open film's title, episode and place to SbNowPlaying.java (a MediaSession) four times a
   second, and the command that waits there back to the player, through the calls a phone's remote uses. */
#include "platform/nowplaying.h"
#include "screens/player.h"
#include <SDL2/SDL.h>
#include <jni.h>
#include <stdio.h>
#include <string.h>

static jclass cls;
static jmethodID mUpdate, mSeekPos;

static int failed(JNIEnv *e) {
  if (!(*e)->ExceptionCheck(e))
    return 0;
  (*e)->ExceptionDescribe(e);
  (*e)->ExceptionClear(e);
  return 1;
}
static int ready(JNIEnv *e) {
  static int tried;
  if (cls)
    return 1;
  if (!e || tried)
    return 0;
  tried = 1;
  jclass c = (*e)->FindClass(e, "tv/stremioorigin/app/SbNowPlaying");
  if (failed(e) || !c)
    return 0;
  mUpdate = (*e)->GetStaticMethodID(e, c, "update", "([B[BIDD)I");
  if (failed(e) || !mUpdate)
    return 0;
  mSeekPos = (*e)->GetStaticMethodID(e, c, "seekPos", "()D");
  if (failed(e) || !mSeekPos)
    return 0;
  cls = (*e)->NewGlobalRef(e, c);
  (*e)->DeleteLocalRef(e, c);
  fprintf(stderr, "[media] now playing ready\n");
  return cls != NULL;
}
/* bytes, not NewStringUTF: a title can hold characters JNI's own UTF-8 has no form for */
static jbyteArray bytes(JNIEnv *e, const char *s) {
  jsize n = (jsize)strlen(s);
  jbyteArray a = (*e)->NewByteArray(e, n);
  if (a)
    (*e)->SetByteArrayRegion(e, a, 0, n, (const jbyte *)s);
  return a;
}
void nowplaying_tick(int away) {
  static Uint32 last;
  static int idle = 1;
  Uint32 t = SDL_GetTicks();
  if (away || (last && t - last < 250))
    return; /* (away: MainActivity takes the session down itself, this thread sleeps then) */
  last = t | 1;
  char title[256], sub[256];
  double pos, dur;
  int st = player_now_card(title, sizeof title, sub, sizeof sub, &pos, &dur);
  if (!st && idle)
    return; /* no film, and that was told */
  JNIEnv *e = (JNIEnv *)SDL_AndroidGetJNIEnv();
  if (!ready(e))
    return;
  jbyteArray a = bytes(e, title), b = bytes(e, sub);
  int cmd = (*e)->CallStaticIntMethod(e, cls, mUpdate, a, b, (jint)st, (jdouble)pos, (jdouble)dur);
  if (failed(e))
    cmd = 0;
  if (a)
    (*e)->DeleteLocalRef(e, a);
  if (b)
    (*e)->DeleteLocalRef(e, b);
  idle = !st;
  if (cmd < 1 || cmd > 4 || !st)
    return;
  double to = 0;
  if (cmd == 3) {
    to = (*e)->CallStaticDoubleMethod(e, cls, mSeekPos);
    if (failed(e))
      return;
    if (dur > 0 && to > dur)
      to = dur;
  }
  player_cast(cmd, to); /* 1 pause, 2 play, 3 seek, 4 stop */
}
