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
            String out = start("rocsu-cli", "slow", rpx, "messages");
            same(out, "hello.expected");
            return lastLine(out);
        });
        test("Our Wii U test program, translated", () -> {
            File a = new File(work, "a.rocsu"), b = new File(work, "b.rocsu");
            start("rocsu-cli", "build", rpx, a.getPath());
            start("rocsu-cli", "build", rpx, b.getPath());
            if (!Arrays.equals(Files.readAllBytes(a.toPath()), Files.readAllBytes(b.toPath()))) throw new Failed("two builds are not the same");
            String out = start("rocsu-cli", "play", rpx, a.getPath(), "messages");  // stops with an error if code was missing from the build
            same(out, "hello.expected");
            return lastLine(out);
        });
        test("Memory, threads, locks, timers and files, 100 runs", () -> system(100));
        test("The timing of sound, 10 runs", () -> {
            String sound = new File(files, "sound.rpx").getPath();
            File build = new File(work, "sound.rocsu");
            start("rocsu-cli", "build", sound, build.getPath());
            for (int n = 0; n < 10; n++) same(start("rocsu-cli", "play", sound, build.getPath(), "messages", "shuffle=" + n), "sound.expected");
            return "10 runs, all the same";
        });
        test("What sounds sound like, 3 runs", () -> {
            String mix = new File(files, "mix.rpx").getPath();
            File build = new File(work, "mix.rocsu");
            start("rocsu-cli", "build", mix, build.getPath());
            for (int n = 0; n < 3; n++) same(start("rocsu-cli", "play", mix, build.getPath(), "messages", "shuffle=" + n), "mix.expected");
            return "3 runs, all the same";
        });
        test("Start like a game, 10 times", () -> {
            String boot = new File(files, "boot.rpx").getPath();
            File build = new File(work, "boot.rocsu"), game = new File(work, "boot");
            new File(game, "content").mkdirs();
            start("rocsu-cli", "build", boot, build.getPath());
            for (int n = 1; n <= 10; n++) {
                File save = new File(work, "bootsave" + n);  // the program expects that there are no saves yet
                clear(save);
                String out = start("rocsu-cli", "play", boot, build.getPath(), "files=" + game.getPath(), "save=" + save.getPath(), "messages", "until=gx2.GX2Init", "shuffle=" + n);
                if (!out.equals("ready for graphics\n")) throw new Failed("start " + n + ": " + shorten(out));
                clear(save);
            }
            return "10 starts reached the first graphics call";
        });
        for (String program : new String[] {"triangle", "cube", "textured", "states"}) {
            int still = program.equals("triangle") ? 200 : program.equals("states") ? 16 : 150;  // the number of a picture that does not move
            String rpxOf = new File(files, program + ".rpx").getPath();
            File build = new File(work, program + ".rocsu"), drawn = new File(work, "drawn.txt");
            test("What our " + program + " program tells the graphics chip", () -> {
                start("rocsu-cli", "build", rpxOf, build.getPath());
                start("rocsu-cli", "play", rpxOf, build.getPath(), "messages", "graphics=record:" + drawn.getPath());
                StringBuilder s = new StringBuilder();
                for (byte b : java.security.MessageDigest.getInstance("SHA-256").digest(Files.readAllBytes(drawn.toPath()))) s.append(String.format("%02x", b));
                if (!lastLine(read(new File(files, program + ".expected"))).startsWith(s.toString())) throw new Failed("different from Linux");
                return "the same as on Linux";
            });
            test("Vulkan draws the right picture, " + program, () -> {
                String out = start("rocsu-cli", "play", rpxOf, build.getPath(), "messages", "graphics=vulkan", "compare=" + still + ":" + new File(files, program + ".ppm").getPath());
                for (String line : out.split("\n")) if (line.startsWith("picture " + still + " is right")) return line;
                throw new Failed(shorten(out));
            });
        }
        test("Translated shaders calculate right on this graphics chip", () -> start("test_shader", "draw").trim().replace("\n", "\n    "));
        test("Every kind of texture is read right on this graphics chip", () -> start("test_texture", "draw").trim().replace("\n", "\n    "));
        test("Where the points of textures are", () -> lastLine(start("test_texture", "layouts")));
        test("Damaged shaders", () -> lastLine(start("test_shader", "damaged")));
        report.accept("\n" + (failed == 0 ? "ALL " + passed + " TESTS PASSED" : failed + " TESTS FAILED, " + passed + " passed"));
        return failed == 0;
    }

    /** Our test of the console's system. Every run lets the threads take turns in another order. */
    private String system(int runs) throws Exception {
        File game = new File(work, "game"), data = new File(game, "content/data"), build = new File(work, "system.rocsu");
        data.mkdirs();
        new File(game, "meta").mkdirs();
        java.nio.ByteBuffer numbers = java.nio.ByteBuffer.allocate(200_000);
        for (int k = 0; k < 50_000; k++) numbers.putInt(k);
        Files.write(new File(data, "numbers.bin").toPath(), numbers.array());
        Files.write(new File(data, "small.txt").toPath(), "small\n".getBytes("UTF-8"));
        Files.write(new File(data, "empty").toPath(), new byte[0]);
        Files.write(new File(game, "meta/meta.xml").toPath(), "<menu><region type=\"hexBinary\" length=\"4\">00000004</region></menu>".getBytes("UTF-8"));
        String rpx = new File(files, "system.rpx").getPath(), archive = new File(files, "system.wua").getPath();
        start("rocsu-cli", "build", rpx, build.getPath());
        for (int n = 0; n < runs; n++) {
            String from = "files=" + (n % 2 == 0 ? game.getPath() : archive), save = "save=" + new File(work, "save").getPath();
            try {
                same(n % 10 == 9 ? start("rocsu-cli", "slow", rpx, from, save, "messages", "shuffle=" + n) : start("rocsu-cli", "play", rpx, build.getPath(), from, save, "messages", "shuffle=" + n), "system.expected");
            } catch (Failed e) { throw new Failed("run " + n + " of " + runs + ": " + e.getMessage()); }
        }
        return runs + " runs, all the same";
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

    private static void clear(File f) {
        File[] in = f.listFiles();
        if (in != null) for (File x : in) clear(x);
        f.delete();
    }
    private static String read(File f) throws IOException { return new String(Files.readAllBytes(f.toPath()), "UTF-8"); }
    private static String shorten(String s) { return s.length() > 3000 ? s.substring(0, 3000) + "\n..." : s; }
    private static String lastLine(String s) { String t = s.trim(); return t.substring(t.lastIndexOf('\n') + 1); }
}
