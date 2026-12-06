const fs=require('fs');const f='threads-src/port/Plugin.cpp';let s=fs.readFileSync(f,'utf8');
function rep(a,b){const n=s.split(a).length-1;if(n!==1)throw new Error('count '+n+' for '+a.slice(0,60));s=s.replace(a,()=>b);}
rep('  xs::Engine engine;\n',`  xs::Engine engine;
#ifdef XSYNTH_WORKER_THREADS
  // Candidate only: helper threads exist while the processor is active.
  // XSYNTH_WORKERS=<helpers> overrides the count; 0 keeps the serial path.
  std::unique_ptr<xs::GroupWorkers> workers;
  static int workerHelpers(){
    if(const char*value=std::getenv("XSYNTH_WORKERS"))return std::clamp(std::atoi(value),0,xs::GroupWorkers::MaxHelpers);
    DWORD bytes=0;GetLogicalProcessorInformation(nullptr,&bytes);std::vector<SYSTEM_LOGICAL_PROCESSOR_INFORMATION> info(bytes/sizeof(SYSTEM_LOGICAL_PROCESSOR_INFORMATION));
    int cores=0;if(!info.empty()&&GetLogicalProcessorInformation(info.data(),&bytes))for(const auto&i:info)cores+=i.Relationship==RelationProcessorCore;
    return std::clamp(cores-1,0,3);
  }
#endif
`);
rep(`    engine.reset(processSetup.sampleRate > 0 ? processSetup.sampleRate : 44100);
    return AudioEffect::setActive(on);`,`    engine.reset(processSetup.sampleRate > 0 ? processSetup.sampleRate : 44100);
#ifdef XSYNTH_WORKER_THREADS
    engine.attachWorkers(nullptr);workers.reset();
    if(on){if(int helpers=workerHelpers()){workers=std::make_unique<xs::GroupWorkers>(helpers);engine.attachWorkers(workers.get());}}
#endif
    return AudioEffect::setActive(on);`);
fs.writeFileSync(f,s);console.log('ok');
