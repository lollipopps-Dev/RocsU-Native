// The thread between reading a program's drawings and the graphics chip (runtime/gfx/relay.cpp), with a chip that is slow on purpose.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>
#include "../runtime/gfx/gpu.h"

using namespace rocsu::gfx;
static int bad;
static void check(bool right, const char* what) { if (!right) { bad++; printf("WRONG: %s\n", what); } }

struct Slow : Renderer {
  std::vector<std::string>& did;
  std::atomic<uint32_t>& pictures;
  Slow(std::vector<std::string>& d, std::atomic<uint32_t>& p) : did(d), pictures(p) {}
  void say(std::string s) { std::this_thread::sleep_for(std::chrono::microseconds(300)); did.push_back(std::move(s)); }
  std::string draw(Draw& d) override {
    std::this_thread::sleep_for(std::chrono::microseconds(300));
    std::string s = "draw " + std::to_string(d.mesh);
    for (const Uniform& u : d.uniforms) for (uint32_t k = 0; k < u.size; k++) s += " " + std::to_string(u.data[k]);
    for (const TextureUse& t : d.textures) s += " texture " + std::to_string(t.texture->id);
    for (uint8_t v : d.vertices) s += " v" + std::to_string(v);
    did.push_back(s);
    return d.mesh == 7 ? "graphics: this chip cannot draw a seven" : "";
  }
  std::string clear(const Target& c, const float* rgba, const Target&, const float* depth, const uint32_t* stencil) override {
    say("clear " + std::to_string(c.address) + (rgba ? " color " + std::to_string(int(rgba[2])) : "") + (depth ? " depth" : "") + (stencil ? " stencil " + std::to_string(*stencil) : ""));
    return "";
  }
  std::string copy(const Target& a, const Target& b) override { say("copy " + std::to_string(a.address) + " " + std::to_string(b.address)); return ""; }
  std::string show(const Target& a, bool gamepad, uint32_t w, uint32_t h, bool) override { say("show " + std::to_string(a.address) + (gamepad ? " gamepad " : " tv ") + std::to_string(w) + "x" + std::to_string(h)); return ""; }
  void forget(uint64_t id) override { say("forget " + std::to_string(id)); }
  bool keepsMeshes() const override { return true; }
  void forgetMesh(uint64_t id) override { say("forget mesh " + std::to_string(id)); }
  std::string swap() override { say("swap"); pictures++; return pictures == 5 ? "graphics: the chip is gone" : ""; }
  std::string finish() override { say("finish"); return ""; }
};

int main() {
  std::vector<std::string> did, expected;
  std::atomic<uint32_t> pictures{0}, done{0};
  int left = 0;
  auto relay = makeRelay(std::make_unique<Slow>(did, pictures));
  relay->leftOut = [&](std::string& e, bool draw) { if (e.find("cannot") == std::string::npos) return false; left += draw; return true; };
  relay->pictureDone = [&] { done++; };
  uint8_t numbers[3] = {}, more[2] = {};
  std::weak_ptr<const Texture> old;
  for (uint32_t picture = 1; picture <= 4; picture++) {
    for (int k = 0; k < 40; k++) {
      Draw d{};
      numbers[0] = uint8_t(k); numbers[1] = uint8_t(picture); numbers[2] = 9; more[0] = uint8_t(100 + k); more[1] = 1;
      d.uniforms = {{0, 0, numbers, 3}, {1, 1, more, 2}};
      auto t = std::make_shared<Texture>();
      t->id = 1000 * picture + k;
      old = t;
      d.textures.resize(1);
      d.textures[0].texture = t;
      d.vertices = {uint8_t(k + 1), 5};
      d.mesh = k;
      expected.push_back("draw " + std::to_string(k) + " " + std::to_string(k) + " " + std::to_string(picture) + " 9 " + std::to_string(100 + k) + " 1 texture " + std::to_string(t->id) + " v" + std::to_string(k + 1) + " v5");
      check(relay->draw(d).empty(), "a draw is an error at once");
      numbers[0] = numbers[1] = numbers[2] = more[0] = 255;  // the program goes on and changes its memory
      relay->forget(t->id); expected.push_back("forget " + std::to_string(t->id));
    }
    float color[4] = {1, 2, 3, 4}, depth = 1;
    uint32_t stencil = 6;
    Target a, b;
    a.address = 16 * picture; b.address = 5;
    relay->clear(a, color, b, &depth, nullptr); expected.push_back("clear " + std::to_string(16 * picture) + " color 3 depth");
    relay->clear(a, nullptr, b, nullptr, &stencil); expected.push_back("clear " + std::to_string(16 * picture) + " stencil 6");
    color[2] = 77; stencil = 88;
    relay->copy(a, b); expected.push_back("copy " + std::to_string(16 * picture) + " 5");
    relay->show(b, picture % 2, 3, 4, false); expected.push_back(picture % 2 ? "show 5 gamepad 3x4" : "show 5 tv 3x4");
    relay->forgetMesh(picture); expected.push_back("forget mesh " + std::to_string(picture));
    check(relay->swap().empty(), "a swap failed"); expected.push_back("swap");
    check(pictures + 1 >= picture, "more than one picture behind");
  }
  check(relay->finish().empty() && relay->settle().empty(), "finish failed"); expected.push_back("finish");
  check(did == expected, "not the same things in the same order");
  for (size_t k = 0; k < std::min(did.size(), expected.size()); k++) if (did[k] != expected[k]) { printf("  %zu: %s, and not %s\n", k, did[k].c_str(), expected[k].c_str()); break; }
  check(left == 4, "the drawings that this chip cannot do are not left out");
  check(old.expired(), "a texture is kept although nothing needs it any more");
  check(done == 4, "not every picture was reported");
  for (int k = 0; k < 5000; k++) relay->forget(1);  // more than there is room for: it must wait, and not lose any
  check(relay->settle().empty(), "settle failed");
  check(did.size() == expected.size() + 5000, "jobs were lost");
  relay->swap();
  check(relay->settle() == "graphics: the chip is gone", "an error of the chip is not told");
  Draw d{};
  const size_t before = did.size();
  relay->draw(d);
  check(relay->swap() == "graphics: the chip is gone" && relay->settle() == "graphics: the chip is gone" && did.size() == before, "it goes on after an error");
  check(done == 4, "a picture that failed was reported");
  relay.reset();
  printf(bad ? "%d things are wrong\n" : "all as expected\n", bad);
  return bad != 0;
}
