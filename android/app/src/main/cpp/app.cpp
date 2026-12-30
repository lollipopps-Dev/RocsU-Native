// The bridge between the Android screen (Java) and the C++ core.
#include <jni.h>
#include <android/native_window_jni.h>
#include <fcntl.h>
#include <unistd.h>
#define VK_USE_PLATFORM_ANDROID_KHR
#include <vulkan/vulkan.h>
#include <functional>
#include <mutex>
#include <string>
#include <vector>
#include "../../../../../core/os/pad.h"
#include "../../../../../core/selftest.h"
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
static bool windowLost;
static std::function<void()> report;
static rocsu::Pad pad;

extern "C" JNIEXPORT void JNICALL Java_dev_rocsu_app_GameActivity_run(JNIEnv* env, jobject self, jobject surface, jstring text, jobjectArray words) {
  // Everything the program and we say goes into a file: the main app reads it, also after a crash.
  const char* path = env->GetStringUTFChars(text, nullptr);
  if (int f = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_APPEND, 0600); f >= 0) { dup2(f, 1); dup2(f, 2); close(f); }
  env->ReleaseStringUTFChars(text, path);
  setvbuf(stdout, nullptr, _IOLBF, 1024);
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
  ANativeWindow* window = ANativeWindow_fromSurface(env, surface);
  rocsu::Host host;
  host.pad = &pad;
  host.leave = [=](int code) {
    fflush(stdout);
    JNIEnv* mine;
    java->AttachCurrentThread(&mine, nullptr);
    mine->CallVoidMethod(activity, ended, code);
    for (;;) pause();  // the activity ends this process
  };
  host.windowExtension = VK_KHR_ANDROID_SURFACE_EXTENSION_NAME;
  host.makeWindow = [window](void* instance, void* find) -> uint64_t {
    VkInstance vk = static_cast<VkInstance>(instance);
    auto make = reinterpret_cast<PFN_vkCreateAndroidSurfaceKHR>(reinterpret_cast<PFN_vkGetInstanceProcAddr>(find)(vk, "vkCreateAndroidSurfaceKHR"));
    VkAndroidSurfaceCreateInfoKHR info{VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR, nullptr, 0, window};
    VkSurfaceKHR made = VK_NULL_HANDLE;
    return window && make && make(vk, &info, nullptr, &made) == VK_SUCCESS ? uint64_t(made) : 0;
  };
  host.started = [](rocsu::gfx::VulkanRenderer* r) {
    std::lock_guard hold(windowLock);
    renderer = r;
    if (r && windowLost) r->loseWindow();
  };
  host.reporter = [](std::function<void()> f) { std::lock_guard hold(windowLock); report = std::move(f); };
  host.leave(rocsu::command(int(command.size()), argv.data(), host));
}
extern "C" JNIEXPORT void JNICALL Java_dev_rocsu_app_GameActivity_press(JNIEnv*, jclass, jint buttons) { pad.press(uint32_t(buttons)); }
extern "C" JNIEXPORT void JNICALL Java_dev_rocsu_app_GameActivity_move(JNIEnv*, jclass, jfloat x, jfloat y, jfloat rightX, jfloat rightY) { pad.move({x, y}, {rightX, rightY}); }
// The user leaves: the last chance to say how far the program came.
extern "C" JNIEXPORT void JNICALL Java_dev_rocsu_app_GameActivity_report(JNIEnv*, jobject) {
  std::lock_guard hold(windowLock);
  if (report) report();
}
extern "C" JNIEXPORT void JNICALL Java_dev_rocsu_app_GameActivity_loseWindow(JNIEnv*, jobject) {
  std::lock_guard hold(windowLock);
  windowLost = true;
  if (renderer) renderer->loseWindow();
}
