package dev.rocsu.app;

import java.io.File;
import java.io.IOException;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.concurrent.TimeUnit;
import java.util.function.Consumer;

/**
 * Runs the same test programs as scripts/test.sh, each in its own process, so a crash cannot close the app.
 * There is no Android code in here, so it can be tried on a PC too.
 */
class DeviceTests {
    private static class Failed extends Exception { Failed(String why) { super(why); } }
    private interface Test { String run() throws Exception; }  // returns a short result, or throws

    private final File programs, files, work;
    private final Consumer<String> report;
    private int passed, failed;

    /** programs: the folder with lib*.so. files: hello.rpx and expected answers. work: a private folder. */
    DeviceTests(File programs, File files, File work, Consumer<String> report) {
        this.programs = programs; this.files = files; this.work = work; this.report = report;
    }

    boolean runAll() {
        String rpx = new File(files, "hello.rpx").getPath();
        test("PowerPC rules", () -> lastLine(start("test_ppc")));
        test("Interpreter against QEMU's answers", () -> {
            String ours = start("test_qemu", "digest", "1000");
            same(ours, "qemu.expected");
            return ours.split("\n").length + " instructions x 1000 cases";
        });
        test("Damaged program files", () -> lastLine(start("test_loader", rpx)));
        test("Saved builds", () -> lastLine(start("test_savefile")));
        for (int part = 0; part < 4; part++) {
            String p = "" + part;
            test("Translator, every instruction, part " + (part + 1) + " of 4", () -> lastLine(start("test_translator", "singles", p, "4")));
        }
        test("Translator, fast path", () -> lastLine(start("test_translator", "fast")));
        test("Translator, 10000 random programs", () -> lastLine(start("test_translator", "programs")));
        test("Our Wii U test program, interpreter", () -> {
            String out = start("rocsu-cli", "slow", rpx);
            same(out, "hello.expected");
            return lastLine(out);
        });
        test("Our Wii U test program, translated", () -> {
            File a = new File(work, "a.rocsu"), b = new File(work, "b.rocsu");
            start("rocsu-cli", "build", rpx, a.getPath());
            start("rocsu-cli", "build", rpx, b.getPath());
            if (!Arrays.equals(Files.readAllBytes(a.toPath()), Files.readAllBytes(b.toPath()))) throw new Failed("two builds are not the same");
            String out = start("rocsu-cli", "play", rpx, a.getPath());  // stops with an error if code was missing from the build
            same(out, "hello.expected");
            return lastLine(out);
        });
        report.accept("\n" + (failed == 0 ? "ALL " + passed + " TESTS PASSED" : failed + " TESTS FAILED, " + passed + " passed"));
        return failed == 0;
    }

    private void test(String name, Test t) {
        long begin = System.nanoTime();
        String line;
        try {
            line = "PASSED: " + name + "\n    " + t.run();
            passed++;
        } catch (Exception e) {
            line = "FAILED: " + name + "\n    " + (e instanceof Failed ? e.getMessage() : e.toString());
            failed++;
        }
        report.accept(line + String.format(java.util.Locale.ROOT, " (%.1f s)", (System.nanoTime() - begin) / 1e9));
    }

    private String start(String program, String... args) throws Failed, IOException, InterruptedException {
        List<String> command = new ArrayList<>();
        command.add(new File(programs, "lib" + program + ".so").getPath());
        command.addAll(Arrays.asList(args));
        File out = new File(work, "out.txt"), err = new File(work, "err.txt");
        Process p = new ProcessBuilder(command).directory(work).redirectOutput(out).redirectError(err).start();
        if (!p.waitFor(5, TimeUnit.MINUTES)) {
            p.destroyForcibly().waitFor();
            throw new Failed("took longer than 5 minutes\n" + shorten(read(out)));
        }
        int code = p.exitValue();
        if (code != 0) throw new Failed((code > 128 ? "crashed, signal " + (code - 128) : "error code " + code) + "\n" + shorten(read(out) + read(err)));
        return read(out);
    }

    private void same(String got, String expectedFile) throws Failed, IOException {
        String[] a = got.split("\n"), b = read(new File(files, expectedFile)).split("\n");
        if (Arrays.equals(a, b)) return;
        StringBuilder s = new StringBuilder("different from Linux:");
        int shown = 0;
        for (int i = 0; i < Math.max(a.length, b.length) && shown < 10; i++) {
            String x = i < a.length ? a[i] : "(nothing)", y = i < b.length ? b[i] : "(nothing)";
            if (!x.equals(y)) { s.append("\n  here:  ").append(x).append("\n  Linux: ").append(y); shown++; }
        }
        throw new Failed(s.toString());
    }

    private static String read(File f) throws IOException { return new String(Files.readAllBytes(f.toPath()), "UTF-8"); }
    private static String shorten(String s) { return s.length() > 3000 ? s.substring(0, 3000) + "\n..." : s; }
    private static String lastLine(String s) { String t = s.trim(); return t.substring(t.lastIndexOf('\n') + 1); }
}
