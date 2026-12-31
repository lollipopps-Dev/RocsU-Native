/* RocsU Native's own test of how a game starts: apps, accounts, saves, controllers, microphone, and then the graphics.
   No Nintendo code. The run must stop at GX2Init. It is built four times: STUCK, EARLY and BUSY never get there, each in its own way. */
typedef unsigned int u32; typedef int s32; typedef unsigned char u8; typedef unsigned short u16; typedef unsigned long long u64; typedef long long s64;
extern void OSReport(const char*, ...), OSSleepTicks(s64), exit(int);
extern void ProcUIInit(void (*)(void)), ProcUIShutdown(void), ProcUIDrawDoneRelease(void), ProcUIRegisterCallback(u32, u32 (*)(void*), void*, u32); extern u32 ProcUIProcessMessages(int);
extern u32 Initialize__Q2_2nn3actFv(void); extern u8 GetSlotNo__Q2_2nn3actFv(void);
extern int SAVEInit(void), SAVEInitSaveDir(u8), SAVEOpenFile(void*, void*, u8, const char*, const char*, u32*, u32), SAVEGetStat(void*, void*, u8, const char*, u32*, u32), SAVEOpenDir(void*, void*, u8, const char*, u32*, u32), SAVEFlushQuota(void*, void*, u8, u32), SAVEGetFreeSpaceSize(void*, void*, u8, u64*, u32);
extern int SAVEOpenFileOtherNormalApplication(void*, void*, u32, u8, const char*, const char*, u32*, u32), SAVEGetStatOtherNormalApplication(void*, void*, u32, u8, const char*, u32*, u32); extern void SAVEShutdown(void);
extern int FSInit(void), FSAddClient(void*, u32), FSOpenFile(void*, void*, const char*, const char*, u32*, u32), FSCloseFile(void*, void*, u32, u32), FSReadFile(void*, void*, void*, u32, u32, u32, u32, u32), FSWriteFile(void*, void*, const void*, u32, u32, u32, u32, u32), FSReadDir(void*, void*, u32, u32*, u32), FSCloseDir(void*, void*, u32, u32); extern void FSInitCmdBlock(void*);
extern int VPADRead(int, u32*, u32, s32*), VPADControlMotor(int, const u8*, u8), VPADBASEGetHeadphoneStatus(int); extern void VPADStopMotor(int), VPADGetTPCalibratedPoint(int, u16*, const u16*);
extern void KPADInitEx(void*, u32), KPADEnableDPD(int), KPADDisableDPD(int), KPADSetMplsWorkarea(void*), WPADControlMotor(int, int), WPADDisconnect(int); extern u32 KPADReadEx(int, void*, u32, s32*), KPADGetMplsWorkSize(void);
extern s32 WPADProbe(int, u32*), WPADControlSpeaker(int, u32, void*), WPADSendStreamData(int, void*, u32); extern int WPADCanSendStreamData(int), WPADEnableURCC(int); extern u8 WPADGetSpeakerVolume(void);
extern int MICInit(u32, u32, void*, s32*), MICOpen(int), MICClose(int), MICUninit(int), MICGetState(int, u32, u32*), MICSetState(int, u32, u32), MICGetStatus(int, void*), MICSetDataConsumed(int, int);
extern void GX2Init(u32*);

volatile u32 filled = 1;  /* elf2rpl wants some data that is not zero */
static u32 failures;
#define CHECK(x) do { if (!(x)) { failures++; OSReport("FAILED: line %d: %s\n", __LINE__, #x); } } while (0)
#define NOT_FOUND (-6)
#define ANY 0xFFFFFFFFu

static u8 client[0x1700] __attribute__((aligned(64))), block[0xA80] __attribute__((aligned(64))), buffer[64] __attribute__((aligned(64)));
static int same(const char* a, const char* b) { while (*a && *a == *b) a++, b++; return *a == *b; }

static char order[8]; static u32 orders;
static u32 note(void* letter) { order[orders++] = *(const char*)letter; return 0; }
static void saveNow(void) { CHECK(!"nobody asked for a save"); }
static void apps(void) {
  ProcUIInit(saveNow);
  ProcUIRegisterCallback(2, note, "c", 30); ProcUIRegisterCallback(2, note, "a", 10); ProcUIRegisterCallback(2, note, "b", 20);
  ProcUIRegisterCallback(0, note, "X", 0); ProcUIRegisterCallback(1, note, "Y", 0);  /* not at the end, but when the app changes */
  for (int i = 0; i < 100; i++) CHECK(ProcUIProcessMessages(1) == 0);
  ProcUIDrawDoneRelease();
  CHECK(orders == 0);
  ProcUIShutdown(); CHECK(same(order, "abc"));
  ProcUIShutdown(); CHECK(orders == 3);  /* once only */
  ProcUIInit(saveNow);
  CHECK(ProcUIProcessMessages(0) == 0);
}

static void saves(void) {
  u32 file, stat[0x19], entry[0x164 / 4]; u64 room = 0;
  CHECK(Initialize__Q2_2nn3actFv() == 0); const u8 me = GetSlotNo__Q2_2nn3actFv(); CHECK(me == 1);
  FSInit(); FSAddClient(client, 0); FSInitCmdBlock(block);
  CHECK(SAVEInitSaveDir(me) == NOT_FOUND);              /* not before SAVEInit */
  CHECK(SAVEInit() == 0); CHECK(SAVEInit() == 0);
  CHECK(SAVEGetStat(client, block, me, "a.bin", stat, ANY) == NOT_FOUND);
  CHECK(SAVEOpenFile(client, block, me, "a.bin", "w", &file, ANY) == NOT_FOUND);  /* there is no folder yet */
  CHECK(SAVEInitSaveDir(me) == 0); CHECK(SAVEInitSaveDir(me) == 0); CHECK(SAVEInitSaveDir(255) == 0); CHECK(SAVEInitSaveDir(5) == NOT_FOUND);
  for (int k = 0; k < 2; k++) {                         /* ours, and the one for everybody, are two different places */
    const u8 slot = k ? 255 : me;
    for (int i = 0; i < 64; i++) buffer[i] = i * 3 + k;
    CHECK(SAVEOpenFile(client, block, slot, "a.bin", "w", &file, ANY) == 0);
    CHECK(FSWriteFile(client, block, buffer, 1, 64 - k, file, 0, ANY) == 64 - k); CHECK(FSCloseFile(client, block, file, ANY) == 0);
    CHECK(SAVEFlushQuota(client, block, slot, ANY) == 0);
  }
  for (int i = 0; i < 64; i++) buffer[i] = 0;
  CHECK(SAVEOpenFile(client, block, me, "a.bin", "r", &file, ANY) == 0); CHECK(FSReadFile(client, block, buffer, 1, 64, file, 0, ANY) == 64); CHECK(FSCloseFile(client, block, file, ANY) == 0);
  for (int i = 0; i < 64; i++) CHECK(buffer[i] == (u8)(i * 3));
  CHECK(SAVEGetStat(client, block, 255, "a.bin", stat, ANY) == 0 && stat[4] == 63);
  CHECK(FSOpenFile(client, block, "/vol/save/80000001/a.bin", "r", &file, ANY) == 0); CHECK(FSCloseFile(client, block, file, ANY) == 0);
  CHECK(SAVEOpenDir(client, block, me, "", &file, ANY) == 0); CHECK(FSReadDir(client, block, file, entry, ANY) == 0 && same((char*)entry + 0x64, "a.bin"));
  CHECK(FSReadDir(client, block, file, entry, ANY) == -2); CHECK(FSCloseDir(client, block, file, ANY) == 0);
  CHECK(SAVEGetStat(client, block, 5, "a.bin", stat, ANY) == NOT_FOUND);
  CHECK(SAVEGetStatOtherNormalApplication(client, block, 0x1234, me, "a.bin", stat, ANY) == NOT_FOUND);
  CHECK(SAVEOpenFileOtherNormalApplication(client, block, 0x1234, me, "a.bin", "r", &file, ANY) == NOT_FOUND);
  CHECK(SAVEGetFreeSpaceSize(client, block, me, &room, ANY) == 0 && room > 1 << 20);
  SAVEShutdown(); CHECK(SAVEInit() == 0);
}

static void controllers(void) {
  u32 pad[0xAC / 4 + 1], type = 0; s32 error = 9; const u16 raw[4] = {1, 2, 3, 4}; u16 point[4]; static u32 ring[4];
  pad[0xAC / 4] = 0x12345678; pad[0] = 77;
  int got = 0;
  for (int i = 0; i < 1000 && !got; i++) { got = VPADRead(0, pad, 1, &error); CHECK(got ? error == 0 : error == -1); if (!got) OSSleepTicks(62156); }
  CHECK(got == 1 && pad[0] == 0 && pad[1] == 0 && pad[3] == 0 && pad[0xAC / 4] == 0x12345678);
  CHECK(((u16*)pad)[0x56 / 2] == 0 && ((u16*)pad)[0x58 / 2] == 3 && ((u8*)pad)[0xA1] == 0xC0);
  CHECK(VPADRead(1, pad, 1, &error) == 0 && error == -2);
  VPADGetTPCalibratedPoint(0, point, raw); CHECK(point[0] == 0 && point[1] == 719 && point[3] == 4);
  CHECK(VPADControlMotor(0, buffer, 8) == 0); VPADStopMotor(0); CHECK(VPADBASEGetHeadphoneStatus(0) == 0);
  CHECK(KPADReadEx(0, pad, 1, &error) == 0 && error == -5);
  CHECK(KPADGetMplsWorkSize() == 0x5FE0); KPADSetMplsWorkarea(buffer); KPADInitEx(0, 0); KPADEnableDPD(0); KPADDisableDPD(0); WPADEnableURCC(1);
  for (int i = 0; i < 4; i++) { CHECK(KPADReadEx(i, pad, 1, &error) == 0 && error == -2); CHECK(WPADProbe(i, &type) == -1 && type == 253); }
  WPADControlMotor(0, 1); WPADDisconnect(0); CHECK(WPADControlSpeaker(0, 1, 0) == -1); CHECK(WPADCanSendStreamData(0) == 0); CHECK(WPADSendStreamData(0, buffer, 20) == -1); CHECK(WPADGetSpeakerVolume() == 0);
  CHECK(MICInit(0, 0, ring, &error) == -1 && error == -8);
  CHECK(MICOpen(0) == -7 && MICOpen(-1) == -2 && MICClose(0) == -7 && MICUninit(0) == -7 && MICGetState(0, 0, &type) == -7 && MICSetState(0, 0, 0) == -7 && MICGetStatus(0, ring) == -7 && MICSetDataConsumed(0, 1) == -7);
}

void start(void) {
  apps(); saves(); controllers();
  OSReport(failures ? "SOMETHING FAILED\n" : "ready for graphics\n");
#if defined(STUCK)
  for (;;) OSSleepTicks(62156);
#elif defined(EARLY)
  exit(0);
#elif defined(BUSY)
  for (volatile u32 forever = 1; forever;) {}
#endif
  GX2Init(0);
  OSReport("this must not be seen\n");
}
