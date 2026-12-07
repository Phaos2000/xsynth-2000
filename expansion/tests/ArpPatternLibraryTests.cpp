// GPL-2.0-or-later. Synthetic templates and fresh temporary user roots.
#include "ArpPatternLibrary.h"
#include <iostream>
#include <stdexcept>
#include <thread>
namespace lib = xs::arp::library;
namespace ar = xs::arp;
namespace fs = std::filesystem;

static int checks = 0;
static void expect(bool ok, const char *message) {
  ++checks;
  if (!ok) throw std::runtime_error(message);
}
struct Scratch {
  fs::path dir;
  Scratch() {
    auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    dir = fs::current_path() / ("arp-library-test-" + std::to_string(nonce));
    if (!fs::create_directory(dir)) throw std::runtime_error("cannot acquire test directory");
  }
  ~Scratch() { std::error_code ignored; fs::remove_all(dir,ignored); }
};
static std::string contents(const fs::path &path) {
  std::ifstream in(path,std::ios::binary);
  return {std::istreambuf_iterator<char>(in),std::istreambuf_iterator<char>()};
}
int main(int argc, char **argv) {
  try {
    Scratch tmp;
    lib::Entry a;
    a.name = "TEST ONE"; a.category = "SYNTHETIC"; a.author = "Test"; a.tags = {"RATCHET"};
    a.pattern.length = 32;
    a.pattern.play.valid = true;
    a.pattern.steps[31].slide = true;
    a.pattern.steps[31].modB = -68;
    a.pattern.laneLen[ar::ModB] = 19;
    a.pattern.laneDir[ar::ModB] = ar::Dir::Rev;
    lib::Entry b = a; b.name = "TEST TWO"; b.pattern.length = 12; b.pattern.play.order = ar::Order::Down;
    const auto factory = tmp.dir / "factory.json", users = tmp.dir / "User";
    const auto bytes = lib::factoryJson({a,b});
    std::ofstream(factory,std::ios::binary) << bytes;
    lib::Catalog c;
    expect(c.scan(factory,users) && c.entries.size()==2, "factory discovery");
    expect(!fs::exists(users), "scan created a user folder");
    expect(c.entries[0].tags==a.tags && c.entries[0].author==a.author && c.entries[0].category==a.category,"metadata");
    expect(lib::slotHex(c.entries[0].pattern)==lib::slotHex(a.pattern), "long pattern and MOD B");
    lib::Entry first, second, renamed;
    expect(!c.rename(c.entries[0],"NAME",renamed), "renamed factory");
    expect(c.saveAs(a.pattern,"A 13/16",first) && fs::exists(first.file), "slash save");
    expect(first.file.parent_path()==users && lib::displayName(first.file)==first.name, "file escaped directory");
    expect(!c.saveAs(b.pattern,first.name,second), "duplicate overwrote original");
    expect(!c.saveAs(a.pattern,"",second), "empty name");
    expect(!c.saveAs(a.pattern,std::string(25,'x'),second), "overlength name");
    expect(!c.saveAs(a.pattern,std::string("N\0X",3),second), "embedded nul");
    expect(c.saveAs(b.pattern,"CON",second), "DOS device basename");
    expect(!c.rename(first,second.name,renamed),"rename overwrote destination");
    auto before = contents(first.file);
    expect(c.rename(first,"../COPY",renamed), "escaped-name rename");
    expect(renamed.file.parent_path()==users && !fs::exists(first.file) && contents(renamed.file)==before, "rename changed bytes");
    expect(c.scan(factory,users) && c.entries.size()==4,"fresh rescan");
    expect(c.entries[2].name==renamed.name && c.entries[2].user && lib::slotHex(c.entries[2].pattern)==lib::slotHex(a.pattern),"renamed disk payload");
    expect(contents(factory)==bytes, "factory changed");
    std::string astral;
    for (int i=0; i<24; ++i) astral += "\xF0\x9F\x8E\xB5";
    lib::Entry music;
    expect(c.saveAs(b.pattern,astral,music) && music.file.filename().native().size() <= 255, "24-scalar Unicode save");
    expect(c.scan(factory,users) && c.entries.back().name==astral, "Unicode rescan");
    expect(c.rename(music,"SHORT",music) && lib::displayName(music.file)=="SHORT", "Unicode rename");
    std::ofstream(users/lib::leafName("DAMAGED"))<<"{";
    expect(!c.scan(factory,users) && c.entries.size()==5 && !c.error.empty(),"corrupt row masked other patterns");
    int wins[2]{};
    auto save = [&](int i) {
      lib::Catalog other; other.scan({},users);
      lib::Entry output;
      wins[i] = other.saveAs(i ? a.pattern : b.pattern,"RACE",output);
    };
    std::thread t0(save,0),t1(save,1);
    t0.join();t1.join();
    expect(wins[0]+wins[1]==1, "concurrent Save As did not have one winner");
    if (argc > 1) {
      lib::Catalog real;
      expect(real.scan(argv[1],{}) && real.entries.size()==156, "private collection count");
      for (const auto &e : real.entries) {
        ar::Pattern copy;
        auto hex = lib::slotHex(e.pattern);
        expect(lib::readSlot(hex,copy) && hex==lib::slotHex(copy),"private pattern roundtrip");
      }
    }
    std::cout << checks << " checks passed\n";
    return 0;
  } catch(const std::exception &e) { std::cerr << e.what() << "\n"; return 1; }
}
