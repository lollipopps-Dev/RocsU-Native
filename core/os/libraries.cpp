// The smaller system libraries that a game uses while it starts: switching between apps (proc_ui), accounts (nn_act),
// saves (nn_save), the GamePad (vpad, vpadbase), Wii Remotes (padscore), the microphone (mic) and error messages (erreula).
// Layouts and numbers: wut's headers. Behaviour: learned from Cemu's libraries with the same names.
#include <algorithm>
#include <bit>
#include <cstring>
#include "system.h"

namespace rocsu {
namespace {

void zero(System&, Thread& t) { answer(t, 0); }
void nothing(System&, Thread&) {}

// --- proc_ui: is the game in front? Always, for now: when Android hides the app, the game does not hear of it yet -----------
constexpr uint32_t IN_FRONT = 0, ON_EXIT = 2;
void nextProcUi(System& o, Thread& t) {  // the program's own functions, one after the other, then back to the caller
  System::Chain& c = o.chains[t.addr];
  if (c.left.empty()) { t.s.pc = c.back; o.chains.erase(t.addr); return; }
  const auto [function, value] = c.left.front();
  c.left.pop_front();
  o.call(t, function, value, 0, "rocsuProcUINext");
}

// --- nn_save: our one user is number 1 -----------------------------------------------------------------------------------
constexpr uint32_t COMMON = 0xFF, USER = 0x80000001;
FileError makeFolder(Place& p, const std::string& name) { const FileError e = p.makeFolder({name}); return e == FileError::Exists ? FileError::None : e; }
std::string saveFolder(const System& o, uint32_t slot) {
  if ((slot & 0xFF) == COMMON) return "common";
  char b[16];
  snprintf(b, sizeof b, "%08x", USER);
  return (slot & 0xFF) == 1 && o.saveReady ? b : "";
}
// Does what the file function does, on a file in a save folder. Its arguments are the same, with extra ones before the path.
void asFile(System& o, Thread& t, const char* function, const std::string& start, int path) {
  if (!o.savePath) o.savePath = o.reserve(0x400);
  std::string full = start + "/" + (arg(t, path) ? o.text(arg(t, path), 640) : "");
  memcpy(o.mem + o.savePath, full.c_str(), full.size() + 1);
  t.s.gpr[5] = o.savePath;
  for (int n = 3; path + n - 2 < 8; n++) t.s.gpr[3 + n] = arg(t, path + n - 2);
  for (const System::Function* f = FILE_FUNCTIONS; f->name; f++) if (!strcmp(f->name, function)) return f->run(o, t);
}
template <const char* const& F> void ofGame(System& o, Thread& t) {  // client, command, user, path, ...
  const std::string folder = saveFolder(o, arg(t, 2));
  asFile(o, t, F, folder.empty() ? "/vol/nobody" : "/vol/save/" + folder, 3);
}
template <const char* const& F> void ofOther(System& o, Thread& t) { asFile(o, t, F, "/vol/nobody", 4); }  // another game's saves: there are none
const char* const OPEN = "FSOpenFile"; const char* const STAT = "FSGetStat"; const char* const LIST = "FSOpenDir"; const char* const MAKE = "FSMakeDir"; const char* const REMOVE = "FSRemove";
void renameTwo(System& o, Thread& t, const std::string& start, int path) {  // the two paths and the errors handled begin at this argument
  const uint32_t at = o.reserveOnce(o.twoPaths, 0x800);
  for (uint32_t k = 0; k < 2; k++) { const std::string full = start + "/" + o.text(arg(t, path + int(k)), 640); memcpy(o.mem + at + 0x400 * k, full.c_str(), full.size() + 1); }
  renameFile(o, t, at, at + 0x400, arg(t, path + 2));
}
void renameOfGame(System& o, Thread& t) {  // client, command, user, from, to, errors handled
  const std::string folder = saveFolder(o, arg(t, 2));
  renameTwo(o, t, folder.empty() ? "/vol/nobody" : "/vol/save/" + folder, 3);
}

// --- nn_temp: folders for files that a game does not need for long. Each has a number of 64 bits -----------------------------
std::string temporaryName(uint64_t id) { char b[20]; snprintf(b, sizeof b, "%016llx", (unsigned long long)id); return b; }
template <const char* const& F> void ofTemporary(System& o, Thread& t) { asFile(o, t, F, "/vol/storage_temp/" + temporaryName(arg64(t, 2)), 4); }  // client, command, folder, path, ...
void makeTemporary(System& o, Thread& t) {  // most bytes, which storage, where to put the number
  if (!o.files || !o.files->temporary) return answer(t, uint32_t(FileError::Media));
  const uint64_t id = o.nextTemporary++;
  const FileError e = makeFolder(*o.files->temporary, temporaryName(id));
  if (e == FileError::None) wr64(o.mem, arg(t, 2), id);
  answer(t, uint32_t(e));
}

void initSaveFolder(System& o, Thread& t) {
  const std::string folder = saveFolder(o, arg(t, 0));
  if (folder.empty()) return answer(t, uint32_t(FileError::NotFound));
  answer(t, uint32_t(o.files && o.files->save ? makeFolder(*o.files->save, folder) : FileError::Media));
}

// --- vpad: buttons, sticks, touch, motion and vibration are real. There is no compass: north is always ahead ------------------------
// The touch screen counts from the bottom, and its numbers reach a little over the edges of the picture.
constexpr float LEFT = 92, WIDTH = 3883, BOTTOM = 4095 - 254, HEIGHT = 3694;
void readPad(System& o, Thread& t) {  // which one, where to, room for how many, error
  const uint32_t to = arg(t, 1), error = arg(t, 3);
  const bool there = arg(t, 0) == 0, fresh = there && arg(t, 2) && o.now() >= o.nextPad;
  if (error) o.w32(error, uint32_t(!there ? -2 : fresh ? 0 : -1));
  answer(t, fresh);
  if (!fresh || !o.range(to, 0xAC)) return;
  o.nextPad = o.now() + TICKS_PER_SECOND / 200;  // the console asks the GamePad about 200 times a second
  memset(o.mem + to, 0, 0xAC);
  const Pad::Now is = o.pad ? o.pad->take() : Pad::Now{};
  o.w32(to, is.buttons); o.w32(to + 4, is.buttons & ~o.lastButtons); o.w32(to + 8, o.lastButtons & ~is.buttons);
  o.lastButtons = is.buttons;
  const float sticks[] = {is.left.x, is.left.y, is.right.x, is.right.y};
  for (uint32_t k = 0; k < 4; k++) o.w32(to + 0xC + 4 * k, std::bit_cast<uint32_t>(sticks[k]));
  const Pad::Motion m = o.pad ? o.pad->motion() : Pad::Motion{};
  auto put = [&](uint32_t at, float v) { o.w32(to + at, std::bit_cast<uint32_t>(v)); };
  const float size = std::hypot(m.force[0], m.force[1], m.force[2]);
  put(0x28, size); put(0x2C, m.change);
  put(0x30, size > 0 ? std::hypot(m.force[0], m.force[1]) / size : 1); put(0x34, size > 0 ? -m.force[2] / size : 0);
  for (uint32_t k = 0; k < 3; k++) {
    put(0x1C + 4 * k, m.force[k]); put(0x38 + 4 * k, m.turning[k]); put(0x44 + 4 * k, m.angle[k]);
    for (uint32_t j = 0; j < 3; j++) put(0x6C + 12 * k + 4 * j, m.axes[k][j]);
  }
  const Pad::Finger f = o.pad ? o.pad->finger() : Pad::Finger{};
  for (uint32_t k = 0; k < 3; k++) {  // as it is, and two times smoothed
    const uint32_t at = to + 0x52 + 8 * k;
    wr16(o.mem, at, uint16_t(f.x * WIDTH + LEFT)); wr16(o.mem, at + 2, uint16_t(BOTTOM - f.y * HEIGHT));  // the last place stays
    wr16(o.mem, at + 4, f.down); wr16(o.mem, at + 6, f.down ? 0 : 3);
  }
  wr8(o.mem, to + 0xA0, 0xFF); wr8(o.mem, to + 0xA3, 0xFF);  // volume
  wr8(o.mem, to + 0xA1, 0xC0);                               // battery full
}

void motor(System& o, Thread& t) {  // which one, bits, how many
  const uint32_t count = std::min(arg(t, 2) & 0xFF, 120u);
  if (arg(t, 0) || !o.pad) return answer(t, 0);
  if (!count) return o.pad->calm(), answer(t, 0);
  if (!o.range(arg(t, 1), (count + 7) / 8)) return;
  answer(t, o.pad->shake(o.mem + arg(t, 1), count) ? 0 : uint32_t(-1));
}
void motorStop(System& o, Thread& t) { if (!arg(t, 0) && o.pad) o.pad->calm(); }

void touchedPoint(System& o, Thread& t) {  // which one, where to, from. A point of a picture of 1280 x 720
  const uint32_t to = arg(t, 1), from = arg(t, 2);
  if (!o.range(to, 8) || !o.range(from, 8)) return;
  const float x = (rd16(o.mem, from) - LEFT) * 1280 / WIDTH, y = (BOTTOM - rd16(o.mem, from + 2)) * 720 / HEIGHT;
  const uint32_t rest = o.r32(from + 4);
  wr16(o.mem, to, uint16_t(std::clamp(std::lround(x), 0l, 1279l))); wr16(o.mem, to + 2, uint16_t(std::clamp(std::lround(y), 0l, 719l)));
  o.w32(to + 4, rest);
}

// --- padscore: there are no Wii Remotes -----------------------------------------------------------------------------------
constexpr uint32_t NO_REMOTE = uint32_t(-1);
void noRemote(System&, Thread& t) { answer(t, NO_REMOTE); }

// --- mic: it hears nothing, or somebody who blows into it (a button of the user). There is none without a pad ---------------
constexpr uint32_t NO_MIC = uint32_t(-8), MIC_CLOSED = uint32_t(-7), MIC_SPEED = 32000;
bool micWrong(System& o, Thread& t) {  // a wrong number, or not started
  if (arg(t, 0) <= 1 && o.mic.ready && !arg(t, 0)) return false;
  answer(t, arg(t, 0) > 1 ? uint32_t(-2) : MIC_CLOSED);
  return true;
}
uint32_t micWaiting(const System::Mic& m) { return (m.size + m.write - m.read) % m.size; }
void micHear(System& o) {  // everything since the last time, as if it had come little by little
  System::Mic& m = o.mic;
  if (!m.open) return;
  const uint64_t now = o.now(), all = (now - m.since) * MIC_SPEED / TICKS_PER_SECOND;
  m.since += all * TICKS_PER_SECOND / MIC_SPEED;
  const bool blows = o.pad && o.pad->blows();
  const uint32_t most = std::min<uint32_t>(uint32_t(std::min<uint64_t>(all, m.size)), m.size - 1 - micWaiting(m));  // never over what the program has not read
  for (uint32_t k = 0; k < most; k++) {
    m.random = m.random * 1664525 + 1013904223;
    m.low += (float(int32_t(m.random)) / 2147483648.0f - m.low) * 0.12f;  // air on a microphone is a deep noise
    wr16(o.mem, m.samples + 2 * m.write, blows ? uint16_t(int16_t(std::clamp(m.low * 90000.0f, -32000.0f, 32000.0f))) : 0);
    m.write = (m.write + 1) % m.size;
  }
}
void micInit(System& o, Thread& t) {  // which one, -, {how many samples, where}, error
  auto end = [&](uint32_t error, uint32_t handle) { if (arg(t, 3)) o.w32(arg(t, 3), error); answer(t, handle); };
  if (arg(t, 0) || !o.pad) return end(NO_MIC, uint32_t(-1));
  if (o.mic.ready) return end(uint32_t(-5), uint32_t(-1));
  if (!o.range(arg(t, 2), 8)) return;
  const uint32_t size = o.r32(arg(t, 2)), at = o.r32(arg(t, 2) + 4);
  if (size < 2 || size > 1 << 24) return end(uint32_t(-2), uint32_t(-1));
  if (!o.range(at, 2 * size)) return;
  o.mic = {};
  o.mic.ready = true; o.mic.size = size; o.mic.samples = at;
  o.mic.state[0] = MIC_SPEED; o.mic.state[3] = 0x200; o.mic.state[4] = 1; o.mic.state[7] = o.mic.state[8] = 1;  // speed; the largest volume and its steps are guesses, as in Cemu; echo, choosing by itself
  end(0, 0);
}
template <bool OPEN_IT> void micSwitch(System& o, Thread& t) {
  if (micWrong(o, t)) return;
  if (o.mic.open == OPEN_IT) return answer(t, uint32_t(-5));
  o.mic.open = OPEN_IT; o.mic.since = o.now();
  answer(t, 0);
}
template <bool SET> void micState(System& o, Thread& t) {  // handle, which, value or where to
  if (micWrong(o, t)) return;
  const uint32_t which = arg(t, 1);
  if (which > 8 || which == 6 || (SET && which != 1 && which != 5 && which < 7)) return o.fail("a setting of the microphone that we do not know: " + std::to_string(which));
  if (SET) o.mic.state[which] = arg(t, 2);
  else if (o.range(arg(t, 2), 4)) o.w32(arg(t, 2), o.mic.state[which]);
  answer(t, 0);
}
void micStatus(System& o, Thread& t) {
  if (micWrong(o, t) || !o.range(arg(t, 1), 12)) return;
  micHear(o);
  o.w32(arg(t, 1), 1 | (o.mic.open ? 2 : 0) | 4);  // 16 bits, open, connected
  o.w32(arg(t, 1) + 4, micWaiting(o.mic)); o.w32(arg(t, 1) + 8, o.mic.read);
  answer(t, 0);
}
void micRead(System& o, Thread& t) {  // the program has read so many
  if (micWrong(o, t)) return;
  if (!o.mic.open) return answer(t, uint32_t(-6));
  const uint32_t waiting = micWaiting(o.mic), n = arg(t, 1);
  o.mic.read = (o.mic.read + std::min(n, waiting)) % o.mic.size;
  answer(t, n > waiting ? uint32_t(-81) : 0);
}

const System::Function PROC_UI[] = {
  {"ProcUIInit", [](System& o, Thread&) { o.procUi = true; }},
  {"ProcUIInitEx", [](System& o, Thread&) { o.procUi = true; }},  // its function would be called before the program must leave the screen
  {"ProcUIRegisterCallback", [](System& o, Thread& t) {  // when, function, value, order
    o.procUiCalls.push_back({arg(t, 0), arg(t, 1), arg(t, 2), int32_t(arg(t, 3))});
    std::stable_sort(o.procUiCalls.begin(), o.procUiCalls.end(), [](auto& a, auto& b) { return a.priority < b.priority; });
  }},
  {"ProcUIProcessMessages", [](System&, Thread& t) { answer(t, IN_FRONT); }, true},
  {"ProcUISubProcessMessages", [](System&, Thread& t) { answer(t, IN_FRONT); }, true},
  {"ProcUIDrawDoneRelease", nothing},  // only matters after we asked the game to leave the screen
  {"ProcUIShutdown", [](System& o, Thread& t) {
    if (!o.procUi) return;
    o.procUi = false;
    System::Chain& c = o.chains[t.addr];
    c.back = t.s.lr;
    for (auto& f : o.procUiCalls) if (f.when == ON_EXIT) c.left.push_back({f.function, f.value});
    o.procUiCalls.clear();
    nextProcUi(o, t);
  }},
  {nullptr, nullptr}};

const System::Function NN_ACT[] = {
  {"Initialize__Q2_2nn3actFv", zero}, {"Finalize__Q2_2nn3actFv", zero},
  {"GetPersistentIdEx__Q2_2nn3actFUc", [](System&, Thread& t) { const uint32_t slot = arg(t, 0) & 0xFF; answer(t, slot == 1 || slot == 0xFE ? USER : 0); }},  // 0xFE: the one who plays
  {"GetSlotNo__Q2_2nn3actFv", [](System&, Thread& t) { answer(t, 1); }},
  {nullptr, nullptr}};

const System::Function NN_SAVE[] = {
  {"SAVEInit", [](System& o, Thread& t) { o.saveReady = true; answer(t, 0); }},
  {"SAVEShutdown", [](System& o, Thread&) { o.saveReady = false; }},
  {"SAVEInitSaveDir", initSaveFolder},
  {"SAVEOpenFile", ofGame<OPEN>}, {"SAVEGetStat", ofGame<STAT>}, {"SAVEOpenDir", ofGame<LIST>},
  {"SAVEMakeDir", ofGame<MAKE>}, {"SAVERemove", ofGame<REMOVE>}, {"SAVERename", renameOfGame}, {"SAVEOpenDirOtherNormalApplication", ofOther<LIST>},
  {"SAVEOpenFileOtherNormalApplication", ofOther<OPEN>}, {"SAVEGetStatOtherNormalApplication", ofOther<STAT>},
  {"SAVEFlushQuota", zero},  // a write is never kept waiting
  {"SAVEGetFreeSpaceSize", [](System& o, Thread& t) { wr64(o.mem, arg(t, 3), 256u << 20); answer(t, 0); }, true},  // does not look at the real storage
  {nullptr, nullptr}};

const System::Function NN_TEMP[] = {
  {"TEMPInit", zero}, {"TEMPShutdown", nothing}, {"TEMPCreateAndInitTempDir", makeTemporary},
  {"TEMPShutdownTempDir", [](System& o, Thread& t) { if (o.files && o.files->temporary) removeAll(*o.files->temporary, {temporaryName(arg64(t, 0))}); answer(t, 0); }},
  {"TEMPOpenFile", ofTemporary<OPEN>}, {"TEMPGetStat", ofTemporary<STAT>}, {"TEMPOpenDir", ofTemporary<LIST>}, {"TEMPMakeDir", ofTemporary<MAKE>}, {"TEMPRemove", ofTemporary<REMOVE>},
  {"TEMPRename", [](System& o, Thread& t) { renameTwo(o, t, "/vol/storage_temp/" + temporaryName(arg64(t, 2)), 4); }},
  {"TEMPGetFreeSpaceSize", [](System& o, Thread& t) { wr64(o.mem, arg(t, 4), o.files && o.files->temporary ? std::min<uint64_t>(o.files->temporary->room(), 4ull << 30) : 0); answer(t, 0); }},
  {nullptr, nullptr}};

// --- the network: this console is not connected, like one without a cable. Results are 32 bits: how bad, from which library, and a number ---
constexpr uint32_t failure(uint32_t library, uint32_t number) { return 5u << 29 | library << 20 | number << 7; }
constexpr uint32_t CONNECTION = 13, MIIVERSE = 17, NO_CABLE = 1019999;
void notConnected(System&, Thread& t) { answer(t, failure(CONNECTION, 1)); }
const System::Function NN_AC[] = {
  {"Initialize__Q2_2nn2acFv", zero}, {"Finalize__Q2_2nn2acFv", nothing}, {"Connect__Q2_2nn2acFv", notConnected}, {"ConnectAsync__Q2_2nn2acFv", notConnected}, {"Close__Q2_2nn2acFv", zero},
  {"GetLastErrorCode__Q2_2nn2acFPUi", [](System& o, Thread& t) { o.w32(arg(t, 0), NO_CABLE); answer(t, 0); }},
  {"GetConnectStatus__Q2_2nn2acFPQ3_2nn2ac6Status", [](System& o, Thread& t) { o.w32(arg(t, 0), uint32_t(-1)); answer(t, 0); }},
  {"IsApplicationConnected__Q2_2nn2acFPb", [](System& o, Thread& t) { wr8(o.mem, arg(t, 0), 0); answer(t, 0); }},
  {nullptr, nullptr}};
// Libraries that only matter with a connection. They start, and then there is nothing to do.
const System::Function NSYSNET[] = {{"socket_lib_init", zero, true}, {"socket_lib_finish", zero, true}, {"NSSLInit", zero, true}, {"NSSLFinish", zero, true}, {nullptr, nullptr}};
const System::Function CURL[] = {{"curl_global_init", zero, true}, {"curl_global_init_mem", zero, true}, {"curl_global_cleanup", nothing, true}, {nullptr, nullptr}};

// Miiverse, where people could post messages. It was closed in 2017. Sizes and numbers: Cemu's nn_olv.
void noMiiverse(System&, Thread& t) { answer(t, failure(MIIVERSE, 2003)); }
void accepted(System&, Thread& t) { answer(t, MIIVERSE << 20 | 1 << 7); }
void construct(System& o, Thread& t) { if (!arg(t, 0)) return o.fail("a part of Miiverse without memory"); if (o.range(arg(t, 0), 0x40)) memset(o.mem + arg(t, 0), 0, 0x40); }
const System::Function NN_OLV[] = {
  {"__ct__Q3_2nn3olv15InitializeParamFv", construct}, {"SetWork__Q3_2nn3olv15InitializeParamFPUcUi", accepted}, {"Initialize__Q2_2nn3olvFPCQ3_2nn3olv15InitializeParam", noMiiverse, true}, {"Finalize__Q2_2nn3olvFv", accepted},
  {"__ct__Q3_2nn3olv19UploadPostDataParamFv", nothing}, {"__dt__Q3_2nn3olv15UploadParamBaseFv", nothing}, {"SetBodyText__Q3_2nn3olv15UploadParamBaseFPCw", accepted}, {"SetTopicTag__Q3_2nn3olv15UploadParamBaseFPCw", accepted},
  {"SetExternalImageData__Q3_2nn3olv15UploadParamBaseFPCUcUi", accepted}, {"SetFeeling__Q3_2nn3olv15UploadParamBaseFQ3_2nn3olv7Feeling", accepted}, {"UploadPostData__Q2_2nn3olvFPCQ3_2nn3olv19UploadPostDataParam", noMiiverse, true},
  {"GetErrorCode__Q2_2nn3olvFRCQ2_2nn6Result", [](System& o, Thread& t) { const uint32_t r = o.r32(arg(t, 0)); answer(t, r >> 31 && (r >> 20 & 0x1FF) == MIIVERSE ? (r >> 7 & 0x1FFF) + 1150000 : 1159999); }},
  {nullptr, nullptr}};

// The GamePad's sensors come from Android, which corrects them already.
const System::Function VPAD[] = {
  {"VPADInit", zero}, {"VPADInitGyroAccReviseParam", nothing}, {"VPADEnableGyroAccRevise", nothing}, {"VPADInitGyroZeroDriftMode", nothing}, {"VPADSetGyroZeroDriftMode", nothing},
  {"VPADRead", readPad, true},
  {"VPADGetTPCalibratedPoint", touchedPoint},
  {"VPADControlMotor", motor}, {"VPADStopMotor", motorStop},
  {nullptr, nullptr}};
const System::Function VPADBASE[] = {{"VPADBASEGetHeadphoneStatus", zero}, {nullptr, nullptr}};

const System::Function PADSCORE[] = {
  {"WPADInit", [](System& o, Thread&) { o.remotes = true; }},
  {"KPADInitEx", [](System& o, Thread&) { o.remotes = true; }},
  {"KPADReadEx", [](System& o, Thread& t) { if (arg(t, 3)) o.w32(arg(t, 3), uint32_t(o.remotes ? -2 : -5)); answer(t, 0); }},
  {"KPADEnableDPD", nothing}, {"KPADDisableDPD", nothing}, {"KPADSetMplsWorkarea", nothing},
  {"KPADGetMplsWorkSize", [](System&, Thread& t) { answer(t, 0x5FE0); }},
  {"WPADProbe", [](System& o, Thread& t) { if (arg(t, 1)) o.w32(arg(t, 1), 253); answer(t, NO_REMOTE); }},
  {"WPADControlSpeaker", noRemote}, {"WPADSendStreamData", noRemote},
  {"WPADCanSendStreamData", zero}, {"WPADGetSpeakerVolume", zero},
  {"WPADControlMotor", nothing}, {"WPADDisconnect", nothing}, {"WPADEnableURCC", zero, true}, {"WENCGetEncodeData", zero, true},
  {nullptr, nullptr}};

const System::Function MIC[] = {
  {"MICInit", micInit}, {"MICOpen", micSwitch<true>}, {"MICClose", micSwitch<false>}, {"MICGetState", micState<false>}, {"MICSetState", micState<true>},
  {"MICUninit", [](System& o, Thread& t) { if (!micWrong(o, t)) o.mic = {}, answer(t, 0); }},
  {"MICGetStatus", micStatus}, {"MICSetDataConsumed", micRead},
  {nullptr, nullptr}};

// --- erreula: the console's window for error messages. It is hidden until the game shows a message, and we cannot draw it yet ---
void showError(System& o, Thread& t) {  // kind, -, -, -, number. The texts of the game are not written down
  const uint32_t kind = o.r32(arg(t, 0)), number = o.r32(arg(t, 0) + 16);
  char s[160];
  snprintf(s, sizeof s, "the game wants to show an error message, which RocsU cannot do yet: kind %u, number %03u-%04u", kind, number / 10000, number % 10000);
  o.fail(s);
}
void none(System&, Thread& t) { answer(t, uint32_t(-1)); }  // no button was chosen
const System::Function ERREULA[] = {
  {"ErrEulaCreate__3RplFPUcQ3_2nn7erreula10RegionTypeQ3_2nn7erreula8LangTypeP8FSClient", nothing}, {"ErrEulaDestroy__3RplFv", nothing},
  {"ErrEulaSetVersion__3RplFi", nothing}, {"ErrEulaChangeLang__3RplFQ3_2nn7erreula8LangType", nothing}, {"ErrEulaSetControllerRemo__3RplFQ3_2nn7erreula14ControllerType", nothing}, {"ErrEulaPlayAppearSE__3RplFb", nothing},
  {"ErrEulaAppearError__3RplFRCQ3_2nn7erreula9AppearArg", showError}, {"ErrEulaDisappearError__3RplFv", nothing},
  // Nothing is ever visible, so there is nothing to move or draw, and nobody chose anything.
  {"ErrEulaCalc__3RplFRCQ3_2nn7erreula14ControllerInfo", nothing}, {"ErrEulaDrawTV__3RplFv", nothing}, {"ErrEulaDrawDRC__3RplFv", nothing}, {"ErrEulaGetStateErrorViewer__3RplFv", zero},
  {"ErrEulaIsDecideSelectButtonError__3RplFv", zero}, {"ErrEulaIsDecideSelectLeftButtonError__3RplFv", zero}, {"ErrEulaIsDecideSelectRightButtonError__3RplFv", zero}, {"ErrEulaIsSelectCursorActive__3RplFv", zero},
  {"ErrEulaGetResultType__3RplFv", zero}, {"ErrEulaGetResultCode__3RplFv", none}, {"ErrEulaGetSelectButtonNumError__3RplFv", none}, {"ErrEulaJump__3RplFPCcUi", zero, true},
  // The small sign "you cannot open the HOME menu now". Not drawn yet.
  {"ErrEulaAppearHomeNixSign__3RplFRCQ3_2nn7erreula14HomeNixSignArg", [](System& o, Thread&) { o.homeSign = true; }, true},
  {"ErrEulaIsAppearHomeNixSign__3RplFv", [](System& o, Thread& t) { answer(t, o.homeSign); }}, {"ErrEulaDisappearHomeNixSign__3RplFv", [](System& o, Thread&) { o.homeSign = false; }},
  {nullptr, nullptr}};

const System::Function HELPERS[] = {{"rocsuProcUINext", nextProcUi}, {nullptr, nullptr}};

}  // namespace

const System::Library LIBRARIES[] = {
  {"coreinit", THREAD_FUNCTIONS}, {"coreinit", LOCK_FUNCTIONS}, {"coreinit", MEMORY_FUNCTIONS}, {"coreinit", FILE_FUNCTIONS}, {"coreinit", RUNTIME_FUNCTIONS}, {"coreinit", HELPERS}, {"coreinit", SOUND_HELPERS}, {"coreinit", GRAPHICS_HELPERS},
  {"proc_ui", PROC_UI}, {"nn_act", NN_ACT}, {"nn_save", NN_SAVE}, {"nn_temp", NN_TEMP}, {"nn_ac", NN_AC}, {"nn_olv", NN_OLV}, {"nsysnet", NSYSNET}, {"nlibcurl", CURL}, {"vpad", VPAD}, {"vpadbase", VPADBASE}, {"padscore", PADSCORE}, {"mic", MIC}, {"erreula", ERREULA}, {"gx2", GX2_FUNCTIONS},
  {"snd_core", SOUND_FUNCTIONS}, {"sndcore2", SOUND_FUNCTIONS}, {"snd_user", EFFECT_FUNCTIONS}, {"snduser2", EFFECT_FUNCTIONS},
  {nullptr, nullptr}};

}  // namespace rocsu
