package dev.rocsu.app;

import android.app.Activity;
import android.os.Bundle;
import android.os.Process;
import android.view.KeyEvent;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;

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
    private native void report();  // writes down how far the program came

    private boolean started;

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        if (state != null) { finish(); return; }  // Android ended our process: there is no program any more
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        getWindow().getAttributes().layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS;
        getWindow().setDecorFitsSystemWindows(false);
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
        if (e.getKeyCode() != KeyEvent.KEYCODE_BUTTON_B && e.getKeyCode() != KeyEvent.KEYCODE_BACK) return super.dispatchKeyEvent(e);
        if (e.getAction() == KeyEvent.ACTION_UP) leave();
        return true;
    }
    @Override protected void onDestroy() {
        super.onDestroy();
        Process.killProcess(Process.myPid());  // the program's thread never ends by itself
    }
}
