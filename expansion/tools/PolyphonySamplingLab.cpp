// GPL-2.0-or-later. Self-process PC/stack sampling; no audio device or host UI.
#define main unused_scaling_entry
#include "PolyphonyCpuLab.cpp"
#undef main
#include <dbghelp.h>
#include <thread>
#include <atomic>
#include <map>
int main(int argc,char**argv){try{check(argc==3,"preset output");std::ifstream input(argv[1],std::ios::binary);std::vector<uint8_t>bytes{std::istreambuf_iterator<char>(input),{}};xs::State state;xs::table::Document assets;check(xs::decodeDocument(bytes.data(),bytes.size(),state,assets),"preset decode");
 HANDLE process=GetCurrentProcess();SymSetOptions(SYMOPT_LOAD_LINES|SYMOPT_UNDNAME|SYMOPT_DEFERRED_LOADS);check(SymInitialize(process,nullptr,TRUE),"symbols");std::ofstream csv(argv[2]);csv<<"scene,file,line,function,samples\n";
 for(int scene:{0,2,10,15}){std::atomic<bool>ready=false,done=false;std::map<std::string,int>counts;
  std::thread worker([&]{_mm_setcsr(_mm_getcsr()|0x8040);cpuAudit::pin();auto e=std::make_unique<xs::Engine>();setup(*e,state,assets,scene,3,4);ready=true;double sum=0;while(!done)sum+=e->next();check(std::isfinite(sum),"finite worker");});
  while(!ready)Sleep(1);HANDLE thread=worker.native_handle();
  for(int i=0;i<1500;++i){Sleep(1);if(SuspendThread(thread)==DWORD(-1))continue;CONTEXT context{};context.ContextFlags=CONTEXT_FULL;
   if(!GetThreadContext(thread,&context)){ResumeThread(thread);continue;}STACKFRAME64 stack{};stack.AddrPC.Offset=context.Rip;stack.AddrPC.Mode=AddrModeFlat;stack.AddrFrame.Offset=context.Rbp;stack.AddrFrame.Mode=AddrModeFlat;stack.AddrStack.Offset=context.Rsp;stack.AddrStack.Mode=AddrModeFlat;std::string location="unknown,0,unknown";
   for(int frame=0;frame<12;++frame){DWORD64 address=frame?stack.AddrPC.Offset:context.Rip;char storage[sizeof(SYMBOL_INFO)+1024]{};auto*symbol=reinterpret_cast<SYMBOL_INFO*>(storage);symbol->SizeOfStruct=sizeof(SYMBOL_INFO);symbol->MaxNameLen=1023;DWORD64 displacement=0;std::string name=SymFromAddr(process,address,&displacement,symbol)?symbol->Name:"unknown";for(auto&c:name)if(c==',')c=';';IMAGEHLP_LINE64 line{};line.SizeOfStruct=sizeof(line);DWORD delta=0;
    if(SymGetLineFromAddr64(process,address,&delta,&line)){std::string file=line.FileName;file=file.substr(file.find_last_of("\\/")+1);location=file+","+std::to_string(line.LineNumber)+","+name;break;}
    if(frame==0)location="unknown,0,"+name;
    if(!StackWalk64(IMAGE_FILE_MACHINE_AMD64,process,thread,&stack,&context,nullptr,SymFunctionTableAccess64,SymGetModuleBase64,nullptr))break;
   }ResumeThread(thread);++counts[location];
  }done=true;worker.join();for(auto&c:counts)csv<<scenes[scene]<<','<<c.first<<','<<c.second<<'\n';csv.flush();std::cout<<scenes[scene]<<" 1500 samples done\n";
 }SymCleanup(process);return 0;
 }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
