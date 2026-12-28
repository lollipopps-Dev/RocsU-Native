// The bridge between the Android screen (Java) and the C++ core.
#include <jni.h>
#include <unistd.h>
#include <vulkan/vulkan.h>
#include <string>
#include <vector>
#include "../../../../../core/selftest.h"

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
