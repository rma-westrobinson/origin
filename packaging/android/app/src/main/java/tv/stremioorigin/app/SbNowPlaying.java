package tv.stremioorigin.app;

import android.app.PendingIntent;
import android.content.Context;
import android.content.Intent;
import android.media.AudioAttributes;
import android.media.MediaMetadata;
import android.media.session.MediaSession;
import android.media.session.PlaybackState;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.util.Log;

import java.nio.charset.StandardCharsets;
import java.util.concurrent.atomic.AtomicInteger;

/* What the film that plays tells Android: a MediaSession with its title, episode, place and length. Google TV passes the
   session on to its Cast receiver, so a phone, Google Home and Home Assistant's Google Cast integration see the title.
   Play, pause, seek and stop from there come back to the player. The C side (src/platform/android/nowplaying_android.c)
   reports four times a second from SDL's thread; the session lives on the main thread and is only touched on a change.
   There is a session only while a film is open and the app is on screen. It is made, given its title and state, and
   only then switched on: a receiver that looks once, at the start, must not find it empty. */
public final class SbNowPlaying {
    static final String TAG = "StremioOrigin";
    static final Handler ui = new Handler(Looper.getMainLooper());
    /* as player_now_card (src/screens/player.h) */
    static final int NONE = 0, LOADING = 1, PLAYING = 2, PAUSED = 3, ENDED = 4;
    static final int CMD_PAUSE = 1, CMD_PLAY = 2, CMD_SEEK = 3, CMD_STOP = 4;   // as player_cast (src/screens/player.h)

    static final class Now {
        final String title, sub; final int state; final double pos, dur; final float rate; final long at;
        Now(String t, String s, int st, double p, double d, float r, long a) { title = t; sub = s; state = st; pos = p; dur = d; rate = r; at = a; }
        double expected(long now) { return state == PLAYING ? pos + (now - at) / 1000.0 * rate : pos; }
        boolean sameFilm(Now o) { return o != null && title.equals(o.title) && sub.equals(o.sub) && Math.abs(dur - o.dur) < 1; }
    }
    static final Now NOTHING = new Now("", "", NONE, 0, 0, 1, 0);

    // on SDL's thread
    static Now told = NOTHING;
    // from the main thread to SDL's: one command at a time, the newest wins
    static final AtomicInteger cmd = new AtomicInteger();
    static volatile double seekTo;
    // on the main thread
    static MediaSession session;
    static Now want = NOTHING, shown = NOTHING;
    static boolean hidden;

    /* from C: what plays now (title and sub in UTF-8). Answers the command waiting for the player, 0 for none */
    public static int update(byte[] title, byte[] sub, int state, double pos, double dur) {
        long t = SystemClock.elapsedRealtime();
        String ti = title == null ? "" : new String(title, StandardCharsets.UTF_8), su = sub == null ? "" : new String(sub, StandardCharsets.UTF_8);
        Now n = state <= NONE || state > ENDED || ti.isEmpty() ? NOTHING : new Now(ti, su, state, Math.max(0, pos), Math.max(0, dur), SbPlayer.rate, t);
        // told again on a change, and when the place is not where the last report leads (a seek, a stall)
        if (n.state != told.state || n.rate != told.rate || (n != NOTHING && (!n.sameFilm(told) || Math.abs(n.pos - told.expected(t)) > 1.5))) {
            told = n;
            ui.post(() -> { want = n; apply(); });
        }
        return cmd.getAndSet(0);
    }
    public static double seekPos() { return seekTo; }

    /* the activity left the screen or came back (MainActivity): SDL's thread sleeps while it is away, so it is done here */
    static void setHidden(boolean h) { hidden = h; apply(); }
    static void release() { want = NOTHING; apply(); }

    static void apply() {
        try {
            if (hidden || want.state == NONE) { drop(); return; }
            boolean fresh = session == null;
            if (fresh) make();
            if (fresh || !want.sameFilm(shown)) session.setMetadata(metadata(want));
            session.setPlaybackState(playback(want));
            if (fresh) session.setActive(true);   // last: its title and state are there by now
            shown = want;
        } catch (RuntimeException e) { Log.w(TAG, "now playing", e); drop(); }   // (never the film's problem)
    }
    static void drop() {
        shown = NOTHING; cmd.set(0);
        MediaSession s = session; session = null;
        if (s != null) { s.setActive(false); s.release(); }
    }
    @SuppressWarnings("deprecation")
    static void make() {
        Context c = SbPlayer.ctx;
        session = new MediaSession(c, "Origin");
        session.setFlags(MediaSession.FLAG_HANDLES_MEDIA_BUTTONS | MediaSession.FLAG_HANDLES_TRANSPORT_CONTROLS);   // (implied from Android 8 on)
        session.setPlaybackToLocal(new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA).setContentType(AudioAttributes.CONTENT_TYPE_MOVIE).build());
        session.setSessionActivity(PendingIntent.getActivity(c, 0, new Intent(c, MainActivity.class).addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP), PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT));
        session.setCallback(new MediaSession.Callback() {
            @Override public void onPlay() { cmd.set(CMD_PLAY); }
            @Override public void onPause() { cmd.set(CMD_PAUSE); }
            @Override public void onStop() { cmd.set(CMD_STOP); }
            @Override public void onSeekTo(long ms) { seekTo = Math.max(0, ms) / 1000.0; cmd.set(CMD_SEEK); }
        }, ui);
    }
    static MediaMetadata metadata(Now n) {
        MediaMetadata.Builder b = new MediaMetadata.Builder()
            .putString(MediaMetadata.METADATA_KEY_TITLE, n.title)
            .putString(MediaMetadata.METADATA_KEY_DISPLAY_TITLE, n.title);
        if (!n.sub.isEmpty()) b.putString(MediaMetadata.METADATA_KEY_ARTIST, n.sub).putString(MediaMetadata.METADATA_KEY_DISPLAY_SUBTITLE, n.sub);
        if (n.dur > 0) b.putLong(MediaMetadata.METADATA_KEY_DURATION, (long) (n.dur * 1000));
        // (no poster: an addon's picture address can carry the account's own key, and every app with a controller would read it)
        return b.build();
    }
    static PlaybackState playback(Now n) {
        int st = n.state == PLAYING ? PlaybackState.STATE_PLAYING : n.state == PAUSED ? PlaybackState.STATE_PAUSED
            : n.state == ENDED ? PlaybackState.STATE_STOPPED : PlaybackState.STATE_BUFFERING;
        long can = PlaybackState.ACTION_PLAY | PlaybackState.ACTION_PAUSE | PlaybackState.ACTION_PLAY_PAUSE | PlaybackState.ACTION_STOP;
        if (n.dur > 0) can |= PlaybackState.ACTION_SEEK_TO;
        return new PlaybackState.Builder().setActions(can).setState(st, (long) (n.pos * 1000), n.state == PLAYING ? n.rate : 0f, n.at).build();
    }
}
