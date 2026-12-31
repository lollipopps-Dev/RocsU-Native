package dev.rocsu.app;

import android.content.SharedPreferences;
import android.view.KeyEvent;

/** Which button of the user's gamepad is which one of the Wii U's GamePad. Every gamepad button does one thing. */
class Buttons {
    enum Wii {
        A("A", 0x8000, KeyEvent.KEYCODE_BUTTON_A), B("B", 0x4000, KeyEvent.KEYCODE_BUTTON_B), X("X", 0x2000, KeyEvent.KEYCODE_BUTTON_X), Y("Y", 0x1000, KeyEvent.KEYCODE_BUTTON_Y),
        L("L", 0x20, KeyEvent.KEYCODE_BUTTON_L1), R("R", 0x10, KeyEvent.KEYCODE_BUTTON_R1), ZL("ZL", 0x80, KeyEvent.KEYCODE_BUTTON_L2), ZR("ZR", 0x40, KeyEvent.KEYCODE_BUTTON_R2),
        PLUS("+", 8, KeyEvent.KEYCODE_BUTTON_START), MINUS("\u2212", 4, KeyEvent.KEYCODE_BUTTON_SELECT),
        UP("Up", 0x200, KeyEvent.KEYCODE_DPAD_UP), DOWN("Down", 0x100, KeyEvent.KEYCODE_DPAD_DOWN), LEFT("Left", 0x800, KeyEvent.KEYCODE_DPAD_LEFT), RIGHT("Right", 0x400, KeyEvent.KEYCODE_DPAD_RIGHT),
        STICK_L("Press the left stick", 0x40000, 0), STICK_R("Press the right stick", 0x20000, KeyEvent.KEYCODE_BUTTON_THUMBR),
        BLOW("Blow into the microphone", 0, KeyEvent.KEYCODE_BUTTON_THUMBL);  // the user's hands cannot do that on a gamepad, so it needs a button
        final String text;
        final int bit, usual;
        Wii(String text, int bit, int usual) { this.text = text; this.bit = bit; this.usual = usual; }
    }
    private final SharedPreferences notes;
    private final PlaySettings settings;
    private final int[] keys = new int[Wii.values().length];  // 0: none

    Buttons(SharedPreferences notes, PlaySettings settings) { this.notes = notes; this.settings = settings; load(); }
    private void load() { for (Wii w : Wii.values()) keys[w.ordinal()] = notes.getInt("key " + w.name(), usual(w)); }
    /** By letter, or by place: Nintendo has A on the right and B below, most others the other way round. */
    private int usual(Wii w) {
        if (settings.get(PlaySettings.Choice.BUTTONS) == 1) w = w == Wii.A ? Wii.B : w == Wii.B ? Wii.A : w == Wii.X ? Wii.Y : w == Wii.Y ? Wii.X : w;
        return w.usual;
    }
    /** What this key does, or null. */
    Wii of(int key) { if (key != 0) for (Wii w : Wii.values()) if (keys[w.ordinal()] == key) return w; return null; }
    /** Another thing that had this key gets the old one, so that nothing is lost. */
    void set(Wii w, int key) {
        Wii other = of(key);
        SharedPreferences.Editor e = notes.edit();
        if (other != null && other != w) e.putInt("key " + other.name(), keys[w.ordinal()]);
        e.putInt("key " + w.name(), key).apply();
        load();
    }
    void reset() { SharedPreferences.Editor e = notes.edit(); for (Wii w : Wii.values()) e.remove("key " + w.name()); e.apply(); load(); }
    String text(Wii w) {
        int key = keys[w.ordinal()];
        switch (key) {
            case 0: return "None";
            case KeyEvent.KEYCODE_BUTTON_L1: return "L1";
            case KeyEvent.KEYCODE_BUTTON_R1: return "R1";
            case KeyEvent.KEYCODE_BUTTON_L2: return "L2";
            case KeyEvent.KEYCODE_BUTTON_R2: return "R2";
            case KeyEvent.KEYCODE_BUTTON_THUMBL: return "L3 (left stick)";
            case KeyEvent.KEYCODE_BUTTON_THUMBR: return "R3 (right stick)";
            case KeyEvent.KEYCODE_BUTTON_START: return "Start";
            case KeyEvent.KEYCODE_BUTTON_SELECT: return "Select";
            default: {
                String s = KeyEvent.keyCodeToString(key).replace("KEYCODE_", "").replace("BUTTON_", "").replace('_', ' ').toLowerCase(java.util.Locale.ROOT);
                return s.isEmpty() ? "" + key : s.startsWith("dpad ") ? "Arrow " + s.substring(5) : s.substring(0, 1).toUpperCase(java.util.Locale.ROOT) + s.substring(1);
            }
        }
    }
}
