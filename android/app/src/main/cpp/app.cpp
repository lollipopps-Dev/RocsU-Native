// The bridge between the Android screen (Java) and the C++ core.
#include <jni.h>
#include <aaudio/AAudio.h>
#include <android/native_window_jni.h>
#include <android/performance_hint.h>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <sys/resource.h>
#include <unistd.h>
#define VK_USE_PLATFORM_ANDROID_KHR
#include <dlfcn.h>
#include <signal.h>
#include <string.h>
#include <ucontext.h>
#include <unwind.h>
#include <vulkan/vulkan.h>
#if defined(__aarch64__)
#include <adrenotools/driver.h>
#endif
#include <atomic>
#include <functional>
#include <iterator>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "../../../../../core/os/keyboard.h"
#include "../../../../../core/os/pad.h"
#include "../../../../../core/os/speaker.h"
#include "../../../../../core/selftest.h"
#include "../../../../../core/timing.h"
#include "../../../../../runtime/commands.h"
#include "../../../../../runtime/gfx/vulkan.h"

static std::string version(uint32_t v) {
  return std::to_string(VK_API_VERSION_MAJOR(v)) + "." + std::to_string(VK_API_VERSION_MINOR(v)) + "." + std::to_string(VK_API_VERSION_PATCH(v));
}

static std::string vulkanFacts() {
  VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
  app.apiVersion = VK_API_VERSION_1_1;
  VkInstanceCreateInfo info{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
  info.pApplicationInfo = &app;
  VkInstance vk;
  if (VkResult r = vkCreateInstance(&info, nullptr, &vk); r != VK_SUCCESS) return "Vulkan: FAILED (error " + std::to_string(r) + ")\n";
  uint32_t n = 0;
  vkEnumeratePhysicalDevices(vk, &n, nullptr);
  std::vector<VkPhysicalDevice> gpus(n);
  vkEnumeratePhysicalDevices(vk, &n, gpus.data());
  std::string out = n ? "" : "Vulkan: FAILED (no graphics chip found)\n";
  for (uint32_t i = 0; i < n; i++) {
    VkPhysicalDeviceProperties p;
    vkGetPhysicalDeviceProperties(gpus[i], &p);
    out += "Graphics: " + std::string(p.deviceName) + "\nVulkan: " + version(p.apiVersion) + "\n";
  }
  vkDestroyInstance(vk, nullptr);
  return out;
}

extern "C" JNIEXPORT jstring JNICALL Java_dev_rocsu_app_MainActivity_nativeFacts(JNIEnv* env, jclass) {
  return env->NewStringUTF((vulkanFacts() + "Memory page: " + std::to_string(sysconf(_SC_PAGESIZE)) + " bytes\n").c_str());
}
extern "C" JNIEXPORT jstring JNICALL Java_dev_rocsu_app_MainActivity_selfTest(JNIEnv* env, jclass) {
  return env->NewStringUTF(rocsu::selfTest().c_str());
}

// --- the game screen (GameActivity), in its own process ---------------------------------------------

static std::mutex windowLock;
static rocsu::gfx::VulkanRenderer* renderer;
static ANativeWindow* window;       // the one to draw on, or nullptr
static ANativeWindow* padWindow;    // for the GamePad's picture, on the other screen; or nullptr
static int windowNumber, usedNumber;  // every change of window counts; the one that the renderer knows
static rocsu::Host::Controls controls;
static bool resting, started;
static rocsu::gfx::VulkanRenderer::Shape shape;
static bool sharp, smoothMotion = true;
static rocsu::Pad pad;
static rocsu::Keyboard keyboard;

// Android asks for sound when it needs some, on its own thread.
static rocsu::Speaker speaker;
static std::mutex soundLock;
static AAudioStream* stream;
static bool soundWanted;
static void openSound();
static void changeSound(bool on) {
  std::lock_guard hold(soundLock);
  soundWanted = on;
  if (on && !stream) openSound();
  else if (stream) on ? AAudioStream_requestStart(stream) : AAudioStream_requestPause(stream);
}
static void openSound() {  // with soundLock held
  AAudioStreamBuilder* b;
  if (AAudio_createStreamBuilder(&b) != AAUDIO_OK) { fprintf(stderr, "NOTE: no sound: Android gives no access to the speaker\n"); return; }
  AAudioStreamBuilder_setSampleRate(b, rocsu::Speaker::RATE);
  AAudioStreamBuilder_setChannelCount(b, 2);
  AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_I16);
  AAudioStreamBuilder_setPerformanceMode(b, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
  AAudioStreamBuilder_setUsage(b, AAUDIO_USAGE_GAME);
  AAudioStreamBuilder_setDataCallback(b, [](AAudioStream* from, void*, void* to, int32_t count) -> aaudio_data_callback_result_t {
    speaker.take(static_cast<int16_t*>(to), uint32_t(count));
    speaker.missed = uint32_t(std::max(0, AAudioStream_getXRunCount(from)));
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
  }, nullptr);
  AAudioStreamBuilder_setErrorCallback(b, [](AAudioStream* gone, void*, aaudio_result_t) {  // for example: headphones were plugged in. A new one must come from another thread
    std::thread([gone] {
      std::lock_guard hold(soundLock);
      if (stream != gone) return;
      AAudioStream_close(stream);
      stream = nullptr;
      if (soundWanted) openSound();
    }).detach();
  }, nullptr);
  aaudio_result_t r = AAudioStreamBuilder_openStream(b, &stream);
  AAudioStreamBuilder_delete(b);
  if (r == AAUDIO_OK) {
    AAudioStream_setBufferSizeInFrames(stream, 3 * AAudioStream_getFramesPerBurst(stream));
    r = AAudioStream_requestStart(stream);
    fprintf(stderr, "sound: %d times in a second, %d at once\n", AAudioStream_getSampleRate(stream), AAudioStream_getFramesPerBurst(stream));
  } else stream = nullptr;
  if (r != AAUDIO_OK) fprintf(stderr, "NOTE: no sound: %s\n", AAudio_convertResultToText(r));
}

// A picture must be ready in 16.7 ms. Android saves battery with slow cores and low speeds, and does not know that several threads work on the same picture.
static std::mutex busyLock;
static std::vector<int32_t> busyThreads;
// A crash: writes into the log where it happened, and leaves the rest to Android. Only names and addresses, no memory of the program.
static struct sigaction before[NSIG];
struct Frames { int count = 0; };
static void place(int n, uintptr_t pc) {
  Dl_info i{};
  if (pc && dladdr(reinterpret_cast<void*>(pc), &i) && i.dli_fname) {
    const char* file = strrchr(i.dli_fname, '/');
    dprintf(2, "  #%d %s +%zx", n, file ? file + 1 : i.dli_fname, size_t(pc - reinterpret_cast<uintptr_t>(i.dli_fbase)));
    if (i.dli_sname) dprintf(2, " %s+%zu", i.dli_sname, size_t(pc - reinterpret_cast<uintptr_t>(i.dli_saddr)));
    dprintf(2, "\n");
  } else dprintf(2, "  #%d %zx, not in a library: the program's own code, or a wrong jump\n", n, size_t(pc));
}
static void crashed(int number, siginfo_t* info, void* context) {
  static std::atomic<bool> once;
  if (!once.exchange(true)) {
    alarm(5);  // if this hangs, the process ends anyway
    char name[16] = "";
    pthread_getname_np(pthread_self(), name, sizeof name);
    dprintf(2, "\nCRASH: signal %d (%s), code %d, address %zx, in the thread \"%s\"\n", number, strsignal(number), info->si_code, size_t(info->si_addr), name);
    if (const auto& p = rocsu::gfx::preparing; p[0] && p[1]) dprintf(2, "  the graphics driver was preparing the shaders %s and %s\n", p[0], p[1]);
#if defined(__aarch64__)
    const auto& m = static_cast<ucontext_t*>(context)->uc_mcontext;
    dprintf(2, "  here, and who called it:\n");
    place(0, m.pc); place(1, m.regs[30]);
#else
    (void)context;
#endif
    dprintf(2, "  the way there (the first ones are this report itself):\n");
    Frames all;
    _Unwind_Backtrace([](_Unwind_Context* c, void* a) {
      Frames& f = *static_cast<Frames*>(a);
      if (const uintptr_t pc = _Unwind_GetIP(c)) place(f.count, pc);
      return ++f.count < 28 ? _URC_NO_REASON : _URC_END_OF_STACK;
    }, &all);
    alarm(0);
  }
  sigaction(number, &before[number], nullptr);  // Android's own report comes next: the same fault again, or the same signal
  if (info->si_code <= 0) raise(number);
}
static void watchCrashes() {
  struct sigaction a{};
  a.sa_sigaction = crashed;
  a.sa_flags = SA_SIGINFO | SA_ONSTACK;
  for (int n : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT, SIGTRAP}) sigaction(n, &a, &before[n]);
}

static void busyThread() {  // called by each of them when it begins
  static const char* const NAMES[] = {"game core 1", "reads drawings", "tells the chip", "game core 0", "game core 2"};  // for reports of a crash
  if (rocsu::Timing::lane >= 0 && rocsu::Timing::lane < int(std::size(NAMES))) pthread_setname_np(pthread_self(), NAMES[rocsu::Timing::lane]);
  const int32_t id = gettid();
  unsigned speed[64] = {}, slowest = ~0u, fastest = 0;
  const int cores = std::min<int>(64, int(sysconf(_SC_NPROCESSORS_CONF)));
  for (int k = 0; k < cores; k++) if (FILE* f = fopen(("/sys/devices/system/cpu/cpu" + std::to_string(k) + "/cpufreq/cpuinfo_max_freq").c_str(), "r")) {
    if (fscanf(f, "%u", &speed[k]) != 1) speed[k] = 0;
    fclose(f);
    if (speed[k]) slowest = std::min(slowest, speed[k]), fastest = std::max(fastest, speed[k]);
  }
  int good = 0;
  cpu_set_t set;
  CPU_ZERO(&set);
  for (int k = 0; k < cores; k++) if (speed[k] > slowest) { CPU_SET(k, &set); good++; }
  const bool chosen = good >= 4 && !sched_setaffinity(id, sizeof set, &set);  // not on the slowest cores, if enough others are there
  const bool first = !setpriority(PRIO_PROCESS, id_t(id), -10);
  std::lock_guard hold(busyLock);
  busyThreads.push_back(id);
  if (busyThreads.size() == 1) fprintf(stderr, "cores: %d, up to %u MHz. The game uses the %d faster ones: %s. It goes before other work: %s\n", cores, fastest / 1000, good, chosen ? "yes" : "no", first ? "yes" : "no");
}
static void tellAndroid() {  // after every picture: how long the busiest of them worked. Then Android chooses the speed of the cores for that
  static APerformanceHintSession* session;
  static size_t known;
  static uint64_t before[rocsu::Timing::LANES];
  static int pictures;
  APerformanceHintManager* manager = APerformanceHint_getManager();
  if (!manager) return;
  std::vector<int32_t> threads;
  { std::lock_guard hold(busyLock); threads = busyThreads; }
  if (threads.size() != known) {
    if (session) APerformanceHint_closeSession(session);
    session = APerformanceHint_createSession(manager, threads.data(), threads.size(), 11'000'000);  // of 16.7. Android makes the cores just fast enough for this, and the rest is for moments when a lot happens
    known = threads.size();
    fprintf(stderr, "Android %s\n", session ? "is told how long each picture takes" : "does not want to know how long a picture takes");
  }
  uint64_t most = 0;
  for (int lane = 0; lane < rocsu::Timing::LANES; lane++) {
    uint64_t all = 0;
    for (int k = 0; k < int(rocsu::Work::Count); k++) if (rocsu::Work(k) != rocsu::Work::Idle && rocsu::Work(k) != rocsu::Work::Chip) all += rocsu::Timing::spent[lane][k];
    most = std::max(most, all - before[lane]);
    before[lane] = all;
  }
  const int64_t ns = int64_t(rocsu::Timing::milliseconds(most) * 1e6);
  if (session && ++pictures > 2 && ns > 0) APerformanceHint_reportActualWorkDuration(session, ns);
}

// Android's Vulkan with another driver than the device's. The file must be in our own folder: Android loads no code from the SD card.
static void* openDriver(const std::string& file, std::string& why) {
#if defined(__aarch64__)
  Dl_info me{};
  if (!dladdr(reinterpret_cast<void*>(openDriver), &me) || !me.dli_fname) { why = "our own folder was not found"; return nullptr; }
  const std::string own = me.dli_fname, hooks = own.substr(0, own.rfind('/') + 1);  // where Android unpacked our libraries
  const size_t name = file.rfind('/') + 1;
  void* tools = dlopen((hooks + "libadrenotools.so").c_str(), RTLD_NOW);
  const auto open = tools ? reinterpret_cast<decltype(&adrenotools_open_libvulkan)>(dlsym(tools, "adrenotools_open_libvulkan")) : nullptr;
  if (!open) { const char* e = dlerror(); why = e ? e : "a part of RocsU is missing"; return nullptr; }
  void* library = open(RTLD_NOW, ADRENOTOOLS_DRIVER_CUSTOM, nullptr, hooks.c_str(), file.substr(0, name).c_str(), file.c_str() + name, nullptr, nullptr);
  if (!library) { const char* e = dlerror(); why = e ? e : "Android does not let us load it"; }
  return library;
#else
  (void)file;
  why = "only for ARM64 devices with an Adreno graphics chip";
  return nullptr;
#endif
}

static uint64_t surfaceOn(ANativeWindow* on, void* instance, void* find) {
  VkInstance vk = static_cast<VkInstance>(instance);
  auto make = reinterpret_cast<PFN_vkCreateAndroidSurfaceKHR>(reinterpret_cast<PFN_vkGetInstanceProcAddr>(find)(vk, "vkCreateAndroidSurfaceKHR"));
  VkAndroidSurfaceCreateInfoKHR info{VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR, nullptr, 0, on};
  VkSurfaceKHR made = VK_NULL_HANDLE;
  return on && make && make(vk, &info, nullptr, &made) == VK_SUCCESS ? uint64_t(made) : 0;
}
static uint64_t surfaceFor(void* instance, void* find) { return surfaceOn(window, instance, find); }
static uint64_t surfaceForPad(void* instance, void* find) { return surfaceOn(padWindow, instance, find); }
static void changeWindow() {  // the renderer goes on with the window that there is now
  usedNumber = windowNumber;
  if (window) renderer->newWindow(surfaceFor); else renderer->loseWindow();
}

extern "C" JNIEXPORT void JNICALL Java_dev_rocsu_app_GameActivity_run(JNIEnv* env, jobject self, jobject surface, jstring text, jobjectArray words) {
  // Everything the program and we say goes into a file: the main app reads it, also after a crash.
  const char* path = env->GetStringUTFChars(text, nullptr);
  if (int f = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_APPEND, 0600); f >= 0) { dup2(f, 1); dup2(f, 2); close(f); }
  env->ReleaseStringUTFChars(text, path);
  setvbuf(stdout, nullptr, _IOLBF, 1024);
  watchCrashes();
  std::vector<std::string> command{"rocsu"};
  for (jsize k = 0; k < env->GetArrayLength(words); k++) {
    auto word = static_cast<jstring>(env->GetObjectArrayElement(words, k));
    const char* s = env->GetStringUTFChars(word, nullptr);
    command.push_back(s);
    env->ReleaseStringUTFChars(word, s);
  }
  std::vector<char*> argv;
  for (std::string& s : command) argv.push_back(s.data());
  argv.push_back(nullptr);

  JavaVM* java;
  env->GetJavaVM(&java);
  jobject activity = env->NewGlobalRef(self);
  jmethodID ended = env->GetMethodID(env->GetObjectClass(self), "ended", "(I)V");
  { std::lock_guard hold(windowLock); if (!windowNumber++) window = ANativeWindow_fromSurface(env, surface); }
  rocsu::Host host;
  host.pad = &pad;
  host.keyboard = &keyboard;
  host.openDriver = openDriver;
  rocsu::Timing::begins = busyThread;
  host.pictureDone = tellAndroid;
  host.speaker = &speaker;
  { std::lock_guard hold(windowLock); started = true; if (!resting) changeSound(true); }
  host.leave = [=](int code) {
    fflush(stdout);
    JNIEnv* mine;
    java->AttachCurrentThread(&mine, nullptr);
    mine->CallVoidMethod(activity, ended, code);
    for (;;) pause();  // the activity ends this process
  };
  host.windowExtension = VK_KHR_ANDROID_SURFACE_EXTENSION_NAME;
  host.makeWindow = [](void* instance, void* find) -> uint64_t {
    std::lock_guard hold(windowLock);
    usedNumber = windowNumber;
    return surfaceFor(instance, find);
  };
  host.started = [](rocsu::gfx::VulkanRenderer* r) {
    std::lock_guard hold(windowLock);
    renderer = r;
    if (!r) return;
    r->look(shape, sharp);
    r->smooth(smoothMotion);
    if (usedNumber != windowNumber) changeWindow();
    if (padWindow) r->newWindow(surfaceForPad, true);
  };
  host.controls = [](rocsu::Host::Controls c) { std::lock_guard hold(windowLock); controls = std::move(c); if (controls.pause) controls.pause(resting); };
  host.leave(rocsu::command(int(command.size()), argv.data(), host));
}
extern "C" JNIEXPORT void JNICALL Java_dev_rocsu_app_GameActivity_press(JNIEnv*, jclass, jint buttons) { pad.press(uint32_t(buttons)); }
// Waits until the program wants a text, or does not want it any more: {its number, or "0"; what is there already; what it is about; the most letters; "1" for a password}.
extern "C" JNIEXPORT jobjectArray JNICALL Java_dev_rocsu_app_GameActivity_asked(JNIEnv* env, jclass) {
  static uint64_t seen = 0;  // only one thread waits
  const rocsu::Keyboard::Ask a = keyboard.next(seen);
  const auto text = [&](const std::u16string& s) { return env->NewString(reinterpret_cast<const jchar*>(s.data()), jsize(s.size())); };
  jobjectArray all = env->NewObjectArray(5, env->FindClass("java/lang/String"), nullptr);
  const jstring parts[] = {env->NewStringUTF(std::to_string(a.number).c_str()), text(a.text), text(a.hint), env->NewStringUTF(std::to_string(a.most).c_str()), env->NewStringUTF(a.hidden ? "1" : "0")};
  for (int k = 0; k < 5; k++) { env->SetObjectArrayElement(all, k, parts[k]); env->DeleteLocalRef(parts[k]); }
  return all;
}
extern "C" JNIEXPORT void JNICALL Java_dev_rocsu_app_GameActivity_typed(JNIEnv* env, jclass, jint number, jstring text, jboolean ok) {
  const jchar* s = env->GetStringChars(text, nullptr);
  keyboard.answer(uint32_t(number), std::u16string(reinterpret_cast<const char16_t*>(s), size_t(env->GetStringLength(text))), ok);
  env->ReleaseStringChars(text, s);
}
extern "C" JNIEXPORT void JNICALL Java_dev_rocsu_app_GameActivity_touch(JNIEnv*, jclass, jfloat x, jfloat y, jboolean down) { pad.touch(x, y, down); }
extern "C" JNIEXPORT void JNICALL Java_dev_rocsu_app_GameActivity_feel(JNIEnv*, jclass, jint sense, jfloat x, jfloat y, jfloat z, jfloat w, jint turned, jlong time) { const float v[] = {x, y, z, w}; pad.feel(rocsu::Pad::Sense(sense), v, turned, uint64_t(time)); }
extern "C" JNIEXPORT void JNICALL Java_dev_rocsu_app_GameActivity_still(JNIEnv*, jclass, jboolean flat) { pad.still(); if (flat) pad.flat(); }
extern "C" JNIEXPORT jint JNICALL Java_dev_rocsu_app_GameActivity_shake(JNIEnv*, jclass) { const auto s = pad.nextShake(); return s.milliseconds < 0 ? -1 : s.milliseconds << 8 | s.strength; }
extern "C" JNIEXPORT void JNICALL Java_dev_rocsu_app_GameActivity_calm(JNIEnv*, jclass) { pad.calm(); }
extern "C" JNIEXPORT void JNICALL Java_dev_rocsu_app_GameActivity_blow(JNIEnv*, jclass, jboolean on) { pad.blow(on); }
extern "C" JNIEXPORT void JNICALL Java_dev_rocsu_app_GameActivity_move(JNIEnv*, jclass, jfloat x, jfloat y, jfloat rightX, jfloat rightY) { pad.move({x, y}, {rightX, rightY}); }
// The user leaves: the last chance to say how far the program came.
extern "C" JNIEXPORT void JNICALL Java_dev_rocsu_app_GameActivity_report(JNIEnv*, jobject) {
  std::lock_guard hold(windowLock);
  if (controls.report) controls.report();
}
extern "C" JNIEXPORT void JNICALL Java_dev_rocsu_app_GameActivity_loseWindow(JNIEnv*, jobject) {
  std::lock_guard hold(windowLock);
  windowNumber++;
  if (renderer) renderer->loseWindow();
  if (window) ANativeWindow_release(window);
  window = nullptr;
}
extern "C" JNIEXPORT void JNICALL Java_dev_rocsu_app_GameActivity_newWindow(JNIEnv* env, jobject, jobject surface) {
  std::lock_guard hold(windowLock);
  windowNumber++;
  if (renderer) renderer->loseWindow();
  if (window) ANativeWindow_release(window);
  window = ANativeWindow_fromSurface(env, surface);
  if (renderer) changeWindow();
}
// The window on the other screen, for the GamePad's picture. Without a surface: it goes away, and must not be used after this returns.
extern "C" JNIEXPORT void JNICALL Java_dev_rocsu_app_GameActivity_padWindow(JNIEnv* env, jobject, jobject surface) {
  std::lock_guard hold(windowLock);
  if (renderer) renderer->loseWindow(true);
  if (padWindow) ANativeWindow_release(padWindow);
  padWindow = surface ? ANativeWindow_fromSurface(env, surface) : nullptr;
  if (renderer && padWindow) renderer->newWindow(surfaceForPad, true);
}
extern "C" JNIEXPORT void JNICALL Java_dev_rocsu_app_GameActivity_pause(JNIEnv*, jobject, jboolean on) {
  std::lock_guard hold(windowLock);
  resting = on;
  if (started) changeSound(!on);  // not before the log is there
  if (controls.pause) controls.pause(on);
}
extern "C" JNIEXPORT void JNICALL Java_dev_rocsu_app_GameActivity_look(JNIEnv*, jobject, jint how, jboolean hard, jboolean smooth) {
  std::lock_guard hold(windowLock);
  shape = rocsu::gfx::VulkanRenderer::Shape(how);
  sharp = hard; smoothMotion = smooth;
  if (renderer) { renderer->look(shape, sharp); renderer->smooth(smooth); }
}
// How much of what the last runs drew is ready: thousandths, or -1 when there is nothing to wait for.
extern "C" JNIEXPORT jint JNICALL Java_dev_rocsu_app_GameActivity_preparing(JNIEnv*, jobject) {
  std::lock_guard hold(windowLock);
  if (!renderer || renderer->started || !renderer->made.remembered) return -1;
  return jint(uint64_t(renderer->made.early) * 1000 / renderer->made.remembered);
}
// Milliseconds that the program ran, pictures, draws, draws left out, and pictures that smooth motion made; or nothing before it starts.
extern "C" JNIEXPORT jboolean JNICALL Java_dev_rocsu_app_GameActivity_numbers(JNIEnv* env, jobject, jlongArray to) {
  std::lock_guard hold(windowLock);
  if (!controls.numbers) return false;
  const auto n = controls.numbers();
  const jlong all[5] = {jlong(n.seconds * 1000), jlong(n.pictures), jlong(n.draws), jlong(n.leftOut), jlong(n.between)};
  env->SetLongArrayRegion(to, 0, 5, all);
  return true;
}
