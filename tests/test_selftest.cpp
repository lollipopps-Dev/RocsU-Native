// The same check the Android app runs on the device.
#include "../core/selftest.h"
#include "check.h"
int main() {
  std::string e = rocsu::selfTest();
  if (!e.empty()) printf("%s\n", e.c_str());
  CHECK(e.empty());
  return done("test_selftest");
}
