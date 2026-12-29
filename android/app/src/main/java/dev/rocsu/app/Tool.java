package dev.rocsu.app;

import java.io.File;
import java.io.IOException;
import java.io.InputStreamReader;
import java.io.Reader;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.function.Consumer;

/** Runs rocsu-cli in its own process and passes on its text. No Android code, so it can be tried on a PC. */
class Tool {
    static final int CANCELLED = -1;
    private static final int MAX_TEXT = 100_000;  // a program that prints forever must not fill the memory

    private final File program, work;
    private Process process;
    private boolean cancelled;

    Tool(File programs, File work) { program = new File(programs, "librocsu-cli.so"); this.work = work; }

    /** Waits for the end. Returns the exit code (above 128: it crashed) or CANCELLED. */
    int run(Consumer<String> text, String... args) throws IOException, InterruptedException {
        List<String> command = new ArrayList<>();
        command.add(program.getPath());
        command.addAll(Arrays.asList(args));
        Process p;
        synchronized (this) {
            if (cancelled) return CANCELLED;
            p = process = new ProcessBuilder(command).directory(work).redirectErrorStream(true).start();
        }
        int shown = 0;
        char[] buffer = new char[4096];
        try (Reader in = new InputStreamReader(p.getInputStream(), "UTF-8")) {
            for (int n; (n = in.read(buffer)) > 0; ) {
                if (shown < MAX_TEXT) text.accept(new String(buffer, 0, n));
                if (shown < MAX_TEXT && shown + n >= MAX_TEXT) text.accept("\n(too much text: the rest is left out)\n");
                shown = Math.min(MAX_TEXT, shown + n);
            }
        } catch (IOException e) {
            p.destroyForcibly();
            synchronized (this) { if (!cancelled) throw e; }  // cancelling closes the pipe
        }
        int code = p.waitFor();
        synchronized (this) { return cancelled ? CANCELLED : code; }
    }

    synchronized void cancel() {
        cancelled = true;
        if (process != null) process.destroyForcibly();
    }
}
