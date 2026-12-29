package dev.rocsu.app;

import java.io.File;
import java.io.IOException;
import java.nio.file.Files;

/** Reads the TGA pictures in a dump's meta folder: true colour, 24 or 32 bits, plain or run-length packed. No Android code. */
class Tga {
    final int width, height;
    final int[] pixels;  // 0xAARRGGBB, top row first

    private Tga(int w, int h, int[] p) { width = w; height = h; pixels = p; }

    /** Null if there is no picture, or not one we can read. `step` 2 keeps every second pixel, averaged, and so on. */
    static Tga read(File f, int step) {
        try {
            if (f.length() < 18 || f.length() > 8_000_000) return null;
            byte[] b = Files.readAllBytes(f.toPath());
            int kind = b[2] & 255, w = b[12] & 255 | (b[13] & 255) << 8, h = b[14] & 255 | (b[15] & 255) << 8, size = (b[16] & 255) / 8;
            if (kind != 2 && kind != 10 || size != 3 && size != 4 || w == 0 || h == 0 || w > 4096 || h > 4096 || b[1] != 0) return null;
            int at = 18 + (b[0] & 255);
            int[] all = new int[w * h];
            for (int n = 0; n < all.length; ) {
                int count = all.length, repeat = 0;
                if (kind == 10) { int head = b[at++] & 255; count = (head & 127) + 1; repeat = head & 128; }
                int color = 0;
                for (int k = 0; k < count && n < all.length; k++, n++) {
                    if (k == 0 || repeat == 0) {
                        color = (size == 4 ? (b[at + 3] & 255) << 24 : 0xFF000000) | (b[at + 2] & 255) << 16 | (b[at + 1] & 255) << 8 | b[at] & 255;
                        at += size;
                    }
                    all[n] = color;
                }
            }
            boolean topFirst = (b[17] & 32) != 0;
            int ow = w / step, oh = h / step;
            if (ow == 0 || oh == 0) return null;
            int[] out = new int[ow * oh];
            for (int y = 0; y < oh; y++)
                for (int x = 0; x < ow; x++) {
                    int a = 0, r = 0, g = 0, l = 0;
                    for (int j = 0; j < step; j++) {
                        int row = (topFirst ? y * step + j : h - 1 - y * step - j) * w;
                        for (int i = 0; i < step; i++) { int p = all[row + x * step + i]; a += p >>> 24; r += p >> 16 & 255; g += p >> 8 & 255; l += p & 255; }
                    }
                    int n = step * step;
                    out[y * ow + x] = a / n << 24 | r / n << 16 | g / n << 8 | l / n;
                }
            return new Tga(ow, oh, out);
        } catch (IOException | ArrayIndexOutOfBoundsException e) { return null; }  // damaged: no picture
    }
}
