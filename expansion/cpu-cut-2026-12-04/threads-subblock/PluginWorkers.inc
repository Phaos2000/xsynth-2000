#ifdef XSYNTH_WORKER_THREADS
  // Helper threads exist while the processor is active. Default: one helper
  // (2 threads, phaos 2026-12-06). XSYNTH_WORKERS=<helpers> overrides; 0 = serial.
  std::unique_ptr<xs::GroupWorkers> workers;
  static int workerHelpers(){
    if(const char*value=std::getenv("XSYNTH_WORKERS"))return std::clamp(std::atoi(value),0,xs::GroupWorkers::MaxHelpers);
    DWORD bytes=0;GetLogicalProcessorInformation(nullptr,&bytes);std::vector<SYSTEM_LOGICAL_PROCESSOR_INFORMATION> info(bytes/sizeof(SYSTEM_LOGICAL_PROCESSOR_INFORMATION));
    int cores=0;if(!info.empty()&&GetLogicalProcessorInformation(info.data(),&bytes))for(const auto&i:info)cores+=i.Relationship==RelationProcessorCore;
    return std::clamp(cores-1,0,1);
  }
#endif
