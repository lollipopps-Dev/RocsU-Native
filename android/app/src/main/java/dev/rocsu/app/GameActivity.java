package dev.rocsu.app;

import android.app.Activity;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.Process;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import android.widget.Toast;

/**
 * The screen a program draws on. It lives in its own process, together with the program, so a crash cannot close the app.
 * Android can hand a window only to an activity, which is why this is not a child process like the others.
 */
public class GameActivity extends Activity implements SurfaceHolder.Callback {
    static { System.loadLibrary("rocsu_app"); }
    static final String COMMAND = "command", TEXT = "text";      // what to run, and the file for everything it says
    static final int ENDED = RESULT_FIRST_USER, LEFT = ENDED + 256;  // ENDED + the exit code; or the user left. RESULT_CANCELED: it crashed

    private native void run(Surface window, String text, String[] command);  // comes back only through ended()
    private native void loseWindow();
    private static native void press(int buttons);  // all that are down, in the Wii U's numbers
    private static native void move(float x, float y, float rightX, float rightY);
    private native void report();  // writes down how far the program came

    private static final int PLUS_AND_MINUS = 0xC;
    private boolean started, game;  // game: B belongs to it
    private int keys, arrows, triggers;  // buttons that are down: as keys, and the ones that some gamepads send as an axis
    private final Handler clock = new Handler(Looper.getMainLooper());
    private final Runnable leave = this::leave;

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        if (state != null) { finish(); return; }  // Android ended our process: there is no program any more
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        getWindow().getAttributes().layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS;
        getWindow().setDecorFitsSystemWindows(false);
        for (String word : getIntent().getStringArrayExtra(COMMAND)) game |= word.equals("skip");
        if (game) Toast.makeText(this, "To leave: hold + and \u2212 for a second, or go back", Toast.LENGTH_LONG).show();
        SurfaceView view = new SurfaceView(this);
        view.getHolder().addCallback(this);
        setContentView(view);
        WindowInsetsController bars = getWindow().getInsetsController();
        if (bars != null) {
            bars.hide(WindowInsets.Type.systemBars());
            bars.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
        }
    }

    @Override public void surfaceCreated(SurfaceHolder holder) {
        if (started) return;
        started = true;
        Surface window = holder.getSurface();
        String text = getIntent().getStringExtra(TEXT);
        String[] command = getIntent().getStringArrayExtra(COMMAND);
        new Thread(null, () -> run(window, text, command), "program", 8 << 20).start();
    }
    @Override public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) { }
    /** The window must not be used after this returns. We cannot wait in the background yet, so the program ends. */
    @Override public void surfaceDestroyed(SurfaceHolder holder) {
        loseWindow();
        if (!isFinishing()) leave();
    }

    /** Called by the program's thread. */
    private void ended(int code) { runOnUiThread(() -> { if (!isFinishing()) { setResult(ENDED + (code & 255)); finish(); } }); }
    private void leave() { if (isFinishing()) return; report(); setResult(LEFT); finish(); }

    @Override public boolean dispatchKeyEvent(KeyEvent e) {
        boolean down = e.getAction() == KeyEvent.ACTION_DOWN;
        if (e.getKeyCode() == KeyEvent.KEYCODE_BACK || (!game && e.getKeyCode() == KeyEvent.KEYCODE_BUTTON_B)) { if (!down) leave(); return true; }
        int button = button(e.getKeyCode());
        if (button == 0) return super.dispatchKeyEvent(e);
        keys = down ? keys | button : keys & ~button;
        send();
        return true;
    }
    @Override public boolean dispatchGenericMotionEvent(MotionEvent e) {
        if (!e.isFromSource(InputDevice.SOURCE_JOYSTICK) || e.getAction() != MotionEvent.ACTION_MOVE) return super.dispatchGenericMotionEvent(e);
        float x = e.getAxisValue(MotionEvent.AXIS_HAT_X), y = e.getAxisValue(MotionEvent.AXIS_HAT_Y);
        arrows = (x < -0.5f ? 0x800 : 0) | (x > 0.5f ? 0x400 : 0) | (y < -0.5f ? 0x200 : 0) | (y > 0.5f ? 0x100 : 0);
        triggers = (Math.max(e.getAxisValue(MotionEvent.AXIS_LTRIGGER), e.getAxisValue(MotionEvent.AXIS_BRAKE)) > 0.4f ? 0x80 : 0) | (Math.max(e.getAxisValue(MotionEvent.AXIS_RTRIGGER), e.getAxisValue(MotionEvent.AXIS_GAS)) > 0.4f ? 0x40 : 0);
        move(e.getAxisValue(MotionEvent.AXIS_X), -e.getAxisValue(MotionEvent.AXIS_Y), e.getAxisValue(MotionEvent.AXIS_Z), -e.getAxisValue(MotionEvent.AXIS_RZ));  // Android counts down as positive
        send();
        return true;
    }
    /** Nothing stays pressed when we cannot see the user's hands any more. */
    @Override public void onWindowFocusChanged(boolean has) {
        super.onWindowFocusChanged(has);
        if (!has) { keys = arrows = triggers = 0; move(0, 0, 0, 0); send(); }
    }
    private void send() {
        int all = keys | arrows | triggers;
        press(all);
        if ((all & PLUS_AND_MINUS) != PLUS_AND_MINUS) clock.removeCallbacks(leave);
        else if (!clock.hasCallbacks(leave)) clock.postDelayed(leave, 1000);
    }
    private static int button(int key) {
        switch (key) {
            case KeyEvent.KEYCODE_BUTTON_A: return 0x8000;
            case KeyEvent.KEYCODE_BUTTON_B: return 0x4000;
            case KeyEvent.KEYCODE_BUTTON_X: return 0x2000;
            case KeyEvent.KEYCODE_BUTTON_Y: return 0x1000;
            case KeyEvent.KEYCODE_DPAD_LEFT: return 0x800;
            case KeyEvent.KEYCODE_DPAD_RIGHT: return 0x400;
            case KeyEvent.KEYCODE_DPAD_UP: return 0x200;
            case KeyEvent.KEYCODE_DPAD_DOWN: return 0x100;
            case KeyEvent.KEYCODE_BUTTON_L2: return 0x80;
            case KeyEvent.KEYCODE_BUTTON_R2: return 0x40;
            case KeyEvent.KEYCODE_BUTTON_L1: return 0x20;
            case KeyEvent.KEYCODE_BUTTON_R1: return 0x10;
            case KeyEvent.KEYCODE_BUTTON_START: return 8;
            case KeyEvent.KEYCODE_BUTTON_SELECT: return 4;
            case KeyEvent.KEYCODE_BUTTON_THUMBR: return 0x20000;
            case KeyEvent.KEYCODE_BUTTON_THUMBL: return 0x40000;
            default: return 0;
        }
    }
    @Override protected void onDestroy() {
        super.onDestroy();
        Process.killProcess(Process.myPid());  // the program's thread never ends by itself
    }
}
