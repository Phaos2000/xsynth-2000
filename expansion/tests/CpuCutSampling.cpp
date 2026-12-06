// GPL-2.0-or-later. Offline Windows thread-context sampling, never in plugin.
#define NOMINMAX
#include <windows.h>
#include <dbghelp.h>
#include "Core.h"
#include "CpuCutWorst.h"
#include <vector>
#include <iterator>
#include <thread>
#include <atomic>
#include <map>
#include <string>
#include <fstream>
#include <iostream>
int main(int argc,char**argv){
 HANDLE process=GetCurrentProcess();SymSetOptions(SYMOPT_LOAD_LINES|SYMOPT_UNDNAME|SYMOPT_DEFERRED_LOADS);if(!SymInitialize(process,nullptr,TRUE))return 1;
 std::ofstream csv(argc>1?argv[1]:"sampling.csv");csv<<"case,location,samples\n";
 std::vector<uint8_t>patchBytes[2];for(int f=0;f<2&&argc>2+f;++f){std::ifstream in(argv[2+f],std::ios::binary);patchBytes[f]={std::istreambuf_iterator<char>(in),{}};}
 for(int mode:{-4,-3,-2,-1,10,6,3}){std::atomic<bool>done{false},ready{false};std::map<std::string,int>samples;
 std::thread worker([&]{_mm_setcsr(_mm_getcsr()|0x8040);static xs::Engine e;static xs::table::Document doc;doc={};auto s=worstState(doc,mode<0?0:mode);int chord=mode<0?(mode==-1||mode==-3?1:8):8;if(mode<0){doc={};auto&bytes=patchBytes[mode<-2];if(bytes.empty()||!xs::decodeDocument(bytes.data(),bytes.size(),s,doc)){ready=true;return;}}e.setAssets(&xs::table::factoryBank(),&doc);e.reset(48000);e.transport(125,true,0,true);for(int i=0;i<xs::Count;++i)e.set(i,s[i]);for(int n=0;n<chord;++n)e.note((chord==1?50:36+n*7),true,.9f,n);for(int i=0;i<9600;++i)e.next();ready=true;float sum=0;long count=0;while(!done){sum+=e.next();if(++count%36000==0)for(int n=0;n<chord;++n){e.note((chord==1?50:36+n*7),false,0,n);e.note((chord==1?50:36+n*7),true,.9f,n);}}volatile float sink=sum;(void)sink;});
 while(!ready)Sleep(1);HANDLE thread=worker.native_handle();
 for(int sample=0;sample<3000;++sample){Sleep(1);if(SuspendThread(thread)==DWORD(-1))return 2;CONTEXT context{};context.ContextFlags=CONTEXT_FULL;GetThreadContext(thread,&context);STACKFRAME64 stack{};stack.AddrPC.Offset=context.Rip;stack.AddrPC.Mode=AddrModeFlat;stack.AddrFrame.Offset=context.Rbp;stack.AddrFrame.Mode=AddrModeFlat;stack.AddrStack.Offset=context.Rsp;stack.AddrStack.Mode=AddrModeFlat;
 std::string location;for(int frame=0;frame<12;++frame){DWORD64 address=frame?stack.AddrPC.Offset:context.Rip;char storage[sizeof(SYMBOL_INFO)+1024]{};auto*symbol=reinterpret_cast<SYMBOL_INFO*>(storage);symbol->SizeOfStruct=sizeof(SYMBOL_INFO);symbol->MaxNameLen=1023;DWORD64 displacement=0;std::string name=SymFromAddr(process,address,&displacement,symbol)?symbol->Name:"unknown";IMAGEHLP_LINE64 line{};line.SizeOfStruct=sizeof(line);DWORD delta=0;
 if(SymGetLineFromAddr64(process,address,&delta,&line)){std::string file=line.FileName;if(file.find("port")!=std::string::npos&&(file.find(".h")!=std::string::npos)&&file.find("MSVC")==std::string::npos||file.find("/port/")!=std::string::npos){location=name+" @ "+file.substr(file.find_last_of("\\/")+1)+":"+std::to_string(line.LineNumber);break;}}
 if(frame==0)location=name;
 if(!StackWalk64(IMAGE_FILE_MACHINE_AMD64,process,thread,&stack,&context,nullptr,SymFunctionTableAccess64,SymGetModuleBase64,nullptr))break;}
 ResumeThread(thread);++samples[location];}
 done=true;worker.join();for(auto&entry:samples)csv<<mode<<','<<entry.first<<','<<entry.second<<'\n';csv.flush();}
 SymCleanup(process);return 0;
}
