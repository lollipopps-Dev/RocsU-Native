// The picture between two pictures, as smooth motion makes it. We know how the true one looks, because we paint all three: a large pattern moves, a smaller
// thing moves another way in front of it, and numbers in the corner stand still. Compared with the simple way, mixing both pictures, ours must be much nearer.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include "../runtime/gfx/vulkan.h"

using Picture = std::vector<uint8_t>;
constexpr int W = 960, H = 540;
static float noise(int x, int y) { uint32_t h = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u; h = (h ^ h >> 13) * 1274126177u; return float((h ^ h >> 16) & 0xFFFF) / 65535; }
static float cloud(float x, float y) {
  float all = 0, much = .5f;
  for (float size : {64.f, 23.f, 9.f}) {
    const float a = x / size, b = y / size, i = std::floor(a), j = std::floor(b), u = a - i, v = b - j, s = u * u * (3 - 2 * u), t = v * v * (3 - 2 * v);
    const int p = int(i), q = int(j);
    all += much * ((noise(p, q) * (1 - s) + noise(p + 1, q) * s) * (1 - t) + (noise(p, q + 1) * (1 - s) + noise(p + 1, q + 1) * s) * t);
    much *= .6f;
  }
  return all;
}
struct Scene { float x, y, thingX, thingY; int kind = 0; float light = 1; };
static Picture paint(const Scene& s) {
  Picture p(size_t(W) * H * 4, 255);
  for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
    float c[3];
    const float a = float(x) + s.x + float(s.kind) * 5000, b = float(y) + s.y;
    c[0] = cloud(a, b); c[1] = cloud(a + 900, b) * .8f; c[2] = s.kind ? .2f : cloud(a, b + 700);
    const float dx = float(x) - s.thingX, dy = float(y) - s.thingY;
    if (dx * dx + dy * dy < 70 * 70) { c[0] = .9f - cloud(dx + 3000, dy) * .3f; c[1] = cloud(dx * 2 + 3000, dy * 2); c[2] = .1f; }
    if (x > 20 && x < 180 && y > 20 && y < 52) { const bool on = noise((x - 20) / 6, (y - 20) / 8) > .5f; c[0] = c[1] = c[2] = on ? 1.f : 0.f; }
    for (int k = 0; k < 3; k++) p[size_t(y * W + x) * 4 + k] = uint8_t(std::min(1.f, c[k] * s.light) * 255 + .5f);
  }
  return p;
}
static double apart(const Picture& a, const Picture& b, int x0 = 0, int y0 = 0, int x1 = W, int y1 = H) {
  double all = 0;
  for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) for (int k = 0; k < 3; k++) { const double d = double(a[size_t(y * W + x) * 4 + k]) - b[size_t(y * W + x) * 4 + k]; all += d * d; }
  return std::sqrt(all / (3.0 * (x1 - x0) * (y1 - y0)));
}
static Picture mixed(const Picture& a, const Picture& b) { Picture m(a.size()); for (size_t k = 0; k < a.size(); k++) m[k] = uint8_t((a[k] + b[k] + 1) / 2); return m; }
static void save(const char* to, const std::string& name, const Picture& p) {
  if (!to) return;
  if (FILE* f = fopen((std::string(to) + "/" + name + ".ppm").c_str(), "wb")) { fprintf(f, "P6\n%d %d\n255\n", W, H); for (size_t k = 0; k < p.size(); k += 4) fwrite(&p[k], 1, 3, f); fclose(f); }
}

int main(int count, char** words) {
  rocsu::gfx::VulkanOptions o;
  o.validate = true;
  std::string e;
  const auto v = rocsu::gfx::makeVulkan(o, e);
  if (!v) { printf("%s\n", e.c_str()); return 1; }
  const char* to = count > 1 ? words[1] : nullptr;
  int bad = 0;
  const auto make = [&](const Picture& a, const Picture& b) { Picture m; if (std::string why = v->middle(a, b, W, H, m); !why.empty()) { printf("%s\n", why.c_str()); exit(1); } return m; };
  struct Case { const char* name; float x, y, thingX, thingY; double most; };  // how far each moves from one picture to the next, and how wrong the result may be for each color
  for (const Case& c : {Case{"slow", 3, 1, -2, 4, 4}, Case{"turning", 24, -6, -10, 16, 4}, Case{"fast", -90, 20, 40, 0, 8}, Case{"still", 0, 0, 30, 12, 6}}) {
    const auto at = [&](float t) { return paint({100 + c.x * t, 50 + c.y * t, 400 + c.thingX * t, 260 + c.thingY * t}); };
    const Picture a = at(0), truth = at(.5f), b = at(1), ours = make(a, b);
    const double wrong = apart(ours, truth), simple = apart(mixed(a, b), truth), corner = apart(ours, truth, 24, 24, 176, 48);
    const bool good = wrong < c.most && (simple < 2 || wrong < simple / 2) && corner < 8;
    printf("%s: %.1f away from the true picture, mixing would be %.1f; numbers that stand still: %.1f%s\n", c.name, wrong, simple, corner, good ? "" : "   WRONG");
    bad += !good;
    save(to, std::string(c.name) + "-ours", ours); save(to, std::string(c.name) + "-true", truth);
  }
  {  // Something large goes past and looks different in every picture: no way fits. It must stay as sharp as the pictures themselves, and not become a smear of both.
    Picture from = paint({100, 50, 300, 260}), into = paint({103, 50, 300, 260});
    for (int y = 140; y < 400; y++) for (int x = 400; x < 800; x++) for (int k = 0; k < 3; k++) from[size_t(y * W + x) * 4 + k] = noise(x / 12, y / 12 + 300 * k) > .5f ? 230 : 20, into[size_t(y * W + x) * 4 + k] = noise(y / 12 + 900, x / 12 + 500 * k) > .5f ? 230 : 20;
    const auto smeared = [&](const Picture& p) { int n = 0; for (int y = 170; y < 370; y++) for (int x = 430; x < 770; x++) for (int k = 0; k < 3; k++) { const int v = p[size_t(y * W + x) * 4 + k]; n += v > 90 && v < 160; } return n / (200 * 340 * 3 / 100.0); };
    const Picture ours = make(from, into);
    const double now = smeared(ours), simple = smeared(mixed(from, into));
    printf("nothing fits: %.0f%% of it is smeared, mixing would be %.0f%%%s\n", now, simple, now < simple / 4 ? "" : "   WRONG");
    bad += now >= simple / 4;
    save(to, "strange-ours", ours);
  }
  const Picture first = paint({100, 50, 400, 260}), other = paint({400, 900, 700, 100, 1});
  const Picture cut = make(first, other);
  if (apart(cut, other) > .01) bad++, printf("WRONG: two scenes were mixed: %.1f\n", apart(cut, other));
  const Picture same = make(first, first);
  if (apart(same, first) > .6) bad++, printf("WRONG: a still picture changed: %.2f\n", apart(same, first));
  const Picture dark = paint({100, 50, 400, 260, 0, .8f}), fade = make(first, dark), half = paint({100, 50, 400, 260, 0, .9f});
  if (apart(fade, half) > 5) bad++, printf("WRONG: getting darker looks like moving: %.1f\n", apart(fade, half));
  printf("getting darker: %.1f\n", apart(fade, half));
  if (!bad) printf("all pictures in between are right\n");
  return bad != 0;
}
