package dev.rocsu.app;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.security.MessageDigest;
import java.util.function.IntConsumer;
import java.util.regex.Matcher;
import java.util.regex.Pattern;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

/**
 * Asks GitHub for the newest release of this app and downloads it. Nothing about the user or the device is sent.
 * No Android code, so it can be tried on a PC. Installing is in MainActivity: Android asks the user, and only accepts our signature.
 */
class Updater {
    static final String LATEST = "https://api.github.com/repos/lollipopps-Dev/RocsU-Native/releases/latest";
    static final String FILES = "https://github.com/lollipopps-Dev/RocsU-Native/releases/download/";
    private static final int MAX_ANSWER = 1_000_000, MAX_APP = 500_000_000;

    static class Release {
        String version = "", news = "", url = "", sha256 = "";
        int build;
        long size;
    }
    static class Cancelled extends IOException {}

    private volatile boolean cancelled;
    void cancel() { cancelled = true; }

    /** The newest release, or null if it says too little to install it, like the ones before 0.0.7-a. */
    static Release latest() throws IOException {
        HttpURLConnection c = open(LATEST);
        c.setRequestProperty("Accept", "application/vnd.github+json");
        try (InputStream in = answer(c)) {
            byte[] all = in.readNBytes(MAX_ANSWER);
            return read(new String(all, "UTF-8"));
        } catch (JSONException e) {
            throw new IOException("GitHub's answer cannot be read");
        } finally { c.disconnect(); }
    }

    static Release read(String json) throws JSONException {
        JSONObject o = new JSONObject(json);
        Release r = new Release();
        r.version = o.getString("tag_name").replaceFirst("^v", "");
        String body = o.optString("body").replace("\r", "");
        Matcher build = Pattern.compile("\\(build (\\d{1,8})\\)").matcher(body);
        if (!build.find()) return null;
        r.build = Integer.parseInt(build.group(1));
        int from = body.indexOf("## What's new"), to = body.indexOf("\n## ", from + 1);
        if (from >= 0) r.news = plain(body.substring(body.indexOf('\n', from) + 1, to < 0 ? body.length() : to));
        JSONArray files = o.getJSONArray("assets");
        for (int k = 0; k < files.length(); k++) {
            JSONObject f = files.getJSONObject(k);
            if (!f.getString("name").endsWith(".apk")) continue;
            r.url = f.getString("browser_download_url");
            r.size = f.getLong("size");
            r.sha256 = f.optString("digest").replaceFirst("^sha256:", "");
        }
        return r.url.startsWith(FILES) && r.size > 0 && r.size <= MAX_APP && r.sha256.matches("[0-9a-f]{64}") ? r : null;
    }

    /** The release page's text without its marks. Lines that were only broken for width become one again. */
    private static String plain(String s) {
        return s.trim().replace("**", "").replace("`", "").replaceAll("(?<!\n)\n(?![\n-])", " ").replaceAll("(?m)^- ", "\u2022 ");
    }

    /** Leaves the file only if it is whole and exactly what the release says. */
    void download(Release r, File to, IntConsumer percent) throws IOException {
        boolean good = false;
        HttpURLConnection c = open(r.url);
        try (InputStream in = answer(c); OutputStream out = new FileOutputStream(to)) {
            MessageDigest sha = MessageDigest.getInstance("SHA-256");
            byte[] part = new byte[65536];
            long got = 0;
            for (int n, shown = -1; (n = in.read(part)) > 0; ) {
                if (cancelled) throw new Cancelled();
                got += n;
                if (got > r.size) throw new IOException("the download is larger than the release says");
                sha.update(part, 0, n);
                out.write(part, 0, n);
                int now = (int) (got * 100 / r.size);
                if (now != shown) percent.accept(shown = now);
            }
            if (got != r.size) throw new IOException("the download ended too early");
            StringBuilder hex = new StringBuilder();
            for (byte b : sha.digest()) hex.append(String.format("%02x", b));
            if (!hex.toString().equals(r.sha256)) throw new IOException("the download is damaged");
            good = true;
        } catch (java.security.NoSuchAlgorithmException e) {
            throw new IOException(e);
        } finally {
            c.disconnect();
            if (!good) to.delete();
        }
    }

    private static HttpURLConnection open(String url) throws IOException {
        HttpURLConnection c = (HttpURLConnection) new URL(url).openConnection();
        c.setConnectTimeout(10_000);
        c.setReadTimeout(20_000);
        c.setRequestProperty("User-Agent", "RocsU-Native");  // the usual one would name the device
        return c;
    }
    private static InputStream answer(HttpURLConnection c) throws IOException {
        int code = c.getResponseCode();
        if (code != 200) throw new IOException(code == 403 || code == 429 ? "GitHub is busy, try again in an hour" : "GitHub answered " + code);
        return c.getInputStream();
    }
}
