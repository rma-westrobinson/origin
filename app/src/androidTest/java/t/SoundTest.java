package t;
import android.content.Context;
import androidx.media3.common.*;
import androidx.media3.common.audio.AudioProcessor;
import androidx.media3.datasource.DefaultDataSource;
import androidx.media3.exoplayer.*;
import androidx.media3.exoplayer.analytics.AnalyticsListener;
import androidx.media3.exoplayer.audio.*;
import androidx.media3.exoplayer.source.DefaultMediaSourceFactory;
import androidx.test.platform.app.InstrumentationRegistry;
import org.junit.*;
import java.nio.*;
import java.util.concurrent.*;
public class SoundTest {
  static class R { String dec = "none", err = "", codec = ""; boolean sup; double peak; long pos; int ch; }
  R play(String f, int mode) throws Exception {
    R r = new R(); var in = InstrumentationRegistry.getInstrumentation(); Context app = in.getTargetContext(), test = in.getContext();
    ExoPlayer[] p = new ExoPlayer[1];
    in.runOnMainSync(() -> {
      TeeAudioProcessor tee = new TeeAudioProcessor(new TeeAudioProcessor.AudioBufferSink() {
        public void flush(int sr, int ch, int enc) { r.ch = ch; }
        public void handleBuffer(ByteBuffer b) { ShortBuffer s = b.order(ByteOrder.LITTLE_ENDIAN).asShortBuffer(); while (s.hasRemaining()) r.peak = Math.max(r.peak, Math.abs(s.get()) / 32768.0); } });
      DefaultRenderersFactory rf = new DefaultRenderersFactory(app) {
        @Override protected AudioSink buildAudioSink(Context c, boolean fl, boolean pp) { return new DefaultAudioSink.Builder(c).setAudioProcessors(new AudioProcessor[] { tee }).build(); } }
        .setEnableDecoderFallback(true).setExtensionRendererMode(mode);
      p[0] = new ExoPlayer.Builder(app, rf).setMediaSourceFactory(new DefaultMediaSourceFactory(new DefaultDataSource.Factory(test))).build();
      p[0].addAnalyticsListener(new AnalyticsListener() {
        @Override public void onAudioDecoderInitialized(EventTime t, String n, long a, long b) { r.dec = n; }
        @Override public void onPlayerError(EventTime t, PlaybackException e) { r.err = e.getErrorCodeName() + " " + e.getCause(); } });
      p[0].setMediaItem(MediaItem.fromUri("asset:///" + f)); p[0].prepare(); p[0].play(); });
    Thread.sleep(6000);
    in.runOnMainSync(() -> { r.pos = p[0].getCurrentPosition();
      for (Tracks.Group g : p[0].getCurrentTracks().getGroups()) if (g.getType() == C.TRACK_TYPE_AUDIO) { r.codec = g.getTrackFormat(0).sampleMimeType; r.sup = g.isTrackSupported(0) && g.isTrackSelected(0); }
      p[0].release(); });
    System.out.println("RESULT mode=" + mode + " " + f + " codec=" + r.codec + " playable=" + r.sup + " decoder=" + r.dec + " ch=" + r.ch + " peak=" + r.peak + " pos=" + r.pos + " err=" + r.err);
    return r;
  }
  @Test public void sound() throws Exception {
    boolean bad = false;
    for (String f : new String[] { "dts.mkv", "dtshdma.mkv", "truehd.mkv", "aac.mkv" }) {
      play(f, DefaultRenderersFactory.EXTENSION_RENDERER_MODE_OFF);
      R r = play(f, DefaultRenderersFactory.EXTENSION_RENDERER_MODE_ON);
      if (!r.sup || r.peak < 0.01 || !r.err.isEmpty()) bad = true;
    }
    Assert.assertFalse(bad);
  }
}
