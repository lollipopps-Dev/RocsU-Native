package dev.rocsu.app;

import android.app.Activity;
import android.app.ActivityManager;
import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;
import android.widget.Toast;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.util.List;

/**
 * The door for frontends like ES-DE: they start this with a game, and it goes on to the lobby, which starts the game. Nothing is shown here.
 * It has no intent filter on purpose: with one, Android 15 refuses frontends whose request does not match it exactly.
 * It accepts the extra "game" with a file's path, or the file as the request's data. It can only start what is on the shelf already.
 */
public class Launch extends Activity {
    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        String game = asked(getIntent());
        ActivityManager.AppTask running = null;
        for (ActivityManager.AppTask t : getSystemService(ActivityManager.class).getAppTasks())
            if (t.getTaskInfo().topActivity != null && GameActivity.class.getName().equals(t.getTaskInfo().topActivity.getClassName())) running = t;
        if (running != null) {
            Toast.makeText(this, "This game was still open. To play another one, stop it first.", Toast.LENGTH_LONG).show();
            running.moveToFront();
        } else {
            if (game == null) Toast.makeText(this, "The frontend did not say which game it wants.", Toast.LENGTH_LONG).show();
            startActivity(new Intent(this, MainActivity.class).putExtra(MainActivity.START, game).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TOP | Intent.FLAG_ACTIVITY_SINGLE_TOP));
        }
        finish();
    }

    /** A path, or "hash:..." from one of our own small files. */
    private String asked(Intent i) {
        String path = i.getStringExtra("game");
        Uri uri = i.getData();
        if (path == null && uri != null) path = path(uri);
        if (path != null) {
            File f = new File(path);
            if (!f.exists()) f = new File(path.replaceAll("^[\"']|[\"']$", "").replace("\\", ""));  // some frontends write it like for a command line
            if (!Frontends.isEntry(f.getName())) return f.getPath();
            try (InputStream in = java.nio.file.Files.newInputStream(f.toPath())) { return Frontends.read(in); } catch (IOException e) { /* perhaps by its address */ }
        }
        if (uri != null && "content".equals(uri.getScheme())) try (InputStream in = getContentResolver().openInputStream(uri)) { return in == null ? null : Frontends.read(in); } catch (IOException | RuntimeException e) { /* nothing we know */ }
        return path;
    }
    /** Where the file behind an address really is, or null. */
    private static String path(Uri uri) {
        if ("file".equals(uri.getScheme())) return uri.getPath();
        List<String> parts = uri.getPathSegments();
        if ("com.android.externalstorage.documents".equals(uri.getAuthority()) && !parts.isEmpty()) {  // the last part: "primary:ROMs/game.wua" or "1234-ABCD:ROMs/game.wua"
            String[] last = parts.get(parts.size() - 1).split(":", 2);
            if (last.length == 2) return (last[0].equals("primary") ? "/storage/emulated/0/" : "/storage/" + last[0] + "/") + last[1];
        }
        String all = uri.getPath();
        int at = all == null ? -1 : all.indexOf("/storage/");
        return at < 0 ? null : all.substring(at);
    }
}
