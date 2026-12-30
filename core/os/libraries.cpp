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
const char* const OPEN = "FSOpenFile"; const char* const STAT = "FSGetStat"; const char* const LIST = "FSOpenDir";

void initSaveFolder(System& o, Thread& t) {
  const std::string folder = saveFolder(o, arg(t, 0));
  if (folder.empty()) return answer(t, uint32_t(FileError::NotFound));
  answer(t, uint32_t(o.files && o.files->save ? o.files->save->makeFolder(folder) : FileError::Media));
}

// --- vpad: buttons and sticks are real. For everything else, the GamePad lies flat on a table -------------------------------
void readPad(System& o, Thread& t) {  // which one, where to, room for how many, error
  const uint32_t to = arg(t, 1), error = arg(t, 3);
  const bool there = arg(t, 0) == 0, fresh = there && arg(t, 2) && o.now() >= o.nextPad;
  if (error) o.w32(error, uint32_t(!there ? -2 : fresh ? 0 : -1));
  answer(t, fresh);
  if (!fresh || !o.range(to, 0xAC)) return;
  o.nextPad = o.now() + TICKS_PER_SECOND / 200;  // the console asks the GamePad about 200 times a second
  memset(o.mem + to, 0, 0xAC);
  constexpr uint32_t ONE = 0x3F800000;
  const Pad::Now is = o.pad ? o.pad->take() : Pad::Now{};
  o.w32(to, is.buttons); o.w32(to + 4, is.buttons & ~o.lastButtons); o.w32(to + 8, o.lastButtons & ~is.buttons);
  o.lastButtons = is.buttons;
  const float sticks[] = {is.left.x, is.left.y, is.right.x, is.right.y};
  for (uint32_t k = 0; k < 4; k++) o.w32(to + 0xC + 4 * k, std::bit_cast<uint32_t>(sticks[k]));
  o.w32(to + 0x20, ONE | 0x80000000);  // gravity
  o.w32(to + 0x28, ONE);               // and its size
  o.w32(to + 0x30, ONE);
  for (uint32_t k = 0; k < 3; k++) { wr16(o.mem, to + 0x58 + 8 * k, 3); o.w32(to + 0x6C + 16 * k, ONE); }  // no touch; not turned
  wr8(o.mem, to + 0xA0, 0xFF); wr8(o.mem, to + 0xA3, 0xFF);  // volume
  wr8(o.mem, to + 0xA1, 0xC0);                               // battery full
}

// --- padscore: there are no Wii Remotes -----------------------------------------------------------------------------------
constexpr uint32_t NO_REMOTE = uint32_t(-1);
void noRemote(System&, Thread& t) { answer(t, NO_REMOTE); }

// --- mic: there is no microphone ------------------------------------------------------------------------------------------
void micClosed(System&, Thread& t) { answer(t, uint32_t(arg(t, 0) > 1 ? -2 : -7)); }  // a wrong number, or not started

const System::Function PROC_UI[] = {
  {"ProcUIInit", [](System& o, Thread&) { o.procUi = true; }},
  {"ProcUIRegisterCallback", [](System& o, Thread& t) {  // when, function, value, order
    o.procUiCalls.push_back({arg(t, 0), arg(t, 1), arg(t, 2), int32_t(arg(t, 3))});
    std::stable_sort(o.procUiCalls.begin(), o.procUiCalls.end(), [](auto& a, auto& b) { return a.priority < b.priority; });
  }},
  {"ProcUIProcessMessages", [](System&, Thread& t) { answer(t, IN_FRONT); }, true},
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
  {"Initialize__Q2_2nn3actFv", zero},
  {"GetSlotNo__Q2_2nn3actFv", [](System&, Thread& t) { answer(t, 1); }},
  {nullptr, nullptr}};

const System::Function NN_SAVE[] = {
  {"SAVEInit", [](System& o, Thread& t) { o.saveReady = true; answer(t, 0); }},
  {"SAVEShutdown", [](System& o, Thread&) { o.saveReady = false; }},
  {"SAVEInitSaveDir", initSaveFolder},
  {"SAVEOpenFile", ofGame<OPEN>}, {"SAVEGetStat", ofGame<STAT>}, {"SAVEOpenDir", ofGame<LIST>},
  {"SAVEOpenFileOtherNormalApplication", ofOther<OPEN>}, {"SAVEGetStatOtherNormalApplication", ofOther<STAT>},
  {"SAVEFlushQuota", zero},  // a write is never kept waiting
  {"SAVEGetFreeSpaceSize", [](System& o, Thread& t) { wr64(o.mem, arg(t, 3), 256u << 20); answer(t, 0); }, true},  // does not look at the real storage
  {nullptr, nullptr}};

const System::Function VPAD[] = {
  {"VPADRead", readPad, true},
  {"VPADGetTPCalibratedPoint", [](System& o, Thread& t) { if (o.range(arg(t, 1), 8) && o.range(arg(t, 2), 8)) memmove(o.mem + arg(t, 1), o.mem + arg(t, 2), 8); }, true},
  {"VPADControlMotor", zero, true}, {"VPADStopMotor", nothing},
  {nullptr, nullptr}};
const System::Function VPADBASE[] = {{"VPADBASEGetHeadphoneStatus", zero}, {nullptr, nullptr}};

const System::Function PADSCORE[] = {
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
  {"MICInit", [](System& o, Thread& t) { if (arg(t, 3)) o.w32(arg(t, 3), uint32_t(-8)); answer(t, uint32_t(-1)); }},  // not connected
  {"MICOpen", micClosed}, {"MICClose", micClosed}, {"MICUninit", micClosed}, {"MICGetState", micClosed}, {"MICSetState", micClosed},
  {"MICGetStatus", micClosed}, {"MICSetDataConsumed", micClosed},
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
  {"coreinit", THREAD_FUNCTIONS}, {"coreinit", LOCK_FUNCTIONS}, {"coreinit", MEMORY_FUNCTIONS}, {"coreinit", FILE_FUNCTIONS}, {"coreinit", RUNTIME_FUNCTIONS}, {"coreinit", HELPERS}, {"coreinit", SOUND_HELPERS},
  {"proc_ui", PROC_UI}, {"nn_act", NN_ACT}, {"nn_save", NN_SAVE}, {"vpad", VPAD}, {"vpadbase", VPADBASE}, {"padscore", PADSCORE}, {"mic", MIC}, {"erreula", ERREULA}, {"gx2", GX2_FUNCTIONS},
  {"snd_core", SOUND_FUNCTIONS}, {"sndcore2", SOUND_FUNCTIONS}, {"snd_user", EFFECT_FUNCTIONS}, {"snduser2", EFFECT_FUNCTIONS},
  {nullptr, nullptr}};

}  // namespace rocsu
