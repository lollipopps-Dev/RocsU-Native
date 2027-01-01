package dev.rocsu.app;

import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.Enumeration;
import java.util.List;
import java.util.Locale;
import java.util.regex.Matcher;
import java.util.regex.Pattern;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;

/**
 * Graphics drivers that the user added, like Turnip. A driver is a .zip file with a library and usually a meta.json that names it, as other emulators use them.
 * Each gets a folder of its own among our private files: Android loads no code from anywhere else. RocsU brings none and downloads none.
 */
class Drivers {
    static class Refused extends Exception { Refused(String why) { super(why); } }
    private static final long MOST = 300L << 20;
    private final File home, trying;
    Drivers(File files) { home = new File(files, "drivers"); trying = trying(files); }

    /** Names the driver that a program was started with, until that program shows pictures. If it is still there later, the driver did not work. */
    static File trying(File files) { return new File(files, "driver-tried"); }

    static class Driver {
        final File folder, library;
        final String title;
        Driver(File folder, File library, String title) { this.folder = folder; this.library = library; this.title = title; }
        String id() { return folder.getName(); }
    }

    List<Driver> all() {
        List<Driver> found = new ArrayList<>();
        File[] folders = home.listFiles(File::isDirectory);
        if (folders != null) for (File f : folders) if (!f.getName().endsWith(".part")) try { found.add(read(f, f.getName())); } catch (Refused | IOException e) { /* half of one: adding it again replaces it */ }
        found.sort((a, b) -> a.title.compareToIgnoreCase(b.title));
        return found;
    }
    Driver find(String id) { for (Driver d : all()) if (d.id().equals(id)) return d; return null; }

    /** Takes a driver out of a .zip file. */
    Driver add(File zip) throws Refused, IOException {
        String name = zip.getName().replaceAll("(?i)\\.(adpkg\\.)?zip$", "").replaceAll("[^A-Za-z0-9._-]+", "-").replaceAll("^[.-]+", "");
        if (name.isEmpty()) name = "driver";
        File part = new File(home, name + ".part"), to = new File(home, name);
        delete(part);
        if (!part.mkdirs()) throw new IOException("no folder for the driver can be made");
        try {
            long all = 0;
            try (ZipFile z = new ZipFile(zip)) {
                for (Enumeration<? extends ZipEntry> e = z.entries(); e.hasMoreElements(); ) {
                    ZipEntry one = e.nextElement();
                    String file = one.getName().substring(one.getName().lastIndexOf('/') + 1);  // no folders, so nothing can land outside of ours
                    if (one.isDirectory() || !(file.endsWith(".so") || file.equals("meta.json"))) continue;
                    File out = new File(part, file);
                    try (InputStream in = z.getInputStream(one); OutputStream o = Files.newOutputStream(out.toPath())) {
                        byte[] b = new byte[1 << 16];
                        for (int n; (n = in.read(b)) > 0; o.write(b, 0, n)) if ((all += n) > MOST) throw new Refused("This file is too large for a graphics driver.");
                    }
                    out.setReadOnly();
                }
            } catch (java.util.zip.ZipException e) { throw new Refused("This .zip file is damaged. Download it again."); }
            read(part, name);
            delete(to);
            if (!part.renameTo(to)) throw new IOException("the driver cannot be saved");
        } finally { delete(part); }
        return read(to, name);
    }
    /** Whether the first place in a report of a crash is in this library. */
    static boolean inside(String report, String library) { return report.contains("#0 " + library + " "); }
    void remove(Driver d) { delete(d.folder); }

    private static Driver read(File folder, String otherwise) throws Refused, IOException {
        File meta = new File(folder, "meta.json");
        String json = meta.length() > 0 && meta.length() < 100_000 ? new String(Files.readAllBytes(meta.toPath()), "UTF-8") : "";
        String wanted = value(json, "libraryName"), title = value(json, "name"), version = value(json, "driverVersion");
        File library = wanted.isEmpty() || wanted.contains("/") ? null : new File(folder, wanted);
        if (library == null) {  // no name in it: the one that sounds like Vulkan, or the only one
            File[] files = folder.listFiles((d, n) -> n.endsWith(".so"));
            if (files != null) for (File f : files) if (files.length == 1 || f.getName().toLowerCase(Locale.ROOT).contains("vulkan")) library = f;
        }
        if (library == null || !library.isFile()) throw new Refused("There is no graphics driver in this .zip file.");
        byte[] head = new byte[20];
        try (InputStream in = Files.newInputStream(library.toPath())) { if (in.readNBytes(head, 0, 20) < 20 || head[0] != 0x7F || head[1] != 'E' || head[2] != 'L' || head[3] != 'F' || head[4] != 2 || (head[18] & 0xFF) != 0xB7 || head[19] != 0) throw new Refused("This driver is not for ARM64 devices."); }
        String least = value(json, "minApi");
        if (least.matches("\\d{1,3}") && Integer.parseInt(least) > android.os.Build.VERSION.SDK_INT) throw new Refused("This driver needs a newer Android.");
        if (title.isEmpty()) title = otherwise;
        return new Driver(folder, library, version.isEmpty() || title.contains(version) ? title : title + " (" + version + ")");
    }
    private static String value(String json, String name) {
        Matcher m = Pattern.compile("\"" + name + "\"\\s*:\\s*\"?([^\",}\\n]*)").matcher(json);
        String v = m.find() ? m.group(1).trim() : "";
        return v.length() > 80 ? v.substring(0, 80) : v;
    }
    private static void delete(File f) { File[] in = f.listFiles(); if (in != null) for (File g : in) delete(g); f.delete(); }

    // --- did it work? ------------------------------------------------------------------------------

    void tryNow(Driver d) throws IOException { Files.write(trying.toPath(), d.id().getBytes("UTF-8")); }
    /** The driver that showed no picture last time, or "". Says it only once. */
    String failed() {
        try { return trying.exists() ? new String(Files.readAllBytes(trying.toPath()), "UTF-8") : ""; } catch (IOException e) { return ""; } finally { trying.delete(); }
    }
}
