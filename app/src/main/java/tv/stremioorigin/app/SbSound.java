package tv.stremioorigin.app;

import android.content.Context;
import android.media.AudioAttributes;
import android.media.AudioDeviceInfo;
import android.media.AudioManager;
import android.os.Build;
import androidx.annotation.NonNull;
import androidx.annotation.OptIn;
import androidx.media3.common.C;
import androidx.media3.common.Format;
import androidx.media3.common.MimeTypes;
import androidx.media3.common.audio.AudioProcessor;
import androidx.media3.common.audio.BaseAudioProcessor;
import androidx.media3.common.util.UnstableApi;
import androidx.media3.decoder.ffmpeg.FfmpegLibrary;
import androidx.media3.exoplayer.DefaultRenderersFactory;
import androidx.media3.exoplayer.audio.AudioSink;
import androidx.media3.exoplayer.audio.DefaultAudioSink;
import androidx.media3.exoplayer.audio.ForwardingAudioSink;
import java.nio.ByteBuffer;

/* The film's sound on its way out. To headphones, and after the sound failed once, everything is decoded here and mixed
   down to stereo: many can't take 5.1, 7.1 or an undecoded stream, and the film was then silent. DTS is always decoded
   here (FFmpeg): a TV that says it takes DTS may still not play it to what is connected to the TV. */
@OptIn(markerClass = UnstableApi.class)
final class SbSound {
    static volatile boolean headphones;   // the sound goes to headphones (or a Bluetooth speaker)
    static volatile boolean plain;        // the sound failed on this film: stereo, decoded here

    static boolean stereo() { return headphones || plain; }

    /* where the sound goes now */
    static boolean onHeadphones(Context c) {
        try {
            AudioManager am = (AudioManager) c.getSystemService(Context.AUDIO_SERVICE);
            if (Build.VERSION.SDK_INT >= 33) {
                for (AudioDeviceInfo d : am.getAudioDevicesForAttributes(new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA).setContentType(AudioAttributes.CONTENT_TYPE_MOVIE).build()))
                    if (personal(d.getType())) return true;
                return false;
            }
            for (AudioDeviceInfo d : am.getDevices(AudioManager.GET_DEVICES_OUTPUTS)) if (personal(d.getType())) return true;
        } catch (Throwable ignored) {}
        return false;
    }
    static boolean personal(int t) {
        switch (t) {
            case AudioDeviceInfo.TYPE_BLUETOOTH_A2DP: case AudioDeviceInfo.TYPE_BLUETOOTH_SCO: case AudioDeviceInfo.TYPE_WIRED_HEADPHONES:
            case AudioDeviceInfo.TYPE_WIRED_HEADSET: case AudioDeviceInfo.TYPE_USB_HEADSET: case AudioDeviceInfo.TYPE_HEARING_AID:
            case AudioDeviceInfo.TYPE_BLE_HEADSET: case AudioDeviceInfo.TYPE_BLE_SPEAKER: case AudioDeviceInfo.TYPE_BLE_BROADCAST: return true;
            default: return false;
        }
    }

    /* the renderers with this sound path */
    static DefaultRenderersFactory renderers(Context ctx) {
        return new DefaultRenderersFactory(ctx) {
            @Override protected AudioSink buildAudioSink(@NonNull Context c, boolean floatOut, boolean trackParams) {
                return new Out(new DefaultAudioSink.Builder(c).setEnableFloatOutput(floatOut).setEnableAudioTrackPlaybackParams(trackParams)
                    .setAudioProcessors(new AudioProcessor[] { new Mix() }).build());
            }
        };
    }

    /* which undecoded sound may go out as it is */
    static final class Out extends ForwardingAudioSink {
        Out(AudioSink s) { super(s); }
        private static boolean blocked(Format f) {
            String m = f.sampleMimeType;
            if (m == null || MimeTypes.AUDIO_RAW.equals(m)) return false;
            return (stereo() || m.startsWith(MimeTypes.AUDIO_DTS)) && FfmpegLibrary.supportsFormat(m);   // (one that can't be decoded here still goes out)
        }
        @Override public boolean supportsFormat(@NonNull Format f) { return !blocked(f) && super.supportsFormat(f); }
        @Override public int getFormatSupport(@NonNull Format f) { return blocked(f) ? AudioSink.SINK_FORMAT_UNSUPPORTED : super.getFormatSupport(f); }
    }

    /* more than two channels to stereo, only when wanted; the order is Android's: FL FR FC LFE BL BR SL SR */
    static final class Mix extends BaseAudioProcessor {
        private float[] l = new float[0], r = new float[0];
        @NonNull @Override protected AudioFormat onConfigure(@NonNull AudioFormat in) {
            if (!stereo() || in.channelCount <= 2 || in.channelCount > 8 || in.encoding != C.ENCODING_PCM_16BIT) return AudioFormat.NOT_SET;
            l = side(in.channelCount, true); r = side(in.channelCount, false);
            return new AudioFormat(in.sampleRate, 2, C.ENCODING_PCM_16BIT);
        }
        static float[] side(int n, boolean left) {
            final float M = 0.707f, G = 0.55f;   // G: room for the channels added together
            float[] g = new float[n];
            g[left ? 0 : 1] = 1;
            int c = n == 4 ? -1 : 2;             // (four channels: two front, two back)
            if (c >= 0) g[c] = M;
            int s = n == 4 ? 2 : n == 5 ? 3 : 4; // the first surround channel (six and more have the LFE before it, left out)
            if (n == 7) { g[4] = g[5] = g[6] = 0.5f; }
            else for (int i = s; i < n; i++) if (((i - s) % 2 == 0) == left) g[i] = n == 8 ? 0.5f : M;
            for (int i = 0; i < n; i++) g[i] *= G;
            return g;
        }
        @Override public void queueInput(@NonNull ByteBuffer in) {
            int n = l.length, frames = in.remaining() / (2 * n);
            ByteBuffer out = replaceOutputBuffer(frames * 4);
            for (int f = 0; f < frames; f++) {
                float a = 0, b = 0;
                for (int i = 0; i < n; i++) { short v = in.getShort(); a += v * l[i]; b += v * r[i]; }
                out.putShort((short) Math.max(-32768, Math.min(32767, Math.round(a))));
                out.putShort((short) Math.max(-32768, Math.min(32767, Math.round(b))));
            }
            in.position(in.limit());
            out.flip();
        }
    }
}
