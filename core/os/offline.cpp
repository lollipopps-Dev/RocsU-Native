// The libraries that need the internet or an account: nn_act, nn_ac, nn_fp (friends), nn_olv (Miiverse), nn_boss (SpotPass), nn_ndm, nsysnet, nlibcurl.
// Here the console is never connected, has one user without an account for the internet, and says so in the same way as a console without a cable.
// Layouts and numbers: wut's headers and Cemu's libraries with the same names, which are also where their behaviour was learned from.
#include <algorithm>
#include <cstring>
#include "system.h"

namespace rocsu {

struct Offline {
  // nlibcurl: transfers by their address: 16 bytes, where a message about one of them has room. Then nsysnet, and the names of SpotPass's tasks.
  struct Transfer { bool used = false, told = false; uint32_t group = 0; };
  std::map<uint32_t, Transfer> transfers;
  std::set<uint32_t> groups, sockets;
  uint32_t lastNumber = 0, error = 0, list = 0, text = 0, friendsResult = 0;
  std::set<std::string> tasks;
  bool friends = false, spotPass = false;
};

namespace {

using Transfer = Offline::Transfer;

void zero(System&, Thread& t) { answer(t, 0); }
void nothing(System&, Thread&) {}
// Results are 32 bits: how bad, from which library, and a number.
constexpr uint32_t failure(uint32_t library, uint32_t number) { return 5u << 29 | library << 20 | number << 7; }
constexpr uint32_t success(uint32_t library) { return library << 20 | 1 << 7; }
constexpr uint32_t SPOTPASS = 2, ACCOUNT = 7, FRIENDS = 12, CONNECTION = 13, MIIVERSE = 17, NO_CABLE = 1019999;
template <uint32_t LIBRARY> void notConnected(System&, Thread& t) { answer(t, failure(LIBRARY, 1)); }

// --- nn_act: our one user ------------------------------------------------------------------------
const char16_t NAME[] = u"RocsU";
bool isUser(uint32_t slot) { return (slot & 0xFF) == 1 || (slot & 0xFF) == 0xFE; }  // 0xFE: the one who plays
uint64_t transferable(uint32_t unique) { return uint64_t(unique) << 32 | USER_NUMBER; }
// A face of our own. 96 bytes; the numbers in it have their low byte first, only the check at the end does not.
std::array<uint8_t, 96> ourMii() {
  std::array<uint8_t, 96> m{};
  auto put = [&](uint32_t at, uint32_t size, uint32_t v) { for (uint32_t k = 0; k < size; k++) m[at + k] = uint8_t(v >> 8 * k); };
  m[0] = 3; m[1] = 1; m[3] = 4 << 4;                       // kind of Mii, may be copied, made on a Wii U
  m[4] = 'R'; m[5] = 'O'; m[6] = 'C'; m[7] = 'S'; m[8] = 'U';  // the console that made it
  m[0xC] = 0x80; m[0xF] = 1;                               // its own number
  m[0x10] = 2; m[0x15] = 1;
  put(0x18, 2, 1 << 1 | 1 << 5 | 5 << 10);                 // birthday 1 January, favorite color blue
  for (uint32_t k = 0; NAME[k]; k++) { put(0x1A + 2 * k, 2, NAME[k]); put(0x48 + 2 * k, 2, NAME[k]); }  // its name, and who made it
  m[0x2E] = m[0x2F] = 64;                                  // size
  m[0x32] = 33; m[0x33] = 1;                               // hair
  put(0x34, 4, 2 | 4 << 9 | 3 << 13 | 4 << 16 | 2 << 21 | 12 << 25);           // eyes: kind, size, height, angle, how far apart, how low
  put(0x38, 4, 6 | 1 << 5 | 4 << 8 | 3 << 12 | 6 << 16 | 2 << 21 | 10 << 25);  // eyebrows
  put(0x3C, 2, 1 | 4 << 5 | 9 << 9);                       // nose
  put(0x3E, 2, 23 | 4 << 9 | 3 << 13); put(0x40, 2, 13);   // mouth
  put(0x42, 2, 4 << 6 | 10 << 10); put(0x44, 2, 4 << 7 | 10 << 11); put(0x46, 2, 4 << 1 | 2 << 5 | 20 << 10);  // no beard, glasses or spot
  uint32_t check = 0;
  for (uint32_t k = 0; k < 94; k++) for (int b = 7; b >= 0; b--) { const uint32_t top = check >> 15 & 1; check = (check << 1 | (m[k] >> b & 1)) & 0xFFFF; if (top) check ^= 0x1021; }
  for (int b = 0; b < 16; b++) { const uint32_t top = check >> 15 & 1; check = check << 1 & 0xFFFF; if (top) check ^= 0x1021; }
  m[94] = uint8_t(check >> 8); m[95] = uint8_t(check);
  return m;
}
void writeMii(System& o, Thread& t, uint32_t to) { if (!o.range(to, 96)) return; const auto m = ourMii(); memcpy(o.mem + to, m.data(), 96); answer(t, 0); }
void writeName(System& o, Thread& t, uint32_t to) { for (uint32_t k = 0; k < 11; k++) wr16(o.mem, to + 2 * k, k < std::size(NAME) ? NAME[k] : 0); answer(t, 0); }

// --- nlibcurl: every transfer ends at once, because nobody is there -------------------------------------
constexpr uint32_t COULD_NOT_CONNECT = 7, BAD_GROUP = 1, BAD_TRANSFER = 2, DONE = 1;
Offline& net(System& o) { if (!o.offline) o.offline = std::make_shared<Offline>(); return *o.offline; }


void newTransfer(System& o, Thread& t) {
  Offline& n = net(o);
  for (auto& [at, x] : n.transfers) if (!x.used) { x = {true, false, 0}; return answer(t, at); }
  const uint32_t at = o.reserve(16);
  n.transfers[at].used = true;
  answer(t, at);
}
Transfer* transfer(System& o, uint32_t at) { auto& all = net(o).transfers; const auto x = all.find(at); return x == all.end() || !x->second.used ? nullptr : &x->second; }
void messages(System& o, Thread& t) {  // group, how many are left
  uint32_t left = 0, first = 0;
  for (auto& [at, x] : net(o).transfers) if (x.used && x.group == arg(t, 0) && !x.told) { if (first) left++; else first = at; }
  if (arg(t, 1)) o.w32(arg(t, 1), left);
  if (first) { net(o).transfers[first].told = true; o.w32(first, DONE); o.w32(first + 4, first); o.w32(first + 8, COULD_NOT_CONNECT); }
  answer(t, first);
}
void addTransfer(System& o, Thread& t) {
  Transfer* x = transfer(o, arg(t, 1));
  if (!net(o).groups.count(arg(t, 0))) return answer(t, BAD_GROUP);
  if (!x || x->group) return answer(t, BAD_TRANSFER);
  x->group = arg(t, 0); x->told = false;
  answer(t, 0);
}
void removeTransfer(System& o, Thread& t) {
  Transfer* x = transfer(o, arg(t, 1));
  if (!net(o).groups.count(arg(t, 0))) return answer(t, BAD_GROUP);
  if (x && x->group == arg(t, 0)) x->group = 0;
  answer(t, x ? 0 : BAD_TRANSFER);
}
void header(System& o, Thread& t) {  // the list so far, a line. Nothing is ever sent, so one place for all lists is enough, and it stays empty
  if (!arg(t, 0)) { const uint32_t at = o.reserveOnce(net(o).list, 8); o.w32(at, 0); o.w32(at + 4, 0); answer(t, at); }
}

// --- nsysnet -------------------------------------------------------------------------------------
constexpr uint32_t NO_WAY = 30, NOT_A_SOCKET = 24, NO_SUCH_KIND = 21, FAILED = uint32_t(-1);  // no way to that network
void bad(System& o, Thread& t, uint32_t error) { net(o).error = error; answer(t, FAILED); }
void onSocket(System& o, Thread& t) { if (!net(o).sockets.count(arg(t, 0))) return bad(o, t, NOT_A_SOCKET); answer(t, 0); }
void noWay(System& o, Thread& t) { bad(o, t, net(o).sockets.count(arg(t, 0)) ? NO_WAY : NOT_A_SOCKET); }
void same(System&, Thread&) {}  // the console's byte order is the network's
void toText(System& o, Thread& t) {  // an address of 32 bits, as it is. It gets the same place every time, as everywhere
  const uint32_t a = arg(t, 0), at = o.reserveOnce(net(o).text, 16);
  snprintf(reinterpret_cast<char*>(o.mem) + at, 16, "%u.%u.%u.%u", a >> 24, a >> 16 & 255, a >> 8 & 255, a & 255);
  answer(t, at);
}
void fromText(System& o, Thread& t) {  // kind of address (2: of 32 bits), text, where to
  if (arg(t, 0) != 2) return bad(o, t, NO_SUCH_KIND);
  const std::string s = o.text(arg(t, 1), 32);
  unsigned a, b, c, d; char more;
  const bool good = sscanf(s.c_str(), "%3u.%3u.%3u.%3u%c", &a, &b, &c, &d, &more) == 4 && a < 256 && b < 256 && c < 256 && d < 256;
  if (good) o.w32(arg(t, 2), a << 24 | b << 16 | c << 8 | d);
  answer(t, good);
}
void select(System& o, Thread& t) {  // how many, to read, to write, with errors, how long: nothing ever happens
  for (int k = 1; k < 4; k++) if (arg(t, k)) o.w32(arg(t, k), 0);
  const uint32_t time = arg(t, 4);
  if (!time) return o.fail("the game waits for news from the network for ever, and there is no network");
  const uint64_t ticks = uint64_t(o.r32(time)) * TICKS_PER_SECOND + uint64_t(o.r32(time + 4)) * TICKS_PER_SECOND / 1000000;
  answer(t, 0);
  if (ticks) o.wait(t, 0, "waits for the network", false, o.now() + ticks);
}

// --- nn_olv: Miiverse, where people could post messages. It was closed in 2017 --------------------------
template <uint32_t SIZE> void construct(System& o, Thread& t) { if (!arg(t, 0)) return o.fail("a part of Miiverse without memory"); if (o.range(arg(t, 0), SIZE)) memset(o.mem + arg(t, 0), 0, SIZE); }
// We do not know the size of these, so they stay as they are. Nobody reads them.
void leaveAsItIs(System& o, Thread& t) { if (!arg(t, 0)) o.fail("a part of Miiverse without memory"); }
void noMiiverse(System&, Thread& t) { answer(t, failure(MIIVERSE, 2003)); }
void accepted(System&, Thread& t) { answer(t, success(MIIVERSE)); }
void missing(System&, Thread& t) { answer(t, 6u << 29 | MIIVERSE << 20 | 208 << 7); }  // this message has no such part
// A message as the program got it. There are none, so it is as it was made: empty.
template <uint32_t AT> void number(System& o, Thread& t) { answer(t, o.r32(arg(t, 0) + AT)); }
template <uint32_t AT> void inside(System&, Thread& t) { answer(t, arg(t, 0) + AT); }

// --- nn_boss: SpotPass, which fetched news while the console slept. We remember what was asked for, and never do it --------------
constexpr uint32_t TASK = 8, TASK_SIZE = 0x20, REPORT_SIZE = 0x1220;
void good(System&, Thread& t) { answer(t, success(SPOTPASS)); }
bool there(System& o, Thread& t, uint32_t size) { if (!arg(t, 0)) { o.fail("a part of SpotPass without memory"); return false; } return o.range(arg(t, 0), size); }
std::string taskName(System& o, Thread& t) { return o.text(arg(t, 0) + TASK, 8); }
void nameTask(System& o, Thread& t) {  // task, name, user
  if (!there(o, t, TASK_SIZE)) return;
  const std::string name = arg(t, 1) ? o.text(arg(t, 1), 16) : "";
  if (name.empty() || name.size() > 7) return answer(t, failure(SPOTPASS, 0x6F));
  o.w32(arg(t, 0), arg(t, 2));
  memset(o.mem + arg(t, 0) + TASK, 0, 8); memcpy(o.mem + arg(t, 0) + TASK, name.data(), name.size());
  good(o, t);
}

void result(System& o, Thread& t) {  // {result}, from a result. A class like this is given by its address
  if (there(o, t, 4)) o.w32(arg(t, 0), o.range(arg(t, 1), 4) ? o.r32(arg(t, 1)) : 0);
}
void errorOf(System& o, Thread& t) {
  const uint32_t r = o.r32(arg(t, 0));
  if (r >> 31) return o.fail("an error of SpotPass that we have no number for: " + std::to_string(r));
  answer(t, 0);
}
// Friends: a function of the program hears how it went.
void tellNotConnected(System& o, Thread& t) {  // function, value
  if (!arg(t, 0)) return answer(t, failure(FRIENDS, 1));
  const uint32_t at = o.reserveOnce(net(o).friendsResult, 16);
  o.w32(at, failure(FRIENDS, 1));
  o.callLater(arg(t, 0), {at, arg(t, 1), 0, 0});
  answer(t, 0);
}

}  // namespace

const System::Function NN_ACT[] = {
  {"Initialize__Q2_2nn3actFv", zero}, {"Finalize__Q2_2nn3actFv", zero},
  {"GetPersistentIdEx__Q2_2nn3actFUc", [](System&, Thread& t) { answer(t, isUser(arg(t, 0)) ? USER_NUMBER : 0); }},
  {"GetSlotNo__Q2_2nn3actFv", [](System&, Thread& t) { answer(t, 1); }},
  {"GetMii__Q2_2nn3actFP12FFLStoreData", [](System& o, Thread& t) { writeMii(o, t, arg(t, 0)); }}, {"GetMiiName__Q2_2nn3actFPw", [](System& o, Thread& t) { writeName(o, t, arg(t, 0)); }},
  {"IsNetworkAccount__Q2_2nn3actFv", zero}, {"GetPrincipalId__Q2_2nn3actFv", zero}, {"HasNfsAccount__Q2_2nn3actFv", [](System&, Thread& t) { answer(t, 1); }},  // as Cemu: with 0, a game would try to make one
  {"GetAccountId__Q2_2nn3actFPc", [](System& o, Thread& t) { wr8(o.mem, arg(t, 0), 0); answer(t, 0); }},  // it has no name on the internet
  {"GetTransferableId__Q2_2nn3actFUi", [](System&, Thread& t) { answer64(t, transferable(arg(t, 0))); }},
  {"GetTransferableIdEx__Q2_2nn3actFPULUiUc", [](System& o, Thread& t) { wr64(o.mem, arg(t, 0), isUser(arg(t, 2)) ? transferable(arg(t, 1)) : 0); answer(t, 0); }},
  {"GetParentalControlSlotNoEx__Q2_2nn3actFPUcUc", [](System& o, Thread& t) { wr8(o.mem, arg(t, 0), 1); answer(t, 0); }},  // our user's own settings
  {"AcquireNexServiceToken__Q2_2nn3actFP26ACTNexAuthenticationResultUi", notConnected<ACCOUNT>},
  {"GetErrorCode__Q2_2nn3actFRCQ2_2nn6Result", [](System& o, Thread& t) { const uint32_t r = o.r32(arg(t, 0)); answer(t, r >> 31 ? 1020000 + (r >> 7 & 0x1FFF) : 0); }},
  {nullptr, nullptr}};

const System::Function NN_AC[] = {
  {"Initialize__Q2_2nn2acFv", zero}, {"Finalize__Q2_2nn2acFv", nothing}, {"Connect__Q2_2nn2acFv", notConnected<CONNECTION>}, {"ConnectAsync__Q2_2nn2acFv", notConnected<CONNECTION>}, {"Close__Q2_2nn2acFv", zero},
  {"GetLastErrorCode__Q2_2nn2acFPUi", [](System& o, Thread& t) { o.w32(arg(t, 0), NO_CABLE); answer(t, 0); }},
  {"GetConnectStatus__Q2_2nn2acFPQ3_2nn2ac6Status", [](System& o, Thread& t) { o.w32(arg(t, 0), uint32_t(-1)); answer(t, 0); }},
  {"IsApplicationConnected__Q2_2nn2acFPb", [](System& o, Thread& t) { wr8(o.mem, arg(t, 0), 0); answer(t, 0); }},
  {"GetAssignedAddress__Q2_2nn2acFPUl", [](System& o, Thread& t) { o.w32(arg(t, 0), 0); notConnected<CONNECTION>(o, t); }}, {"GetAssignedSubnet__Q2_2nn2acFPUl", [](System& o, Thread& t) { o.w32(arg(t, 0), 0); notConnected<CONNECTION>(o, t); }},
  {nullptr, nullptr}};

const System::Function NN_FP[] = {
  {"Initialize__Q2_2nn2fpFv", [](System& o, Thread& t) { net(o).friends = true; answer(t, 0); }}, {"Finalize__Q2_2nn2fpFv", [](System& o, Thread& t) { net(o).friends = false; answer(t, 0); }},
  {"IsInitialized__Q2_2nn2fpFv", [](System& o, Thread& t) { answer(t, net(o).friends); }}, {"HasLoggedIn__Q2_2nn2fpFv", zero}, {"IsOnline__Q2_2nn2fpFv", zero}, {"GetMyPrincipalId__Q2_2nn2fpFv", zero},
  {"LoginAsync__Q2_2nn2fpFPFQ2_2nn6ResultPv_vPv", tellNotConnected}, {"RegisterAccountAsync__Q2_2nn2fpFPFQ2_2nn6ResultPv_vPv", tellNotConnected},
  {"GetFriendList__Q2_2nn2fpFPUiT1UiT3", [](System& o, Thread& t) { if (arg(t, 1)) o.w32(arg(t, 1), 0); answer(t, success(FRIENDS)); }},  // none
  {"ResultToErrorCode__Q2_2nn2fpFQ2_2nn6Result", [](System& o, Thread& t) { const uint32_t r = o.range(arg(t, 0), 4) ? o.r32(arg(t, 0)) : 0; answer(t, r >> 31 ? 1010000 + (r >> 7 & 0x1FFF) : 0); }, true},  // on the console it is another number
  {nullptr, nullptr}};

const System::Function NN_OLV[] = {
  {"__ct__Q3_2nn3olv15InitializeParamFv", construct<0x40>}, {"SetWork__Q3_2nn3olv15InitializeParamFPUcUi", accepted}, {"Initialize__Q2_2nn3olvFPCQ3_2nn3olv15InitializeParam", noMiiverse, true}, {"Finalize__Q2_2nn3olvFv", accepted},
  {"IsInitialized__Q2_2nn3olvFv", zero},
  // To send a message
  {"__ct__Q3_2nn3olv19UploadPostDataParamFv", leaveAsItIs}, {"__dt__Q3_2nn3olv15UploadParamBaseFv", nothing}, {"SetBodyText__Q3_2nn3olv15UploadParamBaseFPCw", accepted}, {"SetTopicTag__Q3_2nn3olv15UploadParamBaseFPCw", accepted},
  {"SetExternalImageData__Q3_2nn3olv15UploadParamBaseFPCUcUi", accepted}, {"SetFeeling__Q3_2nn3olv15UploadParamBaseFQ3_2nn3olv7Feeling", accepted}, {"UploadPostData__Q2_2nn3olvFPCQ3_2nn3olv19UploadPostDataParam", noMiiverse, true},
  {"SetTopicTag__Q3_2nn3olv19UploadPostDataParamFPCw", accepted}, {"SetSearchKey__Q3_2nn3olv19UploadPostDataParamFPCwUc", accepted}, {"SetSearchKey__Q3_2nn3olv15UploadParamBaseFPCwUc", accepted},
  {"SetBodyTextMaxLength__Q3_2nn3olv28UploadPostDataByPostAppParamFUi", accepted}, {"SetUserPid__Q3_2nn3olv19StartPortalAppParamFUi", accepted}, {"SetReportTypes__Q3_2nn3olv6ReportFUi", nothing}, {"Cancel__Q2_2nn3olvFv", accepted},
  {"SetAppData__Q3_2nn3olv15UploadParamBaseFPCUcUi", accepted},
  {"__ct__Q3_2nn3olv28UploadPostDataByPostAppParamFv", leaveAsItIs}, {"__dt__Q3_2nn3olv28UploadPostDataByPostAppParamFv", nothing}, {"SetFlags__Q3_2nn3olv28UploadPostDataByPostAppParamFUi", accepted},
  {"SetWork__Q3_2nn3olv28UploadPostDataByPostAppParamFPUcUi", accepted}, {"AddStampData__Q3_2nn3olv28UploadPostDataByPostAppParamFPCUcUi", accepted},
  {"UploadPostDataByPostApp__Q2_2nn3olvFPCQ3_2nn3olv28UploadPostDataByPostAppParam", noMiiverse, true}, {"GetResultByPostApp__Q2_2nn3olvFv", noMiiverse},
  {"__ct__Q3_2nn3olv28UploadEmpathyToPostDataParamFv", leaveAsItIs}, {"SetPostId__Q3_2nn3olv28UploadEmpathyToPostDataParamFPCc", accepted}, {"UploadEmpathyToPostData__Q2_2nn3olvFPCQ3_2nn3olv28UploadEmpathyToPostDataParam", noMiiverse, true},
  {"__ct__Q3_2nn3olv19StartPortalAppParamFv", leaveAsItIs}, {"SetPostId__Q3_2nn3olv19StartPortalAppParamFPCc", accepted}, {"StartPortalApp__Q2_2nn3olvFPCQ3_2nn3olv19StartPortalAppParam", noMiiverse, true},
  // To get messages
  {"__ct__Q3_2nn3olv25DownloadPostDataListParamFv", construct<0x1000>}, {"SetFlags__Q3_2nn3olv25DownloadPostDataListParamFUi", accepted}, {"SetPostDataMaxNum__Q3_2nn3olv25DownloadPostDataListParamFUi", accepted}, {"SetSearchKey__Q3_2nn3olv25DownloadPostDataListParamFPCw", accepted}, {"SetSearchKey__Q3_2nn3olv25DownloadPostDataListParamFPCwUc", accepted},
  {"DownloadPostDataList__Q2_2nn3olvFPQ3_2nn3olv19DownloadedTopicDataPQ3_2nn3olv18DownloadedPostDataPUiUiPCQ3_2nn3olv25DownloadPostDataListParam",
    [](System& o, Thread& t) { if (arg(t, 2)) o.w32(arg(t, 2), 0); noMiiverse(o, t); }, true},
  {"__ct__Q3_2nn3olv18DownloadedPostDataFv", construct<0xC208>}, {"__ct__Q3_2nn3olv19DownloadedTopicDataFv", construct<0x1000>},
  {"TestFlags__Q3_2nn3olv18DownloadedDataBaseCFUi", [](System& o, Thread& t) { answer(t, (o.r32(arg(t, 0)) & arg(t, 1)) != 0); }}, {"GetUserPid__Q3_2nn3olv18DownloadedDataBaseCFv", number<4>},
  {"GetPostId__Q3_2nn3olv18DownloadedPostDataCFv", inside<8>}, {"GetPostId__Q3_2nn3olv18DownloadedDataBaseCFv", inside<8>},
  {"GetPostDate__Q3_2nn3olv18DownloadedDataBaseCFv", [](System& o, Thread& t) { answer64(t, uint64_t(o.r32(arg(t, 0) + 0x28)) << 32 | o.r32(arg(t, 0) + 0x2C)); }},
  {"GetEmpathyCount__Q3_2nn3olv18DownloadedPostDataCFv", number<0xC00C>}, {"GetCommentCount__Q3_2nn3olv18DownloadedPostDataCFv", number<0xC010>},
  {"GetExternalImageDataSize__Q3_2nn3olv18DownloadedDataBaseCFv", zero}, {"DownloadExternalImageData__Q3_2nn3olv18DownloadedDataBaseCFPvPUiUi", missing}, {"__dt__Q3_2nn3olv18DownloadedDataBaseFv", nothing},
  {"GetFeeling__Q3_2nn3olv18DownloadedDataBaseCFv", [](System& o, Thread& t) { const uint32_t f = rd8(o.mem, arg(t, 0) + 0x30); answer(t, f < 6 ? f : 0); }},
  {"GetTopicTag__Q3_2nn3olv18DownloadedDataBaseCFv", inside<0xA244>}, {"GetAppDataSize__Q3_2nn3olv18DownloadedDataBaseCFv", number<0xA774>}, {"GetMiiNickname__Q3_2nn3olv18DownloadedDataBaseCFv", zero},
  {"GetMiiData__Q3_2nn3olv18DownloadedDataBaseCFP12FFLStoreData", missing}, {"GetBodyText__Q3_2nn3olv18DownloadedDataBaseCFPwUi", missing}, {"GetBodyMemo__Q3_2nn3olv18DownloadedDataBaseCFPUcPUiUi", missing}, {"GetAppData__Q3_2nn3olv18DownloadedDataBaseCFPUcPUiUi", missing},
  {"GetErrorCode__Q2_2nn3olvFRCQ2_2nn6Result", [](System& o, Thread& t) { const uint32_t r = o.r32(arg(t, 0)); answer(t, r >> 31 && (r >> 20 & 0x1FF) == MIIVERSE ? (r >> 7 & 0x1FFF) + 1150000 : 1159999); }},
  {nullptr, nullptr}};

const System::Function NN_BOSS[] = {
  {"Initialize__Q2_2nn4bossFv", [](System& o, Thread& t) { net(o).spotPass = true; answer(t, 0); }}, {"Finalize__Q2_2nn4bossFv", [](System& o, Thread&) { net(o).spotPass = false; }}, {"IsInitialized__Q2_2nn4bossFv", [](System& o, Thread& t) { answer(t, net(o).spotPass); }},
  {"__ct__Q3_2nn4boss4TaskFv", [](System& o, Thread& t) { if (there(o, t, TASK_SIZE)) memset(o.mem + arg(t, 0), 0, TASK_SIZE); }}, {"__dt__Q3_2nn4boss4TaskFv", nothing}, {"Initialize__Q3_2nn4boss4TaskFPCcUi", nameTask},
  {"IsRegistered__Q3_2nn4boss4TaskCFv", [](System& o, Thread& t) { answer(t, net(o).tasks.count(taskName(o, t))); }}, {"Unregister__Q3_2nn4boss4TaskFv", [](System& o, Thread& t) { net(o).tasks.erase(taskName(o, t)); good(o, t); }},
  {"Register__Q3_2nn4boss4TaskFRQ3_2nn4boss11TaskSetting", [](System& o, Thread& t) { net(o).tasks.insert(taskName(o, t)); good(o, t); }}, {"StartScheduling__Q3_2nn4boss4TaskFb", good, true},
  {"__ct__Q3_2nn4boss10TaskResultFQ2_2nn6Result", result}, {"ErrorCode__Q3_2nn4boss10TaskResultCFv", errorOf},
  // What a game tells its makers about how it is played. It goes nowhere.
  {"__ct__Q3_2nn4boss17PlayReportSettingFv", [](System& o, Thread& t) { if (there(o, t, REPORT_SIZE)) memset(o.mem + arg(t, 0), 0, REPORT_SIZE); }}, {"__dt__Q3_2nn4boss17PlayReportSettingFv", nothing},
  {"Initialize__Q3_2nn4boss17PlayReportSettingFPvUi", nothing, true}, {"Set__Q3_2nn4boss17PlayReportSettingFUiT1", [](System&, Thread& t) { answer(t, 1); }, true},
  {nullptr, nullptr}};

const System::Function NN_NDM[] = {{"Initialize__Q2_2nn3ndmFv", zero}, {"Finalize__Q2_2nn3ndmFv", zero}, {"SuspendDaemons__Q2_2nn3ndmFUi", zero}, {"ResumeDaemons__Q2_2nn3ndmFUi", zero}, {nullptr, nullptr}};  // what the console does by itself in the internet: nothing

const System::Function NSYSNET[] = {
  {"socket_lib_init", zero, true}, {"socket_lib_finish", zero, true}, {"NSSLInit", zero, true}, {"NSSLFinish", zero, true},
  {"socketlasterr", [](System& o, Thread& t) { answer(t, net(o).error); }},
  {"socket", [](System& o, Thread& t) { Offline& n = net(o); n.sockets.insert(++n.lastNumber); answer(t, n.lastNumber); }}, {"socketclose", [](System& o, Thread& t) { if (net(o).sockets.erase(arg(t, 0))) answer(t, 0); else bad(o, t, NOT_A_SOCKET); }},
  {"setsockopt", onSocket}, {"shutdown", onSocket}, {"bind", onSocket}, {"getsockname", noWay}, {"recvfrom", noWay}, {"sendto", noWay}, {"recv", noWay}, {"send", noWay}, {"select", select},
  {"gethostbyname", zero},  // not found
  {"htonl", same, false, true}, {"ntohl", same, false, true}, {"htons", same, false, true}, {"ntohs", same, false, true}, {"inet_ntoa", toText}, {"inet_pton", fromText},
  {"NSSLCreateContext", [](System& o, Thread& t) { answer(t, ++net(o).lastNumber); }}, {"NSSLAddServerPKIGroups", zero, true}, {"NSSLDestroyContext", zero},
  {nullptr, nullptr}};

const System::Function CURL[] = {
  {"curl_global_init", zero, true}, {"curl_global_init_mem", zero, true}, {"curl_global_cleanup", nothing, true},
  {"curl_easy_init", newTransfer}, {"curl_easy_cleanup", [](System& o, Thread& t) { if (Transfer* x = transfer(o, arg(t, 0))) *x = {}; }}, {"curl_easy_setopt", zero, true}, {"curl_easy_pause", zero, true},
  {"curl_slist_append", header, true}, {"curl_slist_free_all", nothing}, {"curl_formfree", nothing},
  {"curl_multi_init", [](System& o, Thread& t) { const uint32_t at = o.reserve(16); net(o).groups.insert(at); answer(t, at); }}, {"curl_multi_add_handle", addTransfer}, {"curl_multi_remove_handle", removeTransfer},
  {"curl_multi_perform", [](System& o, Thread& t) { o.w32(arg(t, 1), 0); answer(t, 0); }},  // none is still going on
  {"curl_multi_timeout", [](System& o, Thread& t) { o.w32(arg(t, 1), 0); answer(t, 0); }}, {"curl_multi_fdset", [](System& o, Thread& t) { o.w32(arg(t, 4), uint32_t(-1)); answer(t, 0); }}, {"curl_multi_info_read", messages},
  {"curl_multi_cleanup", [](System& o, Thread& t) { for (auto& [at, x] : net(o).transfers) if (x.group == arg(t, 0)) x.group = 0; answer(t, net(o).groups.erase(arg(t, 0)) ? 0 : BAD_GROUP); }},
  {nullptr, nullptr}};

}  // namespace rocsu
