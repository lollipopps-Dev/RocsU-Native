package dev.rocsu.app;

import android.content.Context;
import android.content.SharedPreferences;
import android.media.AudioAttributes;
import android.media.AudioFocusRequest;
import android.media.AudioManager;
import android.media.MediaPlayer;
import android.media.SoundPool;
import android.os.Handler;
import android.os.Looper;
import java.util.EnumMap;
import java.util.Map;

/** RocsU's own sounds and lobby music, made by scripts/make_sounds.py. Only for the app's screens: a running game has its own. */
class Sounds {
    /** One press can mean several things: a direction, and also "back". Only the last one in this list is heard. */
    enum Sound {
        TOUCH(R.raw.sound_touch), OTHER(R.raw.sound_other), GROW(R.raw.sound_grow), UP(R.raw.sound_up), DOWN(R.raw.sound_down), LEFT(R.raw.sound_left), RIGHT(R.raw.sound_right), SELECT(R.raw.sound_select),
        BACK(R.raw.sound_back), PREVIOUS(R.raw.sound_previous), NEXT(R.raw.sound_next), VIEW(R.raw.sound_view), SETTINGS(R.raw.sound_settings), ON(R.raw.sound_on), OFF(R.raw.sound_off),
        SAVED(R.raw.sound_saved), HELLO(R.raw.sound_hello), NEWS(R.raw.sound_news), START(R.raw.sound_start), DONE(R.raw.sound_done), COLOR(R.raw.sound_color), PLAY(R.raw.sound_play), WRONG(R.raw.sound_wrong);
        final int file;
        Sound(int file) { this.file = file; }
    }
    static final String[] LEVELS = {"Normal", "Quiet", "Off"};
    private static final float[] LOUD = {1, 0.4f, 0};
    private static final float MUSIC = 0.5f;  // it stays behind the sounds

    private final Context context;
    private final SharedPreferences notes;
    private final Handler clock = new Handler(Looper.getMainLooper());
    private final SoundPool pool;
    private final Map<Sound, Integer> loaded = new EnumMap<>(Sound.class);
    private Sound next, waiting;  // waiting: it was asked for before its file was read
    private float force;
    private long special;
    private MediaPlayer music;
    private boolean wanted, focus;  // focus: Android lets us play music now
    private float volume;
    private final AudioFocusRequest request;

    Sounds(Context c) {
        context = c.getApplicationContext();
        notes = c.getSharedPreferences("sounds", Context.MODE_PRIVATE);
        AudioAttributes how = new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_GAME).setContentType(AudioAttributes.CONTENT_TYPE_SONIFICATION).build();
        pool = new SoundPool.Builder().setMaxStreams(6).setAudioAttributes(how).build();
        pool.setOnLoadCompleteListener((p, id, status) -> { if (waiting != null && loaded.get(waiting) == id && status == 0) { sound(waiting, 1); waiting = null; } });
        for (Sound s : Sound.values()) loaded.put(s, pool.load(context, s.file, 1));
        request = new AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN).setAudioAttributes(attributes()).setOnAudioFocusChangeListener(this::focus, clock).build();
    }
    private static AudioAttributes attributes() { return new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_GAME).setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build(); }

    String effects() { return LEVELS[level("effects")]; }
    String music() { return LEVELS[level("music")]; }
    private int level(String name) { return Math.floorMod(notes.getInt(name, 0), LEVELS.length); }
    void nextEffects() { turn("effects"); play(level("effects") == LEVELS.length - 1 ? Sound.OFF : Sound.ON); }
    void nextMusic() { turn("music"); play(level("music") == LEVELS.length - 1 ? Sound.OFF : Sound.ON); if (wanted) start(); }
    private void turn(String name) { notes.edit().putInt(name, (level(name) + 1) % LEVELS.length).apply(); }

    void play(Sound s) { play(s, 1); }
    void play(Sound s, float how) {
        if (s.ordinal() > Sound.SELECT.ordinal()) special = android.os.SystemClock.uptimeMillis();
        if (next == null) clock.post(() -> { Sound now = next; next = null; sound(now, force); });
        if (next == null || s.ordinal() > next.ordinal()) { next = s; force = how; }
    }
    /** For the end of a press: silent if the press has made its own sound already. */
    void end(Sound s, long pressedAt) { if (special < pressedAt) play(s); }
    void first(Sound s) { waiting = s; }
    /** The grey rock gets its color, part by part: a small gem rings at each step, higher every time. Call it as often as you like. */
    void grow(float part) {
        int step = Math.min(STEPS.length, (int) (part * STEPS.length + 0.001f));
        if (step < grown) grown = step;  // it begins again
        if (step == grown) return;
        grown = step;
        float v = LOUD[level("effects")] * 0.7f;
        if (v > 0 && step < STEPS.length) pool.play(loaded.get(Sound.GROW), v, v, 1, 0, (float) Math.pow(2, STEPS[step - 1] / 12.0));  // the last step belongs to COLOR
    }
    private int grown;
    private static final int[] STEPS = {-10, -8, -6, -3, -1, 2, 4, 6, 9, 11, 12, 12};  // half tones from D6, in the key of the music
    private void sound(Sound s, float how) {
        float v = LOUD[level("effects")] * how;
        if (v > 0) pool.play(loaded.get(s), v, v, s.ordinal(), 0, 1);
    }

    /** The lobby is open. Not while the user listens to something else. */
    void start() {
        wanted = true;
        clock.removeCallbacks(again);
        AudioManager audio = context.getSystemService(AudioManager.class);
        if (level("music") == LEVELS.length - 1) { hush(); return; }
        if (!focus) {
            if (audio.isMusicActive() && (music == null || !music.isPlaying())) { clock.postDelayed(again, 2000); return; }  // also true for a moment after a game or our own music stopped
            focus = audio.requestAudioFocus(request) == AudioManager.AUDIOFOCUS_REQUEST_GRANTED;
            if (!focus) return;
        }
        if (music == null) {
            music = MediaPlayer.create(context, R.raw.lobby, attributes(), audio.generateAudioSessionId());
            if (music == null) return;
            music.setLooping(true);
            music.setVolume(0, 0);
        }
        if (!music.isPlaying()) { volume = 0; music.start(); }
        clock.removeCallbacks(fade);
        clock.post(fade);
    }
    private final Runnable again = this::again;
    private void again() { if (wanted) start(); }
    void stop() { wanted = false; clock.removeCallbacks(again); hush(); }
    private void hush() {
        clock.removeCallbacks(fade);
        if (music != null && music.isPlaying()) music.pause();
        if (focus) context.getSystemService(AudioManager.class).abandonAudioFocusRequest(request);
        focus = false;
    }
    private void focus(int change) {
        if (change == AudioManager.AUDIOFOCUS_GAIN) { focus = true; if (wanted) start(); }
        else if (change == AudioManager.AUDIOFOCUS_LOSS) hush();
        else if (change == AudioManager.AUDIOFOCUS_LOSS_TRANSIENT && music != null && music.isPlaying()) music.pause();  // Android makes it quieter by itself when that is enough
    }
    private final Runnable fade = this::fade;
    private void fade() {  // about two seconds
        if (music == null) return;
        float to = MUSIC * LOUD[level("music")];
        volume = volume < to ? Math.min(to, volume + 0.0125f) : Math.max(to, volume - 0.0125f);
        music.setVolume(volume, volume);
        if (volume != to) clock.postDelayed(fade, 50);
    }
    void close() {
        stop();
        clock.removeCallbacksAndMessages(null);
        if (music != null) music.release();
        music = null;
        pool.release();
    }
}
