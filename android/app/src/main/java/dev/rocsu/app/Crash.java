package dev.rocsu.app;

import android.app.ActivityManager;
import android.app.ApplicationExitInfo;
import android.content.Context;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;

/**
 * Why a program's process ended, as Android saw it: which thread broke, and where. A program that crashes cannot say that itself.
 * Android keeps a file about every crash, in the form of its tombstone.proto. We take names, addresses and the message out of it, and never the memory
 * and the registers that it also holds: those can be parts of a game.
 */
class Crash {
    /** What Android knows about the newest end of our game process since `since` (milliseconds), or "" if it knows nothing (yet). */
    static String since(Context c, long since) {
        for (ApplicationExitInfo i : c.getSystemService(ActivityManager.class).getHistoricalProcessExitReasons(null, 0, 8)) {
            if (i.getTimestamp() < since || !i.getProcessName().endsWith(":game")) continue;
            StringBuilder s = new StringBuilder("Android says why it ended: ").append(reason(i));
            if (i.getDescription() != null) s.append(" (").append(i.getDescription()).append(")");
            s.append(", memory in use ").append(i.getPss() / 1024).append(" MB\n");
            if (i.getReason() == ApplicationExitInfo.REASON_CRASH_NATIVE) try (InputStream in = i.getTraceInputStream()) {
                s.append(in == null ? "Android kept no more about it\n" : tell(in.readAllBytes()));
            } catch (IOException | RuntimeException e) { s.append("What Android kept about it cannot be read: ").append(e).append('\n'); }
            return s.toString();
        }
        return "";
    }
    private static String reason(ApplicationExitInfo i) {
        switch (i.getReason()) {
            case ApplicationExitInfo.REASON_CRASH_NATIVE: return "a crash";
            case ApplicationExitInfo.REASON_CRASH: return "a crash in the app's own part";
            case ApplicationExitInfo.REASON_ANR: return "it did not answer";
            case ApplicationExitInfo.REASON_LOW_MEMORY: return "the device was out of memory";
            case ApplicationExitInfo.REASON_SIGNALED: return "it was ended by signal " + i.getStatus();
            case ApplicationExitInfo.REASON_EXIT_SELF: return "it ended itself with " + i.getStatus();
            default: return "reason " + i.getReason();
        }
    }

    /** One field of a protobuf message: a number, or a piece of the file. */
    private static class Field { int id; long number; int from, to; }
    private static List<Field> fields(byte[] b, int from, int to) {
        List<Field> all = new ArrayList<>();
        int[] at = {from};
        while (at[0] < to) {
            long key = varint(b, at, to);
            Field f = new Field();
            f.id = (int) (key >>> 3);
            switch ((int) key & 7) {
                case 0: f.number = varint(b, at, to); break;
                case 1: at[0] += 8; break;
                case 5: at[0] += 4; break;
                case 2:
                    long size = varint(b, at, to);
                    if (size < 0 || size > to - at[0]) throw new IllegalStateException("damaged");
                    f.from = at[0]; f.to = at[0] += (int) size;
                    break;
                default: throw new IllegalStateException("damaged");
            }
            all.add(f);
        }
        return all;
    }
    private static long varint(byte[] b, int[] at, int to) {
        long v = 0;
        for (int shift = 0; shift < 64; shift += 7) {
            if (at[0] >= to) throw new IllegalStateException("damaged");
            byte x = b[at[0]++];
            v |= (long) (x & 127) << shift;
            if (x >= 0) return v;
        }
        throw new IllegalStateException("damaged");
    }
    private static String text(byte[] b, Field f) { String s = new String(b, f.from, f.to - f.from, StandardCharsets.UTF_8); return s.length() > 300 ? s.substring(0, 300) : s; }

    static String tell(byte[] b) {
        StringBuilder s = new StringBuilder();
        List<Field> all = fields(b, 0, b.length);
        long broken = 0;
        for (Field f : all) if (f.id == 6) broken = f.number;
        for (Field f : all) {
            if (f.id == 10) {  // the signal
                String name = "", code = "", at = "";
                for (Field g : fields(b, f.from, f.to)) {
                    if (g.id == 2) name = text(b, g);
                    if (g.id == 4) code = text(b, g);
                    if (g.id == 9) at = ", at address " + Long.toHexString(g.number);
                }
                s.append("  ").append(name).append(' ').append(code).append(at).append('\n');
            }
            if (f.id == 14 && f.to > f.from) s.append("  message: ").append(text(b, f)).append('\n');
            if (f.id == 15) for (Field g : fields(b, f.from, f.to)) if (g.id == 1) s.append("  likely: ").append(text(b, g)).append('\n');
        }
        for (Field f : all) if (f.id == 16) {  // the threads: number and thread
            Field thread = null;
            long id = 0;
            for (Field g : fields(b, f.from, f.to)) { if (g.id == 1) id = g.number; if (g.id == 2) thread = g; }
            if (thread == null || id != broken) continue;
            int frames = 0;
            for (Field g : fields(b, thread.from, thread.to)) {
                if (g.id == 2) s.append("  thread ").append(text(b, g)).append('\n');
                if (g.id != 4 || frames++ >= 24) continue;
                String file = "", function = "";
                long pc = 0, in = 0;
                for (Field h : fields(b, g.from, g.to)) {
                    if (h.id == 1) pc = h.number;
                    if (h.id == 4) function = text(b, h);
                    if (h.id == 5) in = h.number;
                    if (h.id == 6) file = text(b, h);
                }
                s.append("  #").append(frames - 1).append(' ').append(file.substring(file.lastIndexOf('/') + 1)).append(" +").append(Long.toHexString(pc));
                if (!function.isEmpty()) s.append(' ').append(function).append('+').append(in);
                s.append('\n');
            }
        }
        return s.toString();
    }
}
