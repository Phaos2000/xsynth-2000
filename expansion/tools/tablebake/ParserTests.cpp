// GPL-2.0-or-later. Synthetic parser tests; include the actual tool, no rendering.
#define main tablebake_program_main
#include "tablebake.cpp"
#undef main
#include <filesystem>
#include <stdexcept>
static void check(bool ok,const char*what){if(!ok)throw std::runtime_error(what);}
int main(int argc,char**argv){
  if(argc!=3){std::cerr<<"ParserTests EMPTY_TEST_DIR PUBLIC_TABLES_SRC\n";return 2;}
  const std::filesystem::path folder=argv[1];
  auto file=folder/"synthetic.spec";
  if(std::filesystem::exists(file)||std::filesystem::exists(folder/"missing.spec")){std::cerr<<"use an empty test directory\n";return 2;}
  std::filesystem::create_directories(folder);
  auto write=[&](const std::string&s){std::ofstream out(file,std::ios::binary);out<<s;check(bool(out),"fixture write failed");};
  try{
    std::vector<Preset> ps;
    write("# Example comment with = sign\n#comment\n@ Synthetic One | pad | Dark | pad | 125 | Synthetic\n#21 = n:0.25\nB:#22=n:0.3\nVCO1 Wave = sine\nwheel=0.6\n");
    check(parseSpec(file.string(),ps)&&ps.size()==1,"valid numeric ID, named, MORPH and wheel assignments parse");
    check(ps[0].s[21]==.25,"numeric #id must not be a comment");
    check(ps[0].hasMorph&&ps[0].m.overlays[0].count==1&&ps[0].m.overlays[0].entries[0].id==22&&ps[0].m.overlays[0].entries[0].value==.3,"MORPH numeric assignment survives");
    check(ps[0].s[24]==0&&ps[0].wheel.size()==1&&ps[0].wheel[0].second==.6,"named assignment and wheel unchanged");
    check(ps[0].bpm==125&&ps[0].category=="pad"&&ps[0].notes=="Synthetic","metadata header preserved");
    auto bad=[&](const std::string&s){
      write(s);
      check(!parseSpec(file.string(),ps),"bad recipe should fail");
      check(ps.size()==1&&ps[0].s[21]==.25,"bad recipe must not append or modify prior preset");
    };
    check(!parseSpec((folder/"missing.spec").string(),ps)&&ps.size()==1,"missing file fails");
    bad("");bad("# only comment\n");bad("#21=n:0.2\n");bad("@ | pad\n");
    bad("@ Broken | pad | | pad | NaN\n");bad("@ Broken | pad | | pad | 125junk\n");
    bad("@ Broken | pad | | pad | 0\n");bad("@ Broken | pad | | pad | -1\n");
    bad("@ Broken | pad | | pad | 125 | a | b\n");
    for(const std::string&s:{"#","=","#21","= n:0.3","#x=n:0.2","#21junk=n:0.1","#-1=n:0","#999999999999999999999=n:.2",
                             "#21=n:NaN","#21=n:Inf","#21=n:-0.1","#21=n:1.01","#21=n:0.25junk","#21=n:",
                             "B:#21=n:NaN","B:#-1=n:0","Wheel=NaN","Wheel=1.1","Wheel=0.3junk","not a parameter = n:0.4"}){
      // Bare # is a legal comment, not a malformed assignment.
      if(s=="#")continue;
      bad("@ Broken\n#21=n:0.7\n"+s+"\n");
    }
    bad("@ Broken\n#"+std::to_string(Count)+"=n:0.5\n");
    std::vector<Preset> baked;
    check(parseSpec(argv[2],baked)&&baked.size()==5,"public auxiliary tablebake source recipe still parses");
    check(baked[0].name=="AURORA KEY A"&&baked[3].name=="AURORA KEY D"&&baked[4].name=="NEBULA BELL SOURCE","public recipe identity/order");
    std::filesystem::remove(file);
    std::cout<<"parser regression passed: valid numeric and named grammar, public auxiliary recipe, transactional malformed rejection\n";
    return 0;
  }catch(const std::exception&e){std::cerr<<"FAIL: "<<e.what()<<"\n";return 1;}
}
