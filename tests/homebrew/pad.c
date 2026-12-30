/* RocsU Native's own test of the GamePad: every button goes down once and up once, then the sticks. tests/run_pad.sh is the user. No Nintendo code. */
typedef unsigned int u32; typedef int s32; typedef float f32;
extern void OSReport(const char*, ...), exit(int), OSSleepTicks(long long); extern long long OSGetTime(void); extern int VPADRead(int, void*, u32, s32*);
volatile u32 filled = 1;
static u32 pad[0xAC / 4]; static f32* stick = (f32*)&pad[3];
void start(void) {
  u32 last = 0, down = 0, up = 0, twice = 0, wrong = 0; s32 error = 0;
  long long before = OSGetTime(), longest = 0;
  OSReport("ready\n");
  for (;;) {
    long long now = OSGetTime(); if (now - before > longest) longest = now - before; before = now;
    if (VPADRead(0, pad, 1, &error) != 1) { OSSleepTicks(62156); continue; }
    if (pad[1] != (pad[0] & ~last) || pad[2] != (last & ~pad[0])) wrong++;
    twice |= down & pad[1]; down |= pad[1]; up |= pad[2]; last = pad[0];
    for (int k = 0; k < 4; k++) if (stick[k] < -1 || stick[k] > 1) wrong++;
    if (up & 8) break;
  }
  OSReport("down %08x, up %08x, twice %08x, wrong %u\nsticks %d %d %d %d, held %08x\n", down & 0x7FFFF, up & 0x7FFFF, twice & 0x7FFFF, wrong, (int)(stick[0] * 100), (int)(stick[1] * 100), (int)(stick[2] * 100), (int)(stick[3] * 100), last);
  OSReport(longest < 62156250ll * 3 / 2 ? "the clock rested too\n" : "the clock went on during a pause\n");
  exit(0);
}
