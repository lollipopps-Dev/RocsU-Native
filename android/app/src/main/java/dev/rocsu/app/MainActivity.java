package dev.rocsu.app;

import android.app.Activity;
import android.app.ActivityManager;
import android.content.Intent;
import android.content.SharedPreferences;
import android.os.Build;
import android.os.Bundle;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

public class MainActivity extends Activity {
    static { System.loadLibrary("rocsu_app"); }
    static native String nativeFacts();
    static native String selfTest();  // "" means it passed

    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        String report = report();

        TextView text = new TextView(this);
        text.setText(report);
        text.setTextSize(18);
        Button share = new Button(this);
        share.setText("Share this report");
        share.setOnClickListener(v -> startActivity(Intent.createChooser(
                new Intent(Intent.ACTION_SEND).setType("text/plain").putExtra(Intent.EXTRA_TEXT, report), "Share")));
        LinearLayout page = new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL);
        page.setPadding(48, 32, 48, 32);
        page.addView(share);
        page.addView(text);
        ScrollView scroll = new ScrollView(this);
        scroll.setFitsSystemWindows(true);  // keep clear of the system bars
        scroll.addView(page);
        setContentView(scroll);
        share.requestFocus();  // so the A button works at once
    }

    private String report() {
        ActivityManager.MemoryInfo memory = new ActivityManager.MemoryInfo();
        getSystemService(ActivityManager.class).getMemoryInfo(memory);
        return "RocsU Native " + version() + "\nMade by Lollipopps-Dev\n\nCan it run code we generate?\n" + codeTest()
                + "\n\nDevice: " + Build.MANUFACTURER + " " + Build.MODEL
                + "\nChip: " + Build.SOC_MODEL
                + "\nAndroid: " + Build.VERSION.RELEASE + " (API " + Build.VERSION.SDK_INT + ")"
                + "\nMemory: " + memory.totalMem / (1024 * 1024) + " MB\n"
                + nativeFacts();
    }

    private String version() {
        try {
            return getPackageManager().getPackageInfo(getPackageName(), 0).versionName;
        } catch (android.content.pm.PackageManager.NameNotFoundException e) {
            return "(unknown version)";
        }
    }

    // If generated code crashes, the whole app closes. A note written first tells us at the next start.
    private String codeTest() {
        SharedPreferences notes = getPreferences(MODE_PRIVATE);
        if (notes.getBoolean("testing", false)) {
            notes.edit().putBoolean("testing", false).commit();
            return "FAILED: the app closed during this test last time. Open the app again to retry.";
        }
        notes.edit().putBoolean("testing", true).commit();
        String error = selfTest();
        notes.edit().putBoolean("testing", false).commit();
        return error.isEmpty() ? "PASSED (answer 5050)" : "FAILED: " + error;
    }
}
