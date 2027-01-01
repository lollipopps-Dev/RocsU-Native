// The library swkbd, which shows a keyboard on the console's screens. Here the user types with Android's own keyboard, which the app shows on top of the game.
// How a program uses it, and the places in its structures: learned from Cemu's swkbd.cpp and wut's headers. The code is our own.
#include <algorithm>
#include <cstring>
#include "keyboard.h"
#include "system.h"

namespace rocsu {
namespace {
using Typing = System::Typing;
constexpr uint32_t MOST = 4096;  // letters, with the 0 at the end
constexpr uint32_t HIDDEN = 0, VISIBLE = 2;

std::u16string letters(System& o, uint32_t at, uint32_t most) {
  std::u16string s;
  if (at && o.range(at, 2ull * most)) for (uint32_t k = 0; k < most; k++) { const char16_t c = rd16(o.mem, at + 2 * k); if (!c) break; s += c; }
  return s;
}
void put(System& o, uint32_t at, const std::u16string& s) {  // with a 0 at the end
  if (!o.range(at, 2ull * s.size() + 2)) return;
  for (size_t k = 0; k < s.size(); k++) wr16(o.mem, at + uint32_t(2 * k), s[k]);
  wr16(o.mem, at + uint32_t(2 * s.size()), 0);
}

void askUser(System& o) {
  Typing& k = o.typing;
  k.decided = k.waits = false;
  k.number = 1;
  if (o.keyboard) k.number = o.keyboard->show({0, k.text, k.hint, k.most, k.hidden});
}
void appear(System& o) { o.typing.active = true; o.typing.ok = false; askUser(o); }
void disappear(System& o) {
  Typing& k = o.typing;
  if (o.keyboard) o.keyboard->hide();
  k.active = k.decided = k.waits = false; k.number = 0;
  k.receiver = k.buffer = k.bufferSize = 0;
}
void receive(System& o, uint32_t a) {  // {object, where the program wants the text, room in letters, most letters or -1, ...}
  if (!o.range(a, 0x18)) return;
  Typing& k = o.typing;
  k.receiver = o.r32(a); k.buffer = o.r32(a + 4); k.bufferSize = int32_t(o.r32(a + 8)) > 0 ? o.r32(a + 8) : 0; k.mostForReceiver = int32_t(o.r32(a + 0xC));
}
void tellReceiver(System& o) {  // the text goes to the program's memory, and a function of its object hears that it is new
  Typing& k = o.typing;
  if (k.buffer && k.bufferSize) put(o, k.buffer, k.text.substr(0, k.bufferSize - 1));
  if (!k.receiver) return;
  const uint32_t table = o.r32(k.receiver), function = table ? o.r32(table + 0xC) : 0, which = o.reserveOnce(k.change, 16);
  if (function) o.callLater(function, {k.receiver, which, 0, 0});
}

// Every function that a program calls again and again comes by here: has the user answered?
void look(System& o) {
  Typing& k = o.typing;
  if (!k.active) return;
  const uint64_t now = o.now();
  if (k.number) {
    std::u16string text = k.text.empty() ? u"RocsU" : k.text;  // if nobody can type
    k.ok = true;
    if (o.keyboard && !o.keyboard->answered(k.number, text, k.ok)) return;
    k.number = 0;
    if (k.ok) { k.text = text.substr(0, k.most); tellReceiver(o); }
    k.waits = true; k.until = now + TICKS_PER_SECOND / 10;  // first the program hears about the text, then about the button
  } else if (k.waits && now >= k.until) {
    if (k.ok && !k.okAllowed) return askUser(o);  // the program does not want this text
    k.waits = false; k.decided = true; k.until = now + TICKS_PER_SECOND * (k.ok ? 10 : 3);
  } else if (k.decided && now >= k.until) askUser(o);  // it still waits. Maybe it does not take no for an answer
}
template <uint32_t ANSWER> void simple(System&, Thread& t) { answer(t, ANSWER); }
void state(System& o, Thread& t) { look(o); answer(t, o.typing.active ? VISIBLE : HIDDEN); }
void decided(System& o, Thread& t, bool ok) {
  look(o);
  const bool yes = o.typing.active && o.typing.decided && o.typing.ok == ok;
  if (arg(t, 0)) wr8(o.mem, arg(t, 0), 0);  // "only chosen, not pressed yet": not with our keyboard
  answer(t, yes);
}
// The console's keyboard has work for other threads: getting its letters ready, and guessing words. Ours has none, but a program may count on some.
void work(System& o, Thread& t, uint32_t& left) { if (!left) return; left--; o.wait(t, 0, "sleeps", false, o.now() + TICKS_PER_SECOND / 200); }

}  // namespace

const System::Function KEYBOARD_FUNCTIONS[] = {
  {"SwkbdCreate__3RplFPUcQ3_2nn5swkbd10RegionTypeUiP8FSClient", [](System& o, Thread& t) {  // memory, region, ?, client
    o.typing = {};
    o.typing.fontWork = o.typing.wordWork = 3;
    answer(t, 1);
    o.wait(t, 0, "sleeps", false, o.now() + TICKS_PER_SECOND);  // Cemu found a game that stands still if this takes no time
  }},
  {"SwkbdDestroy__3RplFv", [](System& o, Thread&) { disappear(o); }},
  {"SwkbdAppearInputForm__3RplFRCQ3_2nn5swkbd9AppearArg", [](System& o, Thread& t) {
    const uint32_t a = arg(t, 0);
    if (!o.range(a, 0xE0)) return;
    Typing& k = o.typing;
    const int32_t most = int32_t(o.r32(a + 0xD0));
    k.most = most > 0 ? std::min(uint32_t(most), MOST - 1) : MOST - 1;
    k.text = letters(o, o.r32(a + 0xC8), k.most);
    k.hint = letters(o, o.r32(a + 0xCC), 256);
    k.hidden = o.r32(a + 0xD4) != 0;
    appear(o);
    answer(t, 1);
  }},
  {"SwkbdAppearKeyboard__3RplFRCQ3_2nn5swkbd11KeyboardArg", [](System& o, Thread& t) {  // the program shows the text itself
    const uint32_t a = arg(t, 0);
    if (!o.range(a, 0xC0)) return;
    receive(o, a + 0xA8);
    Typing& k = o.typing;
    k.most = k.bufferSize ? std::min(k.bufferSize, MOST) - 1 : MOST - 1;
    if (k.mostForReceiver > 0) k.most = std::min(k.most, uint32_t(k.mostForReceiver));
    k.text = letters(o, k.buffer, k.bufferSize ? k.most : 0);
    k.hint.clear(); k.hidden = false;
    appear(o);
    answer(t, 1);
  }},
  {"SwkbdDisappearInputForm__3RplFv", [](System& o, Thread& t) { disappear(o); answer(t, 1); }},
  {"SwkbdDisappearKeyboard__3RplFv", [](System& o, Thread& t) { disappear(o); answer(t, 1); }},
  {"SwkbdGetStateInputForm__3RplFv", state}, {"SwkbdGetStateKeyboard__3RplFv", state},
  {"SwkbdCalc__3RplFRCQ3_2nn5swkbd14ControllerInfo", [](System& o, Thread&) { look(o); }},
  {"SwkbdIsDecideOkButton__3RplFPb", [](System& o, Thread& t) { decided(o, t, true); }},
  {"SwkbdIsDecideCancelButton__3RplFPb", [](System& o, Thread& t) { decided(o, t, false); }},
  {"SwkbdGetInputFormString__3RplFv", [](System& o, Thread& t) {
    look(o);
    const uint32_t at = o.reserveOnce(o.typing.string, 2 * MOST);
    put(o, at, o.typing.text);
    answer(t, at);
  }},
  {"SwkbdSetInputFormString__3RplFPCw", [](System& o, Thread& t) { o.typing.text = letters(o, arg(t, 0), std::max(1u, o.typing.most)); if (o.typing.number) askUser(o); }},
  {"SwkbdSetReceiver__3RplFRCQ3_2nn5swkbd11ReceiverArg", [](System& o, Thread& t) { receive(o, arg(t, 0)); answer(t, 0); }},
  {"SwkbdIsKeyboardTarget__3RplFPQ3_2nn5swkbd14IEventReceiver", [](System& o, Thread& t) { answer(t, arg(t, 0) && o.typing.receiver == arg(t, 0)); }},
  {"SwkbdSetEnableOkButton__3RplFb", [](System& o, Thread& t) { o.typing.okAllowed = arg(t, 0) & 0xFF; }},
  {"SwkbdIsNeedCalcSubThreadFont__3RplFv", [](System& o, Thread& t) { answer(t, o.typing.fontWork > 0); }},
  {"SwkbdIsNeedCalcSubThreadPredict__3RplFv", [](System& o, Thread& t) { answer(t, o.typing.wordWork > 0); }},
  {"SwkbdCalcSubThreadFont__3RplFv", [](System& o, Thread& t) { work(o, t, o.typing.fontWork); }},
  {"SwkbdCalcSubThreadPredict__3RplFv", [](System& o, Thread& t) { work(o, t, o.typing.wordWork); }},
  {"SwkbdInitLearnDic__3RplFPv", [](System& o, Thread& t) {  // words that the console's keyboard has learned. Android's keyboard has its own
    const bool good = arg(t, 0) && o.range(arg(t, 0), 0xA460);
    if (good) memset(o.mem + arg(t, 0), 0, 0xA460);
    answer(t, good);
  }, true},
  {"SwkbdGetDrawStringInfo__3RplFPQ3_2nn5swkbd14DrawStringInfo", [](System& o, Thread& t) {
    if (!o.range(arg(t, 0), 0x1C)) return;
    memset(o.mem + arg(t, 0), 0xFF, 0x18);  // no part of the text is marked
    wr8(o.mem, arg(t, 0) + 0x18, 0);
    answer(t, 0);
  }},
  {"SwkbdGetKeyboardCondition__3RplFPQ3_2nn5swkbd17KeyboardCondition", [](System& o, Thread& t) { o.w32(arg(t, 0), 0); o.w32(arg(t, 0) + 4, 0); }, true},
  {"SwkbdDrawTV__3RplFv", simple<0>, true}, {"SwkbdDrawDRC__3RplFv", simple<0>, true},  // Android draws it
  {"SwkbdIsCoveredWithSubWindow__3RplFv", simple<0>}, {"SwkbdIsSelectCursorActive__3RplFv", simple<0>}, {"SwkbdInactivateSelectCursor__3RplFv", simple<0>}, {"SwkbdConfirmUnfixAll__3RplFv", simple<0>},
  {"SwkbdSetControllerRemo__3RplFQ3_2nn5swkbd14ControllerType", simple<0>}, {"SwkbdSetCursorPos__3RplFi", simple<0>}, {"SwkbdSetSelectFrom__3RplFi", simple<0>}, {"SwkbdSetVersion__3RplFi", simple<0>},
  {"SwkbdMuteAllSound__3RplFb", simple<0>}, {"SwkbdSetUserControllerEventObj__3RplFPQ3_2nn5swkbd19IControllerEventObj", simple<0>, true}, {"SwkbdSetUserSoundObj__3RplFPQ3_2nn5swkbd9ISoundObj", simple<0>, true},
  {nullptr, nullptr}};

}  // namespace rocsu
