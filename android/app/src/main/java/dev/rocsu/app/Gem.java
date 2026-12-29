package dev.rocsu.app;

import java.util.Collection;

/** The colors a finished stone can have. A game gets its own when it is built: one that no other built game has, as long as there are any left. */
enum Gem {
    // hue, saturation, and how much brighter or darker than usual
    RUBY("Ruby", 354, .84f, 0), CARNELIAN("Carnelian", 17, .88f, .04f), AMBER("Amber", 36, .92f, .06f), CITRINE("Citrine", 52, .80f, .10f),
    PERIDOT("Peridot", 82, .74f, .02f), EMERALD("Emerald", 145, .84f, -.06f), JADE("Jade", 158, .36f, .02f), TURQUOISE("Turquoise", 176, .74f, .04f),
    TOPAZ("Blue topaz", 200, .66f, .08f), SAPPHIRE("Sapphire", 223, .88f, -.02f), TANZANITE("Tanzanite", 251, .68f, 0), AMETHYST("Amethyst", 278, .66f, 0),
    TOURMALINE("Tourmaline", 314, .78f, 0), ROSE("Rose quartz", 342, .36f, .10f), DIAMOND("Diamond", 205, .08f, .14f), ONYX("Onyx", 240, .14f, -.40f);

    final String title;
    final float hue, saturation, light;
    Gem(String title, float hue, float saturation, float light) { this.title = title; this.hue = hue; this.saturation = saturation; this.light = light; }

    Gem next() { return values()[(ordinal() + 1) % values().length]; }

    /** For small signs on a dark background: clear enough to see, whatever the stone looks like. */
    int color() { return android.graphics.Color.HSVToColor(new float[] {hue, Math.min(.72f, saturation), light < -.2f ? .62f : 1}); }

    static Gem named(String name) {
        for (Gem g : values()) if (g.name().equals(name)) return g;
        return null;
    }
    /** The one that the fewest other games have. Of those, the fingerprint picks. */
    static Gem choose(String fingerprint, Collection<Gem> taken) {
        int[] count = new int[values().length];
        for (Gem g : taken) if (g != null) count[g.ordinal()]++;
        int start = Math.floorMod(fingerprint.hashCode() * 31 + 7, count.length), best = start;
        for (int k = 1; k < count.length; k++) if (count[(start + 5 * k) % count.length] < count[best]) best = (start + 5 * k) % count.length;  // steps of 5 meet all 16
        return values()[best];
    }
}
