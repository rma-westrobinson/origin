package tv.stremioorigin.app;
import android.content.Context;
import androidx.media3.common.*;
import androidx.media3.common.audio.AudioProcessor;
import androidx.media3.datasource.DefaultDataSource;
import androidx.media3.exoplayer.*;
import androidx.media3.exoplayer.audio.*;
import androidx.media3.exoplayer.source.DefaultMediaSourceFactory;
import androidx.test.platform.app.InstrumentationRegistry;
import org.junit.*;
import java.nio.*;
public class SoundTest {
  static class R { String err = ""; boolean sup; double pl, pr; long pos; int ch, retries; }
  /* mode 0: to the TV; 1: headphones; 2: an output that refuses more than two channels, not known beforehand; 3: headphones connected during the film */
  R play(String f, int mode) throws Exception {
    R r = new R(); var in = InstrumentationRegistry.getInstrumentation(); Context app = in.getTargetContext(); ExoPlayer[] p = new ExoPlayer[1];
    in.runOnMainSync(() -> { SbSound.plain = false; SbSound.headphones = mode == 1;
      TeeAudioProcessor tee = new TeeAudioProcessor(new TeeAudioProcessor.AudioBufferSink() {
        public void flush(int sr, int ch, int enc) { if (ch != r.ch) r.pl = r.pr = 0; r.ch = ch; }
        public void handleBuffer(ByteBuffer b) { ShortBuffer s = b.order(ByteOrder.LITTLE_ENDIAN).asShortBuffer(); int i = 0; while (s.hasRemaining()) { double v = Math.abs(s.get()) / 32768.0; int c = i++ % r.ch; if (c == 0) r.pl = Math.max(r.pl, v); if (c == 1) r.pr = Math.max(r.pr, v); } } });
      DefaultRenderersFactory rf = new DefaultRenderersFactory(app) {
        @Override protected AudioSink buildAudioSink(Context c, boolean fl, boolean pp) {
          return new SbSound.Out(new DefaultAudioSink.Builder(c).setAudioProcessors(new AudioProcessor[] { new SbSound.Mix(), tee }).build()) {
            @Override public void configure(Format g, int n, int[] o) throws ConfigurationException {
              if (mode == 2 && g.channelCount > 2 && !SbSound.stereo()) throw new ConfigurationException("refused", g); super.configure(g, n, o); } }; } }
        .setEnableDecoderFallback(true).setExtensionRendererMode(DefaultRenderersFactory.EXTENSION_RENDERER_MODE_ON);
      p[0] = new ExoPlayer.Builder(app, rf).setMediaSourceFactory(new DefaultMediaSourceFactory(new DefaultDataSource.Factory(app))).build();
      p[0].addListener(new Player.Listener() { @Override public void onPlayerError(PlaybackException e) {
        if (String.valueOf(e.getMessage()).contains("AudioRenderer") && !SbSound.plain) { SbSound.plain = true; r.retries++; p[0].prepare(); } else r.err = e.getErrorCodeName() + " " + e.getMessage(); } });
      p[0].setMediaItem(MediaItem.fromUri("asset:///" + f)); p[0].prepare(); p[0].play(); });
    Thread.sleep(3500);
    if (mode == 3) in.runOnMainSync(() -> { SbSound.headphones = true; p[0].stop(); p[0].prepare(); });
    Thread.sleep(3000);
    in.runOnMainSync(() -> { r.pos = p[0].getCurrentPosition();
      for (Tracks.Group g : p[0].getCurrentTracks().getGroups()) if (g.getType() == C.TRACK_TYPE_AUDIO) r.sup = g.isTrackSupported(0) && g.isTrackSelected(0); p[0].release(); });
    System.out.println("RESULT mode=" + mode + " " + f + " playable=" + r.sup + " ch=" + r.ch + " L=" + r.pl + " R=" + r.pr + " retries=" + r.retries + " pos=" + r.pos + " err=" + r.err);
    return r;
  }
  @Test public void sound() throws Exception {
    boolean bad = false;
    for (String f : new String[] { "dts.mkv", "dtshdma.mkv", "truehd.mkv", "ac3.mkv", "aac.mkv", "stereo.mkv" })
      for (int m = 0; m < 4; m++) { R r = play(f, m); boolean two = m > 0 || f.equals("stereo.mkv");
        if (!r.sup || !r.err.isEmpty() || r.pl < 0.005 || r.pr < 0.005 || (two ? r.ch != 2 : r.ch < 6) || r.pos < 4000) { bad = true; System.out.println("RESULT   ^ BAD"); } }
    float[] g = SbSound.Mix.side(6, true); System.out.println("RESULT mix51L " + java.util.Arrays.toString(g) + " 71R " + java.util.Arrays.toString(SbSound.Mix.side(8, false)) + " onHeadphones=" + SbSound.onHeadphones(InstrumentationRegistry.getInstrumentation().getTargetContext()));
    Assert.assertFalse(bad);
  }
}
