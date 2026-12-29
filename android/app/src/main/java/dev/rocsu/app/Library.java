package dev.rocsu.app;

import android.content.SharedPreferences;
import android.graphics.Bitmap;
import java.io.File;
import java.io.InputStream;
import java.nio.file.Files;
import java.security.MessageDigest;
import java.util.ArrayList;
import java.util.Collection;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;

/** The games in the folders the user picked. Finding them is quick; load() then reads one game, away from the screen. */
class Library {
    static class Entry {
        final File source;  // a .wua file or a dump folder
        final long size, changed;
        String title, hash = "", problem = "";
        boolean loaded, built;
        GameFolder game;
        File saved;        // its build
        Bitmap cover;      // from the game's own files, or null
        boolean wide;      // the cover is the wide start picture, not the small square icon
        String told = "";  // for the log

        Entry(File f) { source = f; size = f.length(); changed = f.lastModified(); title = GameFolder.isArchive(f) ? withoutEnding(f) : f.getName(); }
    }

    private final File home;
    private final SharedPreferences notes;
    Library(File home, SharedPreferences notes) { this.home = home; this.notes = notes; }

    static String withoutEnding(File f) { return f.getName().substring(0, f.getName().lastIndexOf('.')); }
    private static boolean isGame(File f) { return f.isFile() ? GameFolder.isArchive(f) : GameFolder.looksLikeOne(f); }

    /** Games right in these folders, and one folder deeper. */
    List<Entry> find(Collection<String> folders) {
        List<Entry> out = new ArrayList<>();
        Set<String> seen = new HashSet<>();
        for (String s : folders)
            for (File f : inside(new File(s))) {
                if (isGame(f)) { if (seen.add(f.getPath())) out.add(new Entry(f)); }
                else if (f.isDirectory()) for (File g : inside(f)) if (isGame(g) && seen.add(g.getPath())) out.add(new Entry(g));
            }
        out.sort((a, b) -> a.title.compareToIgnoreCase(b.title));
        return out;
    }
    private static File[] inside(File folder) {
        File[] all = folder.listFiles(f -> !f.getName().startsWith("."));
        return all == null ? new File[0] : all;
    }

    /** Reads name, pictures and fingerprint, and looks for a build. Fills in `problem` if that does not work. */
    void load(Entry e, Tool tool) {
        try {
            File dir = e.source;
            if (e.source.isFile()) {  // take what we need out of the archive, once
                dir = new File(home, "library/" + key(e.source));
                if (!dir.exists()) {
                    File part = new File(dir.getPath() + ".part");
                    delete(part);
                    part.getParentFile().mkdirs();
                    StringBuilder said = new StringBuilder();
                    if (tool.run(said::append, "open", e.source.getPath(), part.getPath()) != 0) throw new GameFolder.Refused(refusal(said.toString()));
                    if (!part.renameTo(dir)) throw new GameFolder.Refused("Cannot save what is in this file. Is the storage full?");
                    e.told = said.toString();
                }
            }
            e.game = new GameFolder(dir, e.title);
            e.title = e.game.title;
            String note = "hash:" + key(e.game.program);
            e.hash = notes.getString(note, "");
            if (e.hash.isEmpty()) notes.edit().putString(note, e.hash = hash(e.game.program)).apply();
            Tga picture = Tga.read(new File(dir, "meta/bootTvTex.tga"), 2);
            e.wide = picture != null;
            if (picture == null) picture = Tga.read(new File(dir, "meta/iconTex.tga"), 1);
            if (picture != null) e.cover = Bitmap.createBitmap(picture.pixels, picture.width, picture.height, Bitmap.Config.ARGB_8888);
            e.saved = new File(home, "builds/" + e.hash + ".rocsu");
            e.saved.getParentFile().mkdirs();
            e.built = e.saved.exists() && tool.run(x -> {}, "ready", e.saved.getPath()) == 0;
        } catch (GameFolder.Refused r) {
            e.problem = r.getMessage();
        } catch (Exception x) {
            e.problem = "Cannot read this game: " + x;
        }
    }

    /** Throws away what we took out of archives that are no longer in the list. */
    void tidy(List<Entry> all) throws Exception {
        Set<String> keep = new HashSet<>();
        for (Entry e : all) if (e.source.isFile()) keep.add(key(e.source));
        for (File f : inside(new File(home, "library"))) if (!keep.contains(f.getName())) delete(f);
        delete(new File(home, "opened"));  // from 0.0.2-d
    }
    private static void delete(File f) { if (f.isDirectory()) for (File g : f.listFiles()) delete(g); f.delete(); }

    /** Changes when the file does. */
    private static String key(File f) throws Exception {
        return hex(MessageDigest.getInstance("SHA-256").digest((f.getPath() + "|" + f.length() + "|" + f.lastModified()).getBytes("UTF-8"))).substring(0, 32);
    }
    private static String hash(File f) throws Exception {
        MessageDigest d = MessageDigest.getInstance("SHA-256");
        try (InputStream in = Files.newInputStream(f.toPath())) {
            byte[] b = new byte[65536];
            for (int n; (n = in.read(b)) > 0; ) d.update(b, 0, n);
        }
        return hex(d.digest());
    }
    private static String hex(byte[] in) {
        StringBuilder s = new StringBuilder();
        for (byte b : in) s.append(String.format(Locale.ROOT, "%02x", b));
        return s.toString();
    }
    private static String refusal(String said) {
        String s = said.trim();
        if (!s.startsWith("ERROR: ") || s.length() < 9) return "Cannot open this .wua file.";
        return Character.toUpperCase(s.charAt(7)) + s.substring(8) + ".";
    }
}
