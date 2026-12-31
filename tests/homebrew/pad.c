/* RocsU Native's own test of the GamePad: every button goes down once and up once, then the sticks. tests/run_pad.sh is the user. No Nintendo code. */
typedef unsigned int u32; typedef int s32; typedef float f32;
extern void OSReport(const char*, ...), exit(int), OSSleepTicks(long long); extern long long OSGetTime(void); extern int VPADRead(int, void*, u32, s32*); extern void VPADGetTPCalibratedPoint(int, void*, const void*);
extern int MICInit(u32, u32, void*, s32*), MICOpen(int), MICClose(int), MICUninit(int), MICGetState(int, u32, u32*), MICGetStatus(int, void*), MICSetDataConsumed(int, int);
typedef unsigned short u16; extern int VPADControlMotor(int, const void*, int); extern void VPADStopMotor(int);
static int round100(float v) { return (int)(v * 100 + (v < 0 ? -0.5f : 0.5f)); }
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
  /* motion: every new state, once it stays */
  float seen[24], told[24]; int same = 0, poses = 0; const float* f = (const float*)pad;
  for (int k = 0; k < 24; k++) seen[k] = told[k] = 0;
  while (poses < 7) {
    if (VPADRead(0, pad, 1, &error) != 1) { OSSleepTicks(62156); continue; }
    int changed = 0, news = 0;
    for (int k = 0; k < 18; k++) {  /* force, its size; turning; axes */
      float v = f[(k < 3 ? 0x1C / 4 + k : k < 6 ? 0x38 / 4 + k - 3 : k < 15 ? 0x6C / 4 + k - 6 : k == 15 ? 0x28 / 4 : 0x30 / 4 + k - 16)];
      if (v != seen[k]) changed = 1; if (v != told[k]) news = 1;
      seen[k] = v;
    }
    same = changed ? 0 : same + 1;
    if (!news || same < 10) continue;
    for (int k = 0; k < 18; k++) { told[k] = seen[k]; OSReport("%d%s", round100(seen[k]), k == 17 ? "\n" : k % 3 == 2 ? ", " : " "); }
    poses++;
  }
  VPADRead(0, pad, 1, &error);
  /* vibration: half a second, and weaker for another half; then one that is stopped; and too much */
  static const unsigned char on[15] = {255, 255, 255, 255, 255, 255, 255, 15, 0, 0x55, 0x55, 0x55, 0x55, 0x55, 0x15};
  static const unsigned char full[15] = {255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255};
  int e = VPADControlMotor(0, on, 120);
  OSSleepTicks(62156 * 1300ll);
  e |= VPADControlMotor(0, full, 120); OSSleepTicks(62156 * 300); VPADStopMotor(0); OSSleepTicks(62156 * 300);
  for (int k = 0; k < 12; k++) if (VPADControlMotor(0, full, 120)) { e |= k << 8; break; }
  OSSleepTicks(62156 * 100); e |= VPADControlMotor(0, 0, 0); OSSleepTicks(62156 * 200);
  OSReport("vibration %s\n", e == 5 << 8 || e == 6 << 8 ? "right" : "wrong");
  exit(0);
}
