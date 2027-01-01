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
        int needs, missing, unknown;  // "Check game": system functions it uses, those we do not have, instructions we do not know
        String report = "";
        int color;         // the cover's own, for the background
        GameFolder game;
        File saved;        // its build
        Gem gem;           // the colour of its finished stone, once it was built
        Bitmap cover;      // from the game's own files, or null
        android.graphics.BitmapShader shader;  // the same, ready to draw
        boolean wide;      // the cover is the wide start picture, not the small square icon
        String told = "";  // for the log

        /** Do we have everything it asks for? */
        boolean supported() { return problem.isEmpty() && missing == 0 && unknown == 0; }
        String state() {
            if (!problem.isEmpty()) return problem;
            if (!loaded) return "Reading this game";
            if (!supported()) return (built ? "Built, but it cannot run yet: " : "It cannot run yet: ") + gaps();
            return built ? "Built and ready to run" : "Not built yet";
        }
        /** The same in a few words. */
        String brief() { return !problem.isEmpty() || !loaded || supported() ? state() : "Cannot run yet, " + gaps(); }
        int stateColor() { return !problem.isEmpty() ? Look.GARNET : loaded && built && supported() ? Look.TURQUOISE : Look.HAZE; }
        /** What the main button does now. */
        String action() { return !loaded || !problem.isEmpty() ? "Open" : !built ? "Build" : supported() ? "Run" : "Try to start"; }
        String gaps() {
            String s = missing == 0 ? "" : missing + (missing == 1 ? " system function missing" : " system functions missing");
            return s + (unknown == 0 ? "" : (s.isEmpty() ? "" : ", and ") + unknown + (unknown == 1 ? " unknown instruction" : " unknown instructions"));
        }

        Entry(File f) { source = f; size = f.length(); changed = f.lastModified(); title = GameFolder.isArchive(f) ? withoutEnding(f) : f.getName(); }
    }

    private final File home;
    private final SharedPreferences notes;
    private final int version;
    Library(File home, SharedPreferences notes, int version) { this.home = home; this.notes = notes; this.version = version; }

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
            check(e, tool);
            Tga picture = Tga.read(new File(dir, "meta/bootTvTex.tga"), 2);
            e.wide = picture != null;
            if (picture == null) picture = Tga.read(new File(dir, "meta/iconTex.tga"), 1);
            if (picture != null) e.color = average(picture.pixels);
            if (picture != null) e.cover = Bitmap.createBitmap(picture.pixels, picture.width, picture.height, Bitmap.Config.ARGB_8888);
            e.saved = build(e.hash);
            e.saved.getParentFile().mkdirs();
            e.built = e.saved.exists() && tool.run(x -> {}, "ready", e.saved.getPath()) == 0;
            if (e.built) e.gem = gem(e.hash);
        } catch (GameFolder.Refused r) {
            e.problem = r.getMessage();
        } catch (Exception x) {
            e.problem = "Cannot read this game: " + x;
        }
    }

    /** The game's color. The first time, or if another game took it before this one was built, it gets one that the other built games do not have. */
    synchronized Gem gem(String hash) {
        Gem mine = Gem.named(notes.getString("gem:" + hash, ""));
        List<Gem> taken = taken(hash);
        if (mine != null && (build(hash).exists() || !taken.contains(mine))) return mine;
        setGem(hash, mine = Gem.choose(hash, taken));
        return mine;
    }
    /** For "Rock color": the next one that is free. When all are taken, just the next one. */
    synchronized Gem nextGem(String hash, Gem now) {
        List<Gem> taken = taken(hash);
        Gem g = now.next();
        while (g != now && taken.contains(g)) g = g.next();
        if (g == now) g = now.next();
        setGem(hash, g);
        return g;
    }
    /** The colors of the other built games. */
    private List<Gem> taken(String hash) {
        List<Gem> out = new ArrayList<>();
        for (java.util.Map.Entry<String, ?> n : notes.getAll().entrySet()) {
            String of = n.getKey().startsWith("gem:") ? n.getKey().substring(4) : hash;
            if (!of.equals(hash) && build(of).exists()) out.add(Gem.named(String.valueOf(n.getValue())));
        }
        return out;
    }
    boolean isBuilt(String hash) { return build(hash).exists(); }
    private File build(String hash) { return new File(home, "builds/" + hash + ".rocsu"); }
    private void setGem(String hash, Gem g) { notes.edit().putString("gem:" + hash, g.name()).apply(); }

    /** "Check game". A new version of the app knows more, so it checks again. */
    private void check(Entry e, Tool tool) throws Exception {
        File f = new File(home, "reports/" + version + "-" + e.hash + ".txt");
        if (!f.exists()) {
            StringBuilder said = new StringBuilder();
            if (tool.run(said::append, "report", e.game.program.getPath()) != 0) throw new GameFolder.Refused(refusal(said.toString()));
            f.getParentFile().mkdirs();
            for (File old : inside(f.getParentFile())) if (!old.getName().startsWith(version + "-")) old.delete();
            File part = new File(f.getPath() + ".part");
            Files.write(part.toPath(), said.toString().getBytes("UTF-8"));
            part.renameTo(f);
        }
        e.report = new String(Files.readAllBytes(f.toPath()), "UTF-8");
        String[] first = e.report.substring(0, e.report.indexOf('\n')).split(" ");  // needs 5 missing 4 unknown 0
        e.needs = Integer.parseInt(first[1]);
        e.missing = Integer.parseInt(first[3]);
        e.unknown = Integer.parseInt(first[5]);
        e.report = e.report.substring(e.report.indexOf('\n') + 1);
    }
    private static int average(int[] pixels) {
        long r = 0, g = 0, b = 0;
        int n = 0;
        for (int k = 0; k < pixels.length; k += 37, n++) { r += pixels[k] >> 16 & 255; g += pixels[k] >> 8 & 255; b += pixels[k] & 255; }
        return 0xFF000000 | (int) (r / n) << 16 | (int) (g / n) << 8 | (int) (b / n);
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
        if (!s.startsWith("ERROR: ") || s.length() < 9) return "This game cannot be opened.";
        return Character.toUpperCase(s.charAt(7)) + s.substring(8) + ".";
    }
}
