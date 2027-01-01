/* RocsU Native's own test of the system functions that came with 0.0.15 (and the keyboard, and reading large files): another kind of heap, packing and unpacking, pictures in plain rows, alarms with a tag,
   a core for one thread alone, and everything that needs the internet and has none. It checks itself, and its output is always the same. No Nintendo code. */
typedef unsigned int u32; typedef unsigned char u8; typedef unsigned short u16; typedef signed short s16; typedef unsigned long long u64; typedef long long s64;
typedef struct { u32 w[0x6A0 / 4]; } __attribute__((aligned(8))) Thread;
extern void OSReport(const char*, ...), exit(int), OSSleepTicks(s64), OSCreateAlarm(void*), OSSetAlarmTag(void*, u32), OSCancelAlarms(u32);
extern int OSCreateThread(Thread*, int (*)(int, void*), int, void*, void*, u32, int, u32), OSResumeThread(Thread*), OSJoinThread(Thread*, int*), OSSetAlarm(void*, s64, void*), OSDisableInterrupts(void), OSRestoreInterrupts(int), OSGetSharedData(u32, u32, u8**, u32*);
extern void *MEMInitBlockHeap(void*, void*, void*, void*, u32, u32), *MEMAllocFromBlockHeapEx(void*, u32, int); extern void MEMFreeToBlockHeap(void*, void*);
extern int MEMAddBlockHeapTracking(void*, void*, u32); extern u32 MEMGetTrackingLeftInBlockHeap(void*), MEMGetTotalFreeSizeForBlockHeap(void*), MEMGetAllocatableSizeForBlockHeapEx(void*, int);
typedef struct { const u8* in; u32 inLeft, inAll; u8* out; u32 outLeft, outAll; u32 rest[8]; } Stream;
extern int inflateInit2_(Stream*, int, const char*, int), inflate(Stream*, int), inflateEnd(Stream*), compress(u8*, u32*, const u8*, u32), uncompress(u8*, u32*, const u8*, u32);
extern void GX2Init(void*), GX2CalcSurfaceSizeAndAlignment(u32*), GX2AllocateTilingApertureEx(u32*, u32, u32, u32, u32*, void**), GX2FreeTilingAperture(u32), GX2CopySurface(u32*, u32, u32, u32*, u32, u32); extern u32 GX2GetSurfaceMipPitch(u32*, u32);
extern int FSInit(void), FSAddClient(void*, u32), FSOpenFile(void*, void*, const char*, const char*, u32*, u32), FSCloseFile(void*, void*, u32, u32), FSChangeDir(void*, void*, const char*, u32); extern void FSInitCmdBlock(void*);
extern int SAVEInit(void), SAVEOpenFileOtherApplication(void*, void*, u64, u8, const char*, const char*, u32*, u32), SAVEGetStatOtherApplication(void*, void*, u64, u8, const char*, u32*, u32), SAVEGetSharedDataTitlePath(u64, const char*, char*, u32);
extern u64 _SYSGetSystemApplicationTitleId(u32);
extern int GetMii__Q2_2nn3actFP12FFLStoreData(u8*), GetMiiName__Q2_2nn3actFPw(u16*), IsNetworkAccount__Q2_2nn3actFv(void), GetAccountId__Q2_2nn3actFPc(char*);
extern int Initialize__Q2_2nn2fpFv(void), IsInitialized__Q2_2nn2fpFv(void), LoginAsync__Q2_2nn2fpFPFQ2_2nn6ResultPv_vPv(void (*)(int*, void*), void*), GetFriendList__Q2_2nn2fpFPUiT1UiT3(u32*, u32*, u32, u32);
extern void *__ct__Q3_2nn4boss4TaskFv(void*); extern int Initialize__Q3_2nn4boss4TaskFPCcUi(void*, const char*, u32), IsRegistered__Q3_2nn4boss4TaskCFv(void*), Register__Q3_2nn4boss4TaskFRQ3_2nn4boss11TaskSetting(void*, void*), Unregister__Q3_2nn4boss4TaskFv(void*);
extern void* __ct__Q3_2nn3olv25DownloadPostDataListParamFv(void*); extern void* __ct__Q3_2nn3olv18DownloadedPostDataFv(void*); extern char* GetPostId__Q3_2nn3olv18DownloadedPostDataCFv(void*);
extern int DownloadPostDataList__Q2_2nn3olvFPQ3_2nn3olv19DownloadedTopicDataPQ3_2nn3olv18DownloadedPostDataPUiUiPCQ3_2nn3olv25DownloadPostDataListParam(void*, void*, u32*, u32, void*), GetBodyText__Q3_2nn3olv18DownloadedDataBaseCFPwUi(void*, u16*, u32);
extern int socket(int, int, int), socketclose(int), socketlasterr(void), sendto(int, const void*, u32, int, const void*, int), select(int, void*, void*, void*, int*), inet_pton(int, const char*, u32*); extern const char* inet_ntoa(u32); extern u16 htons(u16);
extern void *curl_easy_init(void), *curl_multi_init(void), curl_easy_cleanup(void*); extern int curl_multi_add_handle(void*, void*), curl_multi_perform(void*, int*), curl_multi_remove_handle(void*, void*), curl_multi_cleanup(void*); extern int* curl_multi_info_read(void*, int*);
extern int IMEnableDim(void), IMDisableDim(void), IMIsDimEnabled(u32*); extern void *OSSetExceptionCallback(u32, void*), DCStoreRangeNoSync(void*, u32), GX2SetPolygonOffsetReg(u32*), GX2ExpandAAColorBuffer(void*), WPADEnableWiiRemote(int); extern u8 WPADGetBatteryLevel(int);
extern char* GetPostId__Q3_2nn3olv18DownloadedDataBaseCFv(void*); extern u64 GetPostDate__Q3_2nn3olv18DownloadedDataBaseCFv(void*); extern void __dt__Q3_2nn3olv18DownloadedDataBaseFv(void*), SetReportTypes__Q3_2nn3olv6ReportFUi(void*, u32);
extern u32 GetCommentCount__Q3_2nn3olv18DownloadedPostDataCFv(void*), GetEmpathyCount__Q3_2nn3olv18DownloadedPostDataCFv(void*), GetExternalImageDataSize__Q3_2nn3olv18DownloadedDataBaseCFv(void*);
extern int Cancel__Q2_2nn3olvFv(void), SetSearchKey__Q3_2nn3olv15UploadParamBaseFPCwUc(void*, const u16*, u8), SetBodyTextMaxLength__Q3_2nn3olv28UploadPostDataByPostAppParamFUi(void*, u32), SetUserPid__Q3_2nn3olv19StartPortalAppParamFUi(void*, u32);
extern int DownloadExternalImageData__Q3_2nn3olv18DownloadedDataBaseCFPvPUiUi(void*, void*, u32*, u32), SetSearchKey__Q3_2nn3olv25DownloadPostDataListParamFPCwUc(void*, const u16*, u8);
extern int SwkbdCreate__3RplFPUcQ3_2nn5swkbd10RegionTypeUiP8FSClient(void*, u32, u32, void*), SwkbdAppearInputForm__3RplFRCQ3_2nn5swkbd9AppearArg(u32*), SwkbdAppearKeyboard__3RplFRCQ3_2nn5swkbd11KeyboardArg(u32*), SwkbdDisappearInputForm__3RplFv(void), SwkbdDisappearKeyboard__3RplFv(void);
extern int SwkbdGetStateInputForm__3RplFv(void), SwkbdGetStateKeyboard__3RplFv(void), SwkbdIsDecideOkButton__3RplFPb(u8*), SwkbdIsDecideCancelButton__3RplFPb(u8*), SwkbdIsNeedCalcSubThreadFont__3RplFv(void), SwkbdIsNeedCalcSubThreadPredict__3RplFv(void), SwkbdIsKeyboardTarget__3RplFPQ3_2nn5swkbd14IEventReceiver(void*);
extern void SwkbdCalc__3RplFRCQ3_2nn5swkbd14ControllerInfo(u32*), SwkbdCalcSubThreadFont__3RplFv(void), SwkbdCalcSubThreadPredict__3RplFv(void), SwkbdDrawTV__3RplFv(void), SwkbdSetEnableOkButton__3RplFb(int), SwkbdDestroy__3RplFv(void); extern u16* SwkbdGetInputFormString__3RplFv(void); extern int SwkbdInitLearnDic__3RplFPv(void*);
extern int FSReadFile(void*, void*, void*, u32, u32, u32, u32, u32), FSReadFileWithPosAsync(void*, void*, void*, u32, u32, u32, u32, u32, u32, void*);

static volatile u32 failures; static const char* part = "start";   /* (the packing tool needs some data with a value) */
#define CHECK(x) do { if (!(x)) { failures++; OSReport("FAILED: %s, line %d: %s\n", part, __LINE__, #x); } } while (0)
#define PART(name) part = name
static void end(void) { OSReport("%s: %s\n", part, failures ? "FAILED" : "ok"); }
#define MS 62156
static int same(const void* a, const void* b, u32 n) { const u8 *x = a, *y = b; while (n--) if (*x++ != *y++) return 0; return 1; }

static u8 room[65536] __attribute__((aligned(4096)));
static void heaps(void) {
  PART("block heap");
  static u32 head[0x80 / 4], tracks[(0x10 + 3 * 0x14) / 4], more[(0x10 + 4 * 0x14) / 4];
  void* h = MEMInitBlockHeap(head, room, room + sizeof room, tracks, sizeof tracks, 1);
  CHECK(h == head && MEMGetTrackingLeftInBlockHeap(h) == 3 && MEMGetTotalFreeSizeForBlockHeap(h) == sizeof room);
  room[0] = 7; u8 *a = MEMAllocFromBlockHeapEx(h, 100, 4), *b = MEMAllocFromBlockHeapEx(h, 1000, 256), *c;
  CHECK(a == room && !a[0] && b == room + 256 && MEMGetTrackingLeftInBlockHeap(h) == 0 && !MEMAllocFromBlockHeapEx(h, 8, 4));   /* room is left, but no track */
  CHECK(!MEMAddBlockHeapTracking(h, more, sizeof more) && MEMAddBlockHeapTracking(h, more, 0x20) == -4 && MEMGetTrackingLeftInBlockHeap(h) == 4);
  c = MEMAllocFromBlockHeapEx(h, 1000, -4096); CHECK(c == room + sizeof room - 4096 && MEMGetTrackingLeftInBlockHeap(h) == 2 && !MEMAllocFromBlockHeapEx(h, sizeof room, 4));
  CHECK(MEMGetTotalFreeSizeForBlockHeap(h) == sizeof room - 2100 && MEMGetAllocatableSizeForBlockHeapEx(h, 4) == sizeof room - 4096 - 1256);
  MEMFreeToBlockHeap(h, c); MEMFreeToBlockHeap(h, a); MEMFreeToBlockHeap(h, a); MEMFreeToBlockHeap(h, b);
  c = MEMAllocFromBlockHeapEx(h, 16, -16); CHECK(c == room + sizeof room - 16); MEMFreeToBlockHeap(h, c);   /* the last piece is known again */
  CHECK(MEMGetTotalFreeSizeForBlockHeap(h) == sizeof room && MEMGetTrackingLeftInBlockHeap(h) == 7 && MEMAllocFromBlockHeapEx(h, sizeof room, 4096) == room);
  end();
}

static void packing(void) {
  PART("packing");
  static u8 data[20000], packed[24000], out[20000];
  for (u32 k = 0; k < sizeof data; k++) data[k] = (k * k >> 7) ^ (k & 15);
  u32 size = sizeof packed, whole = sizeof out; CHECK(!compress(packed, &size, data, sizeof data) && size < sizeof data && size > 100);
  CHECK(!uncompress(out, &whole, packed, size) && whole == sizeof data && same(out, data, sizeof data));
  whole = 100; CHECK(uncompress(out, &whole, packed, size) == -5);   /* not enough room */
  Stream two[2]; u32 at[2] = {0, 0}; int r[2] = {0, 0};              /* two at the same time, in small pieces */
  for (int n = 0; n < 2; n++) { for (u32 k = 0; k < sizeof two[n] / 4; k++) ((u32*)&two[n])[k] = 0; CHECK(!inflateInit2_(&two[n], 15, "1.2.5", sizeof(Stream))); }
  for (u32 k = 0; k < sizeof out; k++) out[k] = 0;
  while (!r[0] || !r[1]) for (int n = 0; n < 2; n++) {
    if (r[n]) continue;
    Stream* s = &two[n]; if (!s->inLeft) { s->in = packed + at[n]; s->inLeft = size - at[n] < 700 ? size - at[n] : 700; at[n] += s->inLeft; }
    s->out = out + s->outAll; s->outLeft = n ? 333 : 4096; if (s->outLeft > sizeof out - s->outAll) s->outLeft = sizeof out - s->outAll;
    r[n] = inflate(s, 0);
  }
  CHECK(r[0] == 1 && r[1] == 1 && two[0].outAll == sizeof data && two[1].outAll == sizeof data && two[0].inAll == size && same(out, data, sizeof data));
  CHECK(!inflateEnd(&two[0]) && inflateEnd(&two[0]) == -2 && !inflateEnd(&two[1]) && inflate(&two[1], 0) == -2);
  end();
}

static void pictures(void) {
  PART("plain rows");
  static u8 tiled[1 << 20] __attribute__((aligned(8192))), line[1 << 20] __attribute__((aligned(8192)));
  GX2Init(0);
  for (int bytes = 1; bytes <= 4; bytes *= 4) {
    u32 a[0x74 / 4] = {1, 200, 100, 1, 1, bytes == 1 ? 1 : 0x1A, 0, 1}, b[0x74 / 4] = {1, 200, 100, 1, 1, bytes == 1 ? 1 : 0x1A, 0, 1}, n = 99; a[12] = 4; b[12] = 16; u8* rows = 0;
    GX2CalcSurfaceSizeAndAlignment(a); GX2CalcSurfaceSizeAndAlignment(b); a[9] = (u32)tiled; b[9] = (u32)line;
    const u32 pitch = GX2GetSurfaceMipPitch(a, 0), other = GX2GetSurfaceMipPitch(b, 0);
#define PLACE(x, y) (bytes == 1 ? ((y) ^ 2) * pitch + ((x) ^ 8) : ((y) * pitch + (x)) * 4)
    for (u32 k = 0; k < sizeof tiled; k++) tiled[k] = line[k] = 0;
    GX2AllocateTilingApertureEx(a, 0, 0, 0, &n, (void**)&rows); CHECK(n < 32 && rows && !rows[0]);
    for (u32 y = 0; y < 100; y++) for (u32 x = 0; x < 200; x++) rows[PLACE(x, y)] = x * 3 + y * 7;
    GX2FreeTilingAperture(n); GX2CopySurface(a, 0, 0, b, 0, 0);      /* another way to get plain rows must find the same points */
    u32 wrong = 0; for (u32 y = 0; y < 100; y++) for (u32 x = 0; x < 200; x++) wrong += line[(y * other + x) * bytes] != (u8)(x * 3 + y * 7);
    CHECK(!wrong);
    GX2AllocateTilingApertureEx(a, 0, 0, 0, &n, (void**)&rows); for (u32 y = 0; y < 100; y++) for (u32 x = 0; x < 200; x++) wrong += rows[PLACE(x, y)] != (u8)(x * 3 + y * 7);
    CHECK(!wrong); GX2FreeTilingAperture(n);
  }
  end();
}

static volatile u32 rang, stop, counted; static void ring(void* a, void* c) { rang |= ((u32*)a)[1]; }
static Thread worker; static u8 stack[8192] __attribute__((aligned(16)));
static int work(int a, void* b) { while (!stop) counted++; return 0; }
static void console(void) {
  PART("alarms, and alone on a core");
  static u32 alarms[3][0x58 / 4] __attribute__((aligned(8)));
  for (u32 k = 0; k < 3; k++) { OSCreateAlarm(alarms[k]); alarms[k][1] = 1 << k; OSSetAlarmTag(alarms[k], k == 1 ? 5 : 6); OSSetAlarm(alarms[k], 20 * MS, ring); }
  OSCancelAlarms(6); for (int n = 0; n < 200 && !rang; n++) OSSleepTicks(MS); OSSleepTicks(5 * MS); CHECK(rang == 2);
  /* A thread that goes first wants this core, and does not get it. */
  CHECK(OSCreateThread(&worker, work, 0, 0, stack + sizeof stack, sizeof stack, 3, 2)); const int was = OSDisableInterrupts(); CHECK(was && !OSDisableInterrupts());
  OSResumeThread(&worker); for (volatile int k = 0; k < 300000; k++); CHECK(!counted); stop = 1; OSRestoreInterrupts(was); int r; CHECK(OSJoinThread(&worker, &r) && !r);
  u8* font = 0; u32 size = 0; CHECK(OSGetSharedData(2, 0, &font, &size) && size > 1000 && font[0] == 0 && font[1] == 1 && !OSGetSharedData(9, 0, &font, &size));
  CHECK(_SYSGetSystemApplicationTitleId(1) >> 32 == 0x50010);
  end();
  PART("folders");
  static u32 client[0x1700 / 4] __attribute__((aligned(64))), block[0xA80 / 4] __attribute__((aligned(64))), stat[25]; u32 f; char path[200];
  FSInit(); CHECK(!FSAddClient(client, 0)); FSInitCmdBlock(block); SAVEInit();
  CHECK(!FSChangeDir(client, block, "/vol/content/data", ~0) && !FSOpenFile(client, block, "numbers.bin", "r", &f, ~0) && !FSCloseFile(client, block, f, ~0) && !FSChangeDir(client, block, "..", ~0) && !FSOpenFile(client, block, "data/numbers.bin", "r", &f, ~0) && !FSCloseFile(client, block, f, ~0));
  CHECK(FSChangeDir(client, block, "/vol/content/nothing", ~0) == -6);
  CHECK(SAVEOpenFileOtherApplication(client, block, 0x0005000010101D00ull, 255, "a", "r", &f, 8) == -6 && SAVEGetStatOtherApplication(client, block, 0x0005000010101D00ull, 255, "a", stat, 8) == -6);
  CHECK(!SAVEGetSharedDataTitlePath(0x0005001B10056000ull, "x.dat", path, sizeof path) && FSOpenFile(client, block, path, "r", &f, 8) == -6 && SAVEGetSharedDataTitlePath(1, "x.dat", path, 20));
  end();
}

static volatile int told; static void login(int* r, void* value) { told = *r < 0 && value == room ? 1 : 2; }
static void offline(void) {
  PART("no internet");
  u8 mii[96]; u16 name[11]; char id[17] = "x"; u32 check = 0;
  CHECK(!GetMii__Q2_2nn3actFP12FFLStoreData(mii) && mii[0] == 3); for (int k = 0; k < 96 * 8; k++) { const u32 top = check >> 15 & 1; check = (check << 1 | (mii[k / 8] >> (7 - k % 8) & 1)) & 0xFFFF; if (top) check ^= 0x1021; }
  CHECK(!check && !GetMiiName__Q2_2nn3actFPw(name) && name[0] == 'R' && name[4] == 'U' && !name[5] && !IsNetworkAccount__Q2_2nn3actFv() && !GetAccountId__Q2_2nn3actFPc(id) && !id[0]);
  u32 many = 7; CHECK(!IsInitialized__Q2_2nn2fpFv() && !Initialize__Q2_2nn2fpFv() && IsInitialized__Q2_2nn2fpFv() && GetFriendList__Q2_2nn2fpFPUiT1UiT3((u32*)room, &many, 0, 100) >= 0 && !many);
  CHECK(!LoginAsync__Q2_2nn2fpFPFQ2_2nn6ResultPv_vPv(login, room)); for (int n = 0; n < 2000 && !told; n++) OSSleepTicks(MS); CHECK(told == 1);
  static u32 task[8], list[0x1000 / 4], post[0xC208 / 4]; task[0] = 5; CHECK(__ct__Q3_2nn4boss4TaskFv(task) == task && !task[0]);
  CHECK(Initialize__Q3_2nn4boss4TaskFPCcUi(task, "toolongname", 1) < 0 && Initialize__Q3_2nn4boss4TaskFPCcUi(task, "report", 1) >= 0 && !IsRegistered__Q3_2nn4boss4TaskCFv(task));
  CHECK(Register__Q3_2nn4boss4TaskFRQ3_2nn4boss11TaskSetting(task, list) >= 0 && IsRegistered__Q3_2nn4boss4TaskCFv(task) && Unregister__Q3_2nn4boss4TaskFv(task) >= 0 && !IsRegistered__Q3_2nn4boss4TaskCFv(task));
  post[0xC204 / 4] = 1; many = 7; __ct__Q3_2nn3olv25DownloadPostDataListParamFv(list); CHECK(__ct__Q3_2nn3olv18DownloadedPostDataFv(post) == post && !post[0xC204 / 4] && !*GetPostId__Q3_2nn3olv18DownloadedPostDataCFv(post) && GetBodyText__Q3_2nn3olv18DownloadedDataBaseCFPwUi(post, name, 5) < 0);
  CHECK(DownloadPostDataList__Q2_2nn3olvFPQ3_2nn3olv19DownloadedTopicDataPQ3_2nn3olv18DownloadedPostDataPUiUiPCQ3_2nn3olv25DownloadPostDataListParam(0, post, &many, 1, list) < 0 && !many);
  u32 a = 0; int time[2] = {0, 2000}; const int s = socket(2, 2, 17);
  CHECK(s > 0 && sendto(s, room, 4, 0, 0, 0) == -1 && socketlasterr() == 30 && !select(s + 1, 0, 0, 0, time) && !socketclose(s) && socketclose(s) == -1 && socketlasterr() == 24);
  CHECK(inet_pton(2, "192.168.1.20", &a) == 1 && a == 0xC0A80114 && !inet_pton(2, "1.2.3", &a) && same(inet_ntoa(a), "192.168.1.20", 13) && htons(0x1234) == 0x1234);
  void *group = curl_multi_init(), *x = curl_easy_init(), *y = curl_easy_init(); int going = 9, left = 9; CHECK(group && x && y && x != y && !curl_multi_add_handle(group, x) && !curl_multi_add_handle(group, y) && !curl_multi_perform(group, &going) && !going);
  int *m = curl_multi_info_read(group, &left); CHECK(m && m[0] == 1 && m[2] == 7 && left == 1); m = curl_multi_info_read(group, &left); CHECK(m && !left && !curl_multi_info_read(group, &left));
  CHECK(!curl_multi_remove_handle(group, x) && !curl_multi_remove_handle(group, y)); curl_easy_cleanup(x); CHECK(curl_easy_init() == x && !curl_multi_cleanup(group));
  post[2] = 0x41000000; post[10] = 1; post[11] = 2; post[0xC00C / 4] = 3; post[0xC010 / 4] = 4;
  CHECK(*GetPostId__Q3_2nn3olv18DownloadedDataBaseCFv(post) == 'A' && GetPostDate__Q3_2nn3olv18DownloadedDataBaseCFv(post) == 0x100000002ull && GetEmpathyCount__Q3_2nn3olv18DownloadedPostDataCFv(post) == 3 && GetCommentCount__Q3_2nn3olv18DownloadedPostDataCFv(post) == 4);
  CHECK(!GetExternalImageDataSize__Q3_2nn3olv18DownloadedDataBaseCFv(post) && DownloadExternalImageData__Q3_2nn3olv18DownloadedDataBaseCFPvPUiUi(post, room, &many, 9) < 0); __dt__Q3_2nn3olv18DownloadedDataBaseFv(post); SetReportTypes__Q3_2nn3olv6ReportFUi(list, 1);
  CHECK(Cancel__Q2_2nn3olvFv() >= 0 && SetSearchKey__Q3_2nn3olv15UploadParamBaseFPCwUc(list, name, 0) >= 0 && SetBodyTextMaxLength__Q3_2nn3olv28UploadPostDataByPostAppParamFUi(list, 9) >= 0 && SetUserPid__Q3_2nn3olv19StartPortalAppParamFUi(list, 9) >= 0 && SetSearchKey__Q3_2nn3olv25DownloadPostDataListParamFPCwUc(list, name, 0) >= 0);
  end();
}
static volatile u32 heard, arrived; static void onText(void* me, void* change) { heard = (u32)me; }
static int is(const u16* s, const char* a) { while (*a && *s == *a) s++, a++; return !*a && !*s; }
static void keyboard(void) {
  PART("keyboard");
  static u8 words[0xA460]; static u32 a[0xE0 / 4], info[5]; static u16 before[] = {'Z', 0}, text[5] = {'X', 0}; u8 b = 9;
  CHECK(SwkbdCreate__3RplFPUcQ3_2nn5swkbd10RegionTypeUiP8FSClient(room, 2, 0, 0) && SwkbdInitLearnDic__3RplFPv(words) && !SwkbdGetStateInputForm__3RplFv());
  int n = 0; while (SwkbdIsNeedCalcSubThreadFont__3RplFv() && n < 20) SwkbdCalcSubThreadFont__3RplFv(), n++; while (SwkbdIsNeedCalcSubThreadPredict__3RplFv() && n < 20) SwkbdCalcSubThreadPredict__3RplFv(), n++; CHECK(n == 6);
  a[0xC8 / 4] = (u32)before; a[0xD0 / 4] = 8;                      /* a form: the keyboard shows the text */
  CHECK(SwkbdAppearInputForm__3RplFRCQ3_2nn5swkbd9AppearArg(a) && SwkbdGetStateInputForm__3RplFv() == 2);
  for (n = 0; n < 500 && !SwkbdIsDecideOkButton__3RplFPb(&b); n++) { SwkbdCalc__3RplFRCQ3_2nn5swkbd14ControllerInfo(info); SwkbdDrawTV__3RplFv(); OSSleepTicks(5 * MS); }
  const u16* got = SwkbdGetInputFormString__3RplFv(); CHECK(n < 500 && !b && !SwkbdIsDecideCancelButton__3RplFPb(0) && (is(got, "Z") || is(got, "Link")));
  CHECK(SwkbdDisappearInputForm__3RplFv() && !SwkbdGetStateInputForm__3RplFv() && !SwkbdIsDecideOkButton__3RplFPb(0));
  static u32 table[4], me[2]; table[3] = (u32)onText; me[0] = (u32)table; text[0] = 0;   /* only the keys: the program shows the text, in its own memory */
  a[0xA8 / 4] = (u32)me; a[0xAC / 4] = (u32)text; a[0xB0 / 4] = 5; a[0xB4 / 4] = ~0; SwkbdSetEnableOkButton__3RplFb(0);
  CHECK(SwkbdAppearKeyboard__3RplFRCQ3_2nn5swkbd11KeyboardArg(a) && SwkbdIsKeyboardTarget__3RplFPQ3_2nn5swkbd14IEventReceiver(me) && SwkbdGetStateKeyboard__3RplFv() == 2);
  for (n = 0; n < 100; n++) { SwkbdCalc__3RplFRCQ3_2nn5swkbd14ControllerInfo(info); CHECK(!SwkbdIsDecideOkButton__3RplFPb(0)); OSSleepTicks(5 * MS); }  /* not before the program allows it */
  SwkbdSetEnableOkButton__3RplFb(1); for (n = 0; n < 500 && !SwkbdIsDecideOkButton__3RplFPb(0); n++) OSSleepTicks(5 * MS);
  CHECK(n < 500 && heard == (u32)me && (is(text, "Rocs") || is(text, "Link")) && SwkbdDisappearKeyboard__3RplFv() && !SwkbdGetStateKeyboard__3RplFv() && !SwkbdIsKeyboardTarget__3RplFPQ3_2nn5swkbd14IEventReceiver(me)); SwkbdDestroy__3RplFv();
  end();
}
static void onRead(void* client, void* block, int result, void* value) { arrived += result == (int)value ? 1 : 100; }
static volatile int reading; static int reads(int a, void* b) {       /* three threads read the same large file, in large and in small pieces */
  static u32 clients[3][0x1700 / 4] __attribute__((aligned(64))), blocks[3][0xA80 / 4] __attribute__((aligned(64))), data[3][50000] __attribute__((aligned(64)));
  u32 f, wrong = 0; FSAddClient(clients[a], 0); FSInitCmdBlock(blocks[a]);
  for (int n = 0; n < 6; n++) {
    u32 piece = a == 2 ? 3000 : 20000 + 15000 * a, at = 0; int got; for (u32 k = 0; k < 50000; k++) data[a][k] = 0;
    if (FSOpenFile(clients[a], blocks[a], "/vol/content/data/numbers.bin", "r", &f, ~0)) return 1000;
    while (at < 50000 && (got = FSReadFile(clients[a], blocks[a], data[a] + at, 4, at + piece > 50000 && n & 1 ? 50000 - at : at + piece > 50000 ? 50000 - at : piece, f, 0, ~0)) > 0) at += got;
    for (u32 k = 0; k < 50000; k++) wrong += data[a][k] != k;
    CHECK(FSReadFile(clients[a], blocks[a], data[a], 4, 10000, f, 0, ~0) == 0);                    /* the end */
    u32 how[3] = {(u32)onRead, 30000, 0}; const u32 was = arrived; if (!a) { CHECK(!FSReadFileWithPosAsync(clients[a], blocks[a], data[a], 4, 40000, 80000, f, 0, ~0, how)); for (int k = 0; k < 2000 && arrived == was; k++) OSSleepTicks(MS); CHECK(arrived == was + 1 && data[a][0] == 20000 && data[a][29999] == 49999); }
    if (FSCloseFile(clients[a], blocks[a], f, ~0)) wrong++;
  }
  return wrong;
}
static void largeFiles(void) {
  PART("large files"); static Thread t[3]; static u8 stacks[3][8192] __attribute__((aligned(16)));
  for (int k = 0; k < 3; k++) { CHECK(OSCreateThread(&t[k], reads, k, 0, stacks[k] + sizeof stacks[k], sizeof stacks[k], 14 + k, k ? 2 : 4)); OSResumeThread(&t[k]); }
  for (int k = 0; k < 3; k++) { int r = -1; CHECK(OSJoinThread(&t[k], &r) && !r); }
  end();
}
static void onError(void) {}
static void settings(void) {
  PART("small settings");
  u32 on = 9; CHECK(!IMIsDimEnabled(&on) && on == 1 && !IMDisableDim() && !IMIsDimEnabled(&on) && !on && !IMEnableDim() && !IMIsDimEnabled(&on) && on == 1);
  CHECK(!OSSetExceptionCallback(2, onError) && OSSetExceptionCallback(2, 0) == onError && !OSSetExceptionCallback(2, 0));
  u32 offset[5] = {0x41800000, 0x3F800000, 0x41800000, 0x3F800000, 0}; DCStoreRangeNoSync(offset, sizeof offset); GX2SetPolygonOffsetReg(offset); GX2ExpandAAColorBuffer(room); WPADEnableWiiRemote(1); CHECK(WPADGetBatteryLevel(0) <= 4);
  end();
}
int start(void) { heaps(); packing(); pictures(); console(); offline(); keyboard(); largeFiles(); settings(); OSReport("end: %s\n", failures ? "FAILED" : "ok"); exit(failures ? 1 : 0); }
