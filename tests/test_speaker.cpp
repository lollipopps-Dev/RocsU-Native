// The place where sound waits for the speaker: no clicks and no holes, although pieces come at uneven times and the clocks differ a little.
#include <cstdio>
#include <cstdlib>
#include "../core/os/limiter.h"
#include "../core/os/speaker.h"
using rocsu::Speaker;
#define CHECK(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); return 1; } } while (0)

int main() {
  for (double fast : {0.997, 1.0, 1.003}) {  // the speaker's clock next to the console's
    Speaker s;
    double phase = 0, taken = 0;
    uint32_t made = 0;
    int16_t piece[288], out[2 * 192];
    int last = 0, step = 0;
    bool heard = false;
    srand(5);
    for (uint32_t t = 0; t < 60 * 250; t++) {  // a minute, 4 ms (192 samples) at a time
      const uint32_t late = rand() % 8;        // up to 28 ms late, then several at once
      while (made * 144.0 < taken / fast - late * 192.0) {
        for (int k = 0; k < 144; k++, phase += 0.0576) piece[2 * k] = int16_t(20000 * sin(phase)), piece[2 * k + 1] = int16_t(-piece[2 * k]);
        s.put(piece, 144); made++;
      }
      s.take(out, 192); taken += 192;
      for (int k = 0; k < 192; k++) {
        if (heard || out[2 * k]) step = std::max(step, abs(out[2 * k] - last)), heard = true;
        CHECK(abs(out[2 * k] + out[2 * k + 1]) <= 1);
        last = out[2 * k];
      }
    }
    CHECK(heard);
    CHECK(s.gaps == 0);
    CHECK(step < 20000 * 0.0576 * 1.02);  // as smooth as the wave itself
  }
  {  // nothing comes any more: it fades, then collects before it goes on
    Speaker s;
    int16_t piece[288], out[288];
    for (int16_t& v : piece) v = 16000;
    for (int k = 0; k < 10; k++) s.put(piece, 144);
    s.take(out, 144); CHECK(out[0] == 0);  // too little to begin
    for (int k = 0; k < 10; k++) s.put(piece, 144);
    s.take(out, 144); CHECK(out[0] == 16000);
    for (int k = 0; k < 60; k++) s.take(out, 144);
    CHECK(s.gaps == 1 && out[287] == 0);
    s.put(piece, 144); s.take(out, 144); CHECK(out[287] == 0);
    for (int k = 0; k < 17; k++) s.put(piece, 144);
    s.take(out, 144); CHECK(out[287] == 0);  // after a hole, it collects more than before: 62 ms
    for (int k = 0; k < 4; k++) s.put(piece, 144);
    s.take(out, 144); CHECK(out[287] == 16000);
    // Nobody listens for a long time: it must not end up late by all of that.
    for (int k = 0; k < 1000; k++) s.put(piece, 144);
    s.take(out, 144);
    int left = 0;
    while (s.gaps == 1) s.take(out, 144), left++;
    CHECK(left * 144 < 2 * int(Speaker::WAITING));
  }
  {  // the limiter: nothing changes until it is too loud. Then the shape stays, and it comes back later
    rocsu::Limiter l;
    int32_t in[144];
    int16_t out[288];
    double phase = 0;
    auto piece = [&](double size) { for (int32_t& v : in) v = int32_t(size * sin(phase)), phase += 0.05; l.run(144, [&](uint32_t c, uint32_t k) { return c ? -in[k] : in[k]; }, out); };
    for (int n = 0; n < 50; n++) { piece(32000); for (int k = 0; k < 144; k++) CHECK(out[2 * k] == in[k] && out[2 * k + 1] == -in[k]); }
    CHECK(!l.quieter());
    int cut = 0;
    for (int n = 0; n < 200; n++) { piece(66000); if (n) for (int k = 0; k < 144; k++) cut += abs(out[2 * k]) >= 32767 && abs(in[k]) < 65000; }
    CHECK(l.quieter() && cut == 0);
    for (int n = 0; n < 200; n++) piece(20000);
    CHECK(!l.quieter() && out[2 * 100] == in[100]);
  }
  printf("speaker: ok\n");
}
