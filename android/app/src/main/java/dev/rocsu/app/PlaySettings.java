package dev.rocsu.app;

import android.content.Context;
import android.content.SharedPreferences;

/** What the user sets in the menu of a running game. Only the game's process uses it. */
class PlaySettings {
    enum Choice {
        OVERLAY("Off", "Speed", "Speed and battery", "Everything"),
        CORNER("Top left", "Top right", "Bottom left", "Bottom right"),
        SHAPE("All of it", "Stretched", "No black bars"),
        EDGES("Smooth", "Sharp"),
        SMOOTH("On", "Off"),
        FILTER("None", "Old TV", "Warm", "Dark"),
        BUTTONS("By letter", "By place"),
        HOLD("Opens this menu", "Does nothing"),
        TOUCH("On", "Off"),
        MOTION("On", "Off"),
        VIBRATION("On", "Off"),
        BLOWING("On", "Off"),
        CAMERA_X("Normal", "Reversed"),
        CAMERA_Y("Normal", "Reversed"),
        PAUSES("The game pauses", "The game goes on"),
        IDLE("Black", "Shows the game's name", "The GamePad's picture"),
        SCREENS("Game on the first", "Game on the second");
        final String[] texts;
        Choice(String... texts) { this.texts = texts; }
    }
    private final SharedPreferences notes;
    final Buttons buttons;
    private final String game;
    PlaySettings(Context c, String game) { notes = c.getSharedPreferences("play", Context.MODE_PRIVATE); this.game = game; buttons = new Buttons(notes, this); }
    /** What fits one game does not fit another, so each game has its own. All else counts for all games. */
    private String name(Choice c) { return c == Choice.SMOOTH || c == Choice.IDLE ? c.name() + " " + game : c.name(); }
    int get(Choice c) { return Math.floorMod(notes.getInt(name(c), 0), c.texts.length); }
    String text(Choice c) { return c.texts[get(c)]; }
    void set(Choice c, int to) { notes.edit().putInt(name(c), to).apply(); }
    void next(Choice c) { notes.edit().putInt(name(c), (get(c) + 1) % c.texts.length).apply(); }
}
