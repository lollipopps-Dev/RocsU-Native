package dev.rocsu.app;

import android.animation.ValueAnimator;
import android.view.Choreographer;
import android.view.KeyEvent;

/**
 * The one clock behind everything that moves. It ticks once per screen refresh, and only while the app is on screen.
 * Nobody pressed anything for a minute, or a program runs: the movement slows to a stop and costs nothing.
 */
class Motion implements Choreographer.FrameCallback {
    private static final long REST_AFTER = 60_000_000_000L;
    private final BackdropView backdrop;
    private final StoneView stone;
    private BackdropView second;  // on the lower screen, or null
    private StoneView front;      // on the card in front of everything, or null
    private boolean on, calm;
    private long last, touched;
    private float pace = 1, time;  // pace: 1 moving, 0 at rest

    Motion(BackdropView backdrop, StoneView stone) { this.backdrop = backdrop; this.stone = stone; }

    void second(BackdropView b) { second = b; }
    void front(StoneView s) { front = s; wake(); }

    /** The user can turn animations off in Android's settings. */
    static boolean allowed() { return ValueAnimator.areAnimatorsEnabled(); }

    void start() { touched = System.nanoTime(); wake(); }
    void stop() { on = false; Choreographer.getInstance().removeFrameCallback(this); }
    /** Calm leaves the processor to the program that runs. */
    void calm(boolean c) { calm = c; touched = System.nanoTime(); if (!c) wake(); }
    void wake() {
        if (on) return;
        on = true;
        last = 0;
        Choreographer.getInstance().postFrameCallback(this);
    }

    /** Every button gives the stone its own push. A held button pushes less. */
    void press(int key, boolean held) {
        float x = 0, y = 0, in = 0, turn = 0;
        switch (key) {
            case KeyEvent.KEYCODE_DPAD_LEFT: x = -1; break;
            case KeyEvent.KEYCODE_DPAD_RIGHT: x = 1; break;
            case KeyEvent.KEYCODE_DPAD_UP: y = -1; break;
            case KeyEvent.KEYCODE_DPAD_DOWN: y = 1; break;
            case KeyEvent.KEYCODE_DPAD_CENTER: case KeyEvent.KEYCODE_ENTER: in = 1; turn = 0.5f; break;
            case KeyEvent.KEYCODE_BACK: in = -0.6f; x = -0.7f; turn = -0.5f; break;
            case KeyEvent.KEYCODE_BUTTON_L1: case KeyEvent.KEYCODE_BUTTON_L2: x = -1.6f; turn = -0.8f; break;
            case KeyEvent.KEYCODE_BUTTON_R1: case KeyEvent.KEYCODE_BUTTON_R2: x = 1.6f; turn = 0.8f; break;
            case KeyEvent.KEYCODE_BUTTON_X: turn = -1.6f; break;
            case KeyEvent.KEYCODE_BUTTON_Y: turn = 1.6f; break;
            default: y = 0.6f; turn = 1;
        }
        push(x, y, in, turn, held ? 0.35f : 1);
    }
    void push(float x, float y, float in, float turn, float force) {
        touched = System.nanoTime();
        if (!allowed()) return;
        stone.push(x * force, y * force, in * force, turn * force);
        if (front != null) front.push(x * force, y * force, in * force, turn * force);
        backdrop.push(-x * force, -y * force);
        if (second != null) second.push(-x * force, -y * force);
        wake();
    }
    void celebrate() {
        touched = System.nanoTime();
        if (!allowed()) return;
        stone.celebrate();
        backdrop.burst(stone.getLeft() + stone.getWidth() / 2f, stone.getTop() + stone.getHeight() / 2f, Math.min(stone.getWidth(), stone.getHeight()));
        wake();
    }

    @Override public void doFrame(long now) {
        if (!on) return;
        float dt = last == 0 ? 1 / 120f : Math.min((now - last) / 1e9f, 1 / 20f);
        last = now;
        boolean move = allowed() && !calm && System.nanoTime() - touched < REST_AFTER;
        pace += ((move ? 1 : 0) - pace) * Math.min(1, dt * 1.5f);
        if (!move && pace < 0.01f) pace = 0;
        time += dt * pace;
        backdrop.tick(time, dt);
        if (second != null) second.tick(time, dt);
        boolean busy = stone.tick(time, dt, pace);
        if (front != null) busy |= front.tick(time, dt, pace);
        if (!move && pace == 0 && !busy && !backdrop.busy()) { on = false; return; }
        Choreographer.getInstance().postFrameCallback(this);
    }
}
