package dev.rocsu.app;

import java.io.File;
import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.util.ArrayList;
import java.util.List;
import java.util.Objects;

/** What RocsU writes down. Every part belongs to a game, or to none. A saved log has the name of its game. Nothing in here needs Android. */
final class Logs {
    private static final class Part {
        final String game;  // null: about RocsU and the device
        final StringBuilder text = new StringBuilder();
        final boolean played;  // the user did something with the game, RocsU did not only find it
        Part(String game, boolean played) { this.game = game; this.played = played; }
    }
    private final List<Part> parts = new ArrayList<>();

    Logs(String start) { about(null); add(start); }

    /** What comes next is about this game. */
    void about(String game) { if (parts.isEmpty() || !Objects.equals(parts.get(parts.size() - 1).game, game)) parts.add(new Part(game, true)); }
    /** A note about a game that RocsU found. It can come in the middle of something else, which goes on after it. */
    void found(String game, String s) {
        String now = parts.get(parts.size() - 1).game;
        parts.add(new Part(game, false));
        add(s);
        parts.add(new Part(now, now != null));
    }
    void add(String s) { parts.get(parts.size() - 1).text.append(s); }
    boolean has(String s) { for (Part p : parts) if (p.text.indexOf(s) >= 0) return true; return false; }

    /** Without a game: everything. With one: what is about it, and about RocsU and the device. */
    String text(String game) {
        StringBuilder s = new StringBuilder();
        for (Part p : parts) if (game == null || p.game == null || p.game.equals(game)) s.append(p.text);
        return s.toString();
    }
    /** The game that a log is for, if the user did not choose one: the only one that the user did something with, or null. */
    String only() {
        String found = null;
        for (Part p : parts) if (p.played && p.game != null) { if (found != null && !found.equals(p.game)) return null; found = p.game; }
        return found;
    }

    static String fileName(String game) {
        String s = game == null ? "" : game.replaceAll("[\\p{Cntrl}\\\\/:*?\"<>|]+", " ").replaceAll("\\s+", " ").trim().replaceAll("^\\.+|[. ]+$", "");
        if (s.codePointCount(0, s.length()) > 60) s = s.substring(0, s.offsetByCodePoints(0, 60)).trim();  // a name may have 255 bytes, and one sign up to 4
        return s.isEmpty() ? "RocsU" : s;
    }

    /** The newest log has the plain name. `opened`: a line that tells when RocsU was opened. A log from another time is kept, one for each game. */
    static File save(File folder, String game, String text, String opened) throws IOException {
        Files.createDirectories(folder.toPath());
        String name = fileName(game);
        File f = new File(folder, name + ".txt");
        if (f.exists() && !new String(Files.readAllBytes(f.toPath()), "UTF-8").contains(opened)) Files.move(f.toPath(), new File(folder, name + " (older).txt").toPath(), StandardCopyOption.REPLACE_EXISTING);
        Files.write(f.toPath(), text.getBytes("UTF-8"));
        return f;
    }
}
