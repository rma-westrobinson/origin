# Called by name from the native code (JNI), so the shrinker must leave them whole.
-keep class org.libsdl.app.** { *; }
-keep class tv.stremioorigin.app.** { *; }
# The FFmpeg sound decoder: found by name by ExoPlayer, its methods called from its native library.
-keep class androidx.media3.decoder.ffmpeg.** { *; }
# Names stay readable in crash reports from logcat.
-dontobfuscate
