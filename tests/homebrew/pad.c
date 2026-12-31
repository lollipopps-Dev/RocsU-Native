/* RocsU Native's own test of the GamePad: every button goes down once and up once, then the sticks. tests/run_pad.sh is the user. No Nintendo code. */
typedef unsigned int u32; typedef int s32; typedef float f32;
extern void OSReport(const char*, ...), exit(int), OSSleepTicks(long long); extern long long OSGetTime(void); extern int VPADRead(int, void*, u32, s32*); extern void VPADGetTPCalibratedPoint(int, void*, const void*);
extern int MICInit(u32, u32, void*, s32*), MICOpen(int), MICClose(int), MICUninit(int), MICGetState(int, u32, u32*), MICGetStatus(int, void*), MICSetDataConsumed(int, int);
typedef unsigned short u16;
volatile u32 filled = 1;
#define ROOM 0x10000  /* two seconds: this computer may be busy with something else */
static short heard[ROOM] __attribute__((aligned(64)));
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
  /* touch: every tap once, where it was; then a finger that moves */
  u16 point[4]; const u16* touch = (const u16*)((const char*)pad + 0x52);
  int was = 0, taps = 0, sum = 0, moves = 0, x = 0, y = 0;
  for (;;) {
    if (VPADRead(0, pad, 1, &error) != 1) { OSSleepTicks(62156); continue; }
    VPADGetTPCalibratedPoint(0, point, touch);
    if (point[2] != touch[2] || point[3] != touch[3] || (touch[2] ? touch[3] != 0 : touch[3] != 3) || touch[4] != touch[0] || touch[10] != touch[2]) { OSReport("damaged touch\n"); exit(1); }
    if (touch[2] && !was) { taps++; OSReport("touched %u %u\n", point[0], point[1]); }
    else if (touch[2] && (point[0] != x || point[1] != y)) moves++;
    if (!touch[2] && was && (point[0] != x || point[1] != y)) { OSReport("the last place is lost\n"); exit(1); }
    was = touch[2]; x = point[0]; y = point[1]; sum += was;
    if (!was && taps == 4) break;
  }
  OSReport("moved %s, ended at %d %d\n", moves >= 2 ? "yes" : "no", x, y);
  /* the microphone: quiet, then loud, then quiet */
  struct { u32 size; short* at; } room = {ROOM, heard}; struct { u32 flags, waiting, from; } now; u32 speed = 0;
  long long early = OSGetTime(), asked = 0, answered = 0;
  if (MICInit(0, 0, &room, &error) != 0 || error || MICInit(0, 0, &room, &error) != -1 || MICOpen(0) || MICOpen(0) != -5 || MICGetState(0, 0, &speed) || speed != 32000) { OSReport("no microphone\n"); exit(1); }
  int turns = 0, loud = 0, all = 0; long long since = OSGetTime();
  while (turns < 2) {
    OSSleepTicks(62156 * 10);
    asked = OSGetTime(); int bad = MICGetStatus(0, &now); answered = OSGetTime();
    if (bad || now.flags != 7 || now.waiting >= ROOM) { OSReport("wrong state of the microphone\n"); exit(1); }
    int most = 0;
    for (u32 k = 0; k < now.waiting; k++) { int v = heard[(now.from + k) % ROOM]; if (v < 0) v = -v; if (v > most) most = v; }
    all += now.waiting;
    if (MICSetDataConsumed(0, now.waiting)) { OSReport("not read\n"); exit(1); }
    if (now.waiting > 100 && (most > 8000) != loud) { loud = !loud; turns++; }
  }
  int least = (int)(asked - since) / 1943 - 2, most = (int)(answered - early) / 1942 + 2;  /* 32000 in a second */
  OSReport("blown once, samples %s, ", all >= least && all <= most ? "right" : "wrong");
  OSReport("%d %d %d\n", MICSetDataConsumed(0, ROOM - 1), MICClose(0), MICUninit(0));
  exit(0);
}
