package dev.rocsu.app;

import java.io.File;
import java.io.IOException;
import java.nio.file.Files;
import java.util.Locale;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/** The folder the user picked: a decrypted dump with code, content and meta. We only ever read from it. No Android code. */
class GameFolder {
    static class Refused extends Exception { Refused(String why) { super(why); } }

    final File folder;
    final String title;  // the game's own name, from meta/meta.xml, or the folder's name
    final File program;  // the .rpx

    GameFolder(File folder) throws Refused {
        this.folder = folder;
        String[] all = folder.list();
        if (all == null) throw new Refused("Cannot read this folder. Please pick it again.");
        File code = child(folder, "code");
        if (code == null) throw new Refused(whyNot(all));
        String[] files = code.list();
        if (files == null) throw new Refused("Cannot read the code folder.");
        String found = null;
        for (String f : files) {
            if (!f.toLowerCase(Locale.ROOT).endsWith(".rpx")) continue;
            if (found != null) throw new Refused("There is more than one .rpx program in the code folder. A dump has only one.");
            found = f;
        }
        if (found == null) throw new Refused("There is no .rpx program in the code folder.");
        program = new File(code, found);
        title = title(folder);
    }

    static boolean looksLikeOne(File folder) { return child(folder, "code") != null; }

    /** Why a folder without a code folder is not a game we can use. */
    static String whyNot(String[] files) {
        for (String f : files) {
            String n = f.toLowerCase(Locale.ROOT);
            if (n.endsWith(".app") || n.endsWith(".h3") || n.equals("title.tmd") || n.equals("title.tik"))
                return "This dump is still encrypted. RocsU Native only opens a decrypted dump, with the folders code, content and meta.";
            if (n.endsWith(".wud") || n.endsWith(".wux") || n.endsWith(".wua"))
                return "This is a disc image or archive. RocsU Native only opens a decrypted dump, with the folders code, content and meta.";
            if (n.endsWith(".rpx")) return "This is the code folder. Go up one, and pick the folder that it is in.";
        }
        return "No game in here. A game folder has code, content and meta in it.";
    }

    private static File child(File folder, String name) {
        File f = new File(folder, name);
        return f.isDirectory() ? f : null;  // Android's shared storage does not care about capital letters
    }

    static String title(File folder) {
        try {
            File meta = new File(folder, "meta/meta.xml");
            if (meta.length() > 0 && meta.length() < 1_000_000) {
                Matcher m = Pattern.compile("<longname_en[^>]*>([^<]*)<").matcher(new String(Files.readAllBytes(meta.toPath()), "UTF-8"));
                if (m.find()) {
                    String t = m.group(1).replace("&lt;", "<").replace("&gt;", ">").replace("&quot;", "\"").replace("&apos;", "'").replace("&amp;", "&").replaceAll("\\s+", " ").trim();
                    if (!t.isEmpty() && t.length() <= 200) return t;
                }
            }
        } catch (IOException e) { /* only a nicer name: the folder's name will do */ }
        return folder.getName();
    }
}
