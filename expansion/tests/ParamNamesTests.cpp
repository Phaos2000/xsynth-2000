// GPL-2.0-or-later. Parameter display names must safely cover every host parameter.
#include "ParamNames.h"
#include <cstring>
#include <iostream>
using namespace xs;

int main() {
  int checks = 0;
  auto expect = [&](int id, const char* expected) {
    char name[64]{};
    morph::paramName(id, name, sizeof name);
    ++checks;
    if(std::strcmp(name, expected) != 0) {
      std::cerr << "Unexpected name for parameter " << id << ": " << name << " (expected " << expected << ")\n";
      return false;
    }
    return true;
  };
  bool ok = true;
  for(int id = 0; id < Count; ++id) {
    char name[64]{};
    morph::paramName(id, name, sizeof name);
    ++checks;
    if(!name[0]) { std::cerr << "Empty parameter name: " << id << '\n'; ok = false; }
  }
  ok &= expect(0, "VCO1 Pitch");
  ok &= expect(23, "Volume");
  ok &= expect(17, "EG2 Sustain");
  for(int id = DriveExtension; id < Count; ++id) {
    char fallback[64]{};
    std::snprintf(fallback, sizeof fallback, "Param %d", id);
    ok &= expect(id, fallback);
  }
  std::cout << checks << " parameter name checks\n";
  return ok ? 0 : 1;
}
