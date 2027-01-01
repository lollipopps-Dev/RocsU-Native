package dev.rocsu.app;

import android.content.Context;
import android.os.Environment;
import android.os.storage.StorageManager;
import android.os.storage.StorageVolume;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

/**
 * Shows built games in frontends. A frontend lists files, so every built game gets one small file in one folder, with nothing in it but the game's fingerprint.
 * The idea of such a folder is from Peanuts Native.
 */
class Frontends {
    enum Kind {
        ESDE("ES-DE", "Add RocsU to ES-DE", new String[] {
                "Press \"Add RocsU to ES-DE\" below.",
                "Close ES-DE completely, then open it again.",
                "There is a new system, \"RocsU Native\". Your built games are in it."}),
        DAIJISHO("Daijisho", "Make the file", new String[] {
                "Press \"Make the file\" below.",
                "In Daijisho, open Settings, then Library, then \"Import platform\".",
                "Pick " + FILES + "/" + PLATFORM + ".",
                "Open the new platform \"RocsU Native\", add the folder " + GAMES + " to it, and sync it."}),
        COCOON("Cocoon", "Make the file", new String[] {
                "Press \"Make the file\" below.",
                "In Cocoon, open Settings, then \"Library & Data\", then Platforms, and import a platform.",
                "Pick " + FILES + "/" + PLATFORM + ".",
                "As its ROM folder, choose " + GAMES + ". As its Default Player, choose RocsU Native."}),
        IISU("iisu", "Add RocsU to iisu", new String[] {
                "Open iisu once. Then press \"Add RocsU to iisu\" below: it edits iisu's .json files for you.",
                "Stop iisu in Android's settings (Apps, iisu, \"Force stop\"), then open it again.",
                "On the Wii U console, press Select. Open \"Console Settings\", then \"Edit Console Settings\".",
                "Choose the folder " + GAMES + ", and RocsU Native as the emulator.",
                "If RocsU is gone after an update of iisu, press the button here again."});
        final String title, button;
        final String[] steps;
        Kind(String title, String button, String[] steps) { this.title = title; this.button = button; this.steps = steps; }
    }
    private static final String GAMES = "RocsU-Games", FILES = "Documents/RocsU Frontends", PLATFORM = "RocsU for Daijisho and Cocoon.json";
    private static final String ENDING = ".rocsugame", FIRST = "RocsU Native game", DOOR = "dev.rocsu.app/dev.rocsu.app.Launch";
    private static final String BEGIN = "<!-- RocsU Native: begin -->", END = "<!-- RocsU Native: end -->";

    private final Context context;
    private final Library library;
    private final File storage = Environment.getExternalStorageDirectory();
    Frontends(Context c, Library library) { context = c; this.library = library; }

    // --- one small file for every built game ----------------------------------------------------------

    static boolean isEntry(String name) { return name.toLowerCase(Locale.ROOT).endsWith(ENDING); }
    /** "hash:..." for one of our own files, otherwise null. */
    static String read(InputStream in) throws IOException {
        String[] lines = new String(in.readNBytes(200), "UTF-8").split("\n");
        return lines.length > 1 && lines[0].equals(FIRST) && lines[1].matches("[0-9a-f]{64}") ? "hash:" + lines[1] : null;
    }
    private static String read(File f) { try (InputStream in = Files.newInputStream(f.toPath())) { return read(in); } catch (IOException e) { return null; } }

    /** Brings the folder up to date. Touches no file that is not ours, and keeps games whose storage is just not there. Returns how many there are. */
    int refresh(List<Library.Entry> games) throws IOException {
        File folder = new File(storage, GAMES);
        if (!folder.isDirectory() && !folder.mkdirs()) throw new IOException("the folder " + GAMES + " cannot be made");
        Set<String> right = new HashSet<>();
        for (Library.Entry e : games) {
            if (!e.loaded || e.hash.isEmpty()) continue;
            if (!e.built || !e.problem.isEmpty() || !right.add("hash:" + e.hash)) continue;
            File f = new File(folder, name(e.title) + ENDING);
            if (f.exists() && !("hash:" + e.hash).equals(read(f))) f = new File(folder, name(e.title) + " (" + e.hash.substring(0, 6) + ")" + ENDING);  // two games with one name
            if (!f.exists()) write(f, FIRST + "\n" + e.hash + "\n");
            for (File other : ours(folder)) if (!other.equals(f) && ("hash:" + e.hash).equals(read(other))) other.delete();  // from before its name changed
        }
        for (File f : ours(folder)) if (!library.isBuilt(read(f).substring(5))) f.delete();  // a build from an older version stays in the list: starting it says what to do
        return ours(folder).size();
    }
    private static List<File> ours(File folder) {
        List<File> out = new ArrayList<>();
        File[] all = folder.listFiles((d, n) -> isEntry(n));
        if (all != null) for (File f : all) if (read(f) != null) out.add(f);
        return out;
    }
    private static String name(String title) {
        String s = title.replaceAll("[\\\\/:*?\"<>|\\p{Cntrl}]+", " ").replaceAll("\\s+", " ").trim();
        while (s.startsWith(".")) s = s.substring(1);
        return s.isEmpty() ? "Game" : s.length() > 100 ? s.substring(0, 100).trim() : s;
    }

    // --- telling a frontend about RocsU ---------------------------------------------------------------

    /** Returns what to tell the user. */
    String add(Kind k) throws IOException {
        if (k == Kind.ESDE) return addToEsde();
        if (k == Kind.IISU) return addToIisu();
        try { write(new File(files(), PLATFORM), platform().toString(2) + "\n"); } catch (JSONException e) { throw new IOException(e.getMessage()); }
        return "The file is ready. Go on with step 2.";
    }
    private File files() throws IOException {
        File f = new File(storage, FILES);
        if (!f.isDirectory() && !f.mkdirs()) throw new IOException("the folder " + FILES + " cannot be made");
        return f;
    }
    private List<File> storages() {
        List<File> out = new ArrayList<>();
        out.add(storage);
        for (StorageVolume v : context.getSystemService(StorageManager.class).getStorageVolumes()) if (v.getDirectory() != null && !out.contains(v.getDirectory())) out.add(v.getDirectory());
        return out;
    }

    private String addToEsde() throws IOException {
        File to = null;
        for (File s : storages()) if (to == null && new File(s, "ES-DE").isDirectory()) to = new File(s, "ES-DE/custom_systems");
        boolean found = to != null;
        if (!found) to = new File(files(), "ES-DE/custom_systems");
        if (!to.isDirectory() && !to.mkdirs()) throw new IOException("ES-DE's folder cannot be changed");
        String rules = "    <emulator name=\"ROCSU-NATIVE\">\n        <rule type=\"androidpackage\">\n            <entry>" + DOOR + "</entry>\n        </rule>\n    </emulator>\n";
        String system = "    <system>\n        <name>rocsu</name>\n        <fullname>RocsU Native</fullname>\n        <path>" + new File(storage, GAMES).getPath() + "</path>\n        <extension>" + ENDING + "</extension>\n"
                + "        <command label=\"RocsU Native\">%EMULATOR_ROCSU-NATIVE% %EXTRA_game%=%ROM%</command>\n        <platform>wiiu</platform>\n        <theme>wiiu</theme>\n    </system>\n";
        File a = new File(to, "es_find_rules.xml"), b = new File(to, "es_systems.xml");
        String one = with(a, "ruleList", rules), two = with(b, "systemList", system);  // both are fine before one is written
        keep(a, "ES-DE"); keep(b, "ES-DE");
        write(a, one);
        write(b, two);
        return found ? "RocsU is in ES-DE. Go on with step 2." : "RocsU did not find ES-DE's folder. The files are in " + FILES + "/ES-DE. Copy the folder custom_systems from there into your ES-DE folder.";
    }
    /** The file's text with our part in it, and everything else as it was. */
    private static String with(File f, String list, String part) throws IOException {
        String s = f.exists() ? text(f) : "<?xml version=\"1.0\"?>\n<" + list + ">\n</" + list + ">\n";
        int from = s.indexOf(BEGIN), to = s.indexOf(END);
        if (from >= 0 && to > from) s = s.substring(0, from).stripTrailing() + "\n" + s.substring(to + END.length()).stripLeading();
        int at = s.lastIndexOf("</" + list + ">");
        if (at < 0) throw new IOException("the file " + f.getName() + " in ES-DE's folder custom_systems looks damaged. Nothing was changed");
        return s.substring(0, at).stripTrailing() + "\n    " + BEGIN + "\n" + part + "    " + END + "\n" + s.substring(at);
    }

    private String addToIisu() throws IOException {
        for (File s : storages()) for (String where : new String[] {"Android/media/com.iisulauncher/iiSULauncher/Emuladores", "iiSULauncher/Emuladores"}) {
            File consoles = new File(s, where + "/emuladores.json"), apps = new File(s, where + "/supported_emulators.json");
            if (!consoles.isFile() || !apps.isFile()) continue;
            try {
                Object c = json(text(consoles)), a = json(text(apps));
                if (!addToConsole(c)) throw new IOException("there is no Wii U in iisu's list of consoles. Nothing was changed");
                JSONArray list = appList(a);
                if (list == null) throw new IOException("iisu's list of emulators looks different from the one RocsU knows. Nothing was changed");
                boolean there = false;
                for (int k = 0; k < list.length(); k++) there |= String.valueOf(list.getJSONObject(k).opt("packages")).contains("dev.rocsu.app");
                if (!there) list.put(new JSONObject().put("name", "RocsU Native").put("packages", new JSONArray().put("dev.rocsu.app")));
                keep(consoles, "iisu"); keep(apps, "iisu");
                write(consoles, words(c));
                write(apps, words(a));
            } catch (JSONException e) { throw new IOException("iisu's list of emulators cannot be read. Nothing was changed"); }
            return "RocsU is in iisu's list. Go on with step 2.";
        }
        throw new IOException("RocsU did not find iisu's files. Open iisu once, then try again");
    }
    private static Object json(String s) throws JSONException { return new org.json.JSONTokener(s.startsWith("\uFEFF") ? s.substring(1) : s).nextValue(); }
    private static String words(Object o) throws JSONException { return (o instanceof JSONArray ? ((JSONArray) o).toString(2) : ((JSONObject) o).toString(2)).replace("\\/", "/") + "\n"; }
    /** Looks everywhere for the Wii U, because the lists around it can change. */
    private static boolean addToConsole(Object in) throws JSONException {
        boolean done = false;
        if (in instanceof JSONArray) for (int k = 0; k < ((JSONArray) in).length(); k++) done |= addToConsole(((JSONArray) in).get(k));
        if (!(in instanceof JSONObject)) return done;
        JSONObject o = (JSONObject) in;
        JSONArray emulators = o.optJSONArray("emulators");
        if (emulators == null) { for (java.util.Iterator<String> k = o.keys(); k.hasNext(); ) done |= addToConsole(o.get(k.next())); return done; }
        if (!o.optString("shortName").equalsIgnoreCase("wiiu") && !o.optString("longName").toLowerCase(Locale.ROOT).endsWith("wii u")) return false;
        JSONObject mine = new JSONObject().put("id", "ROCSU").put("name", "RocsU Native (Standalone)").put("routeType", "uri").put("packages", new JSONArray().put("dev.rocsu.app")).put("commands", new JSONArray()
                .put(new JSONObject().put("description", "RocsU Native").put("command", DOOR + " -e game %ROM_PATH%"))  // not the address first: iisu has a problem with it for the Wii U
                .put(new JSONObject().put("description", "RocsU Native (address)").put("command", DOOR + " -a android.intent.action.VIEW -d %ROM_URI%")));
        int at = emulators.length();
        for (int k = 0; k < emulators.length(); k++) if ("ROCSU".equals(emulators.getJSONObject(k).optString("id"))) at = k;
        emulators.put(at, mine);
        JSONArray endings = o.optJSONArray("romExtensions");
        if (endings != null) {
            boolean dot = endings.length() > 0 && endings.optString(0).startsWith("."), there = false;
            String ending = dot ? ENDING : ENDING.substring(1);
            for (int k = 0; k < endings.length(); k++) there |= ending.equals(endings.optString(k));
            if (!there) endings.put(ending);
        }
        return true;
    }
    private static JSONArray appList(Object in) throws JSONException {
        if (in instanceof JSONArray) return ((JSONArray) in).length() > 0 && ((JSONArray) in).optJSONObject(0) != null && ((JSONArray) in).getJSONObject(0).has("packages") ? (JSONArray) in : null;
        if (in instanceof JSONObject) for (java.util.Iterator<String> k = ((JSONObject) in).keys(); k.hasNext(); ) { JSONArray a = appList(((JSONObject) in).get(k.next())); if (a != null) return a; }
        return null;
    }

    /** A platform for Daijisho. Cocoon reads the same kind of file. */
    private static JSONObject platform() throws JSONException {
        String files = "^(?!\\._)(.*)\\.(?:" + ENDING.substring(1) + "|wua)$";
        JSONObject p = new JSONObject().put("name", "RocsU Native").put("uniqueId", "rocsu").put("shortname", "rocsu").put("description", "Wii U games that RocsU Native has built.").put("acceptedFilenameRegex", files)
                .put("scraperSourceList", new JSONArray().put("LIBRETRO:Nintendo - Wii U")).put("boxArtAspectRatioId", 4).put("useCustomBoxArtAspectRatio", false).put("customBoxArtAspectRatio", JSONObject.NULL)
                .put("screenAspectRatioId", 2).put("useCustomScreenAspectRatio", false).put("customScreenAspectRatio", JSONObject.NULL).put("retroAchievementsConsoleIdList", new JSONArray()).put("extra", "");
        JSONArray players = new JSONArray().put(player("RocsU Native", "rocsu.dev.rocsu.app", files, "-n " + DOOR + "\n-e game {file.path}"))
                .put(player("RocsU Native (address)", "rocsu.dev.rocsu.app.uri", files, "-n " + DOOR + "\n-a android.intent.action.VIEW\n-d {file.uri}"));
        return new JSONObject().put("databaseVersion", 14).put("revisionNumber", 1).put("platform", p).put("playerList", players);
    }
    private static JSONObject player(String name, String id, String files, String how) throws JSONException {
        return new JSONObject().put("name", name).put("uniqueId", id).put("description", "Starts games that RocsU Native has built.").put("acceptedFilenameRegex", files).put("amStartArguments", how)
                .put("killPackageProcesses", false).put("killPackageProcessesWarning", false).put("extra", "");
    }

    // --- files ----------------------------------------------------------------------------------------

    private static String text(File f) throws IOException { return new String(Files.readAllBytes(f.toPath()), "UTF-8"); }
    private static void write(File f, String s) throws IOException {  // whole or not at all
        File part = new File(f.getPath() + ".part");
        try { Files.write(part.toPath(), s.getBytes("UTF-8")); Files.move(part.toPath(), f.toPath(), StandardCopyOption.REPLACE_EXISTING); } finally { part.delete(); }
    }
    /** A copy of a frontend's own file from before we changed it for the first time. */
    private void keep(File f, String of) throws IOException {
        File copy = new File(files(), "Before RocsU/" + of + "/" + f.getName());
        if (!f.exists() || copy.exists()) return;
        if (!copy.getParentFile().isDirectory() && !copy.getParentFile().mkdirs()) throw new IOException("no copy could be made first. Nothing was changed");
        Files.copy(f.toPath(), copy.toPath());
    }
}
