// GPL-2.0-or-later. Included inside WaveProgrammer: the EDIT tab (DRAW v1
// authoring on the shared grid). UI-thread code; publication runs on the worker.
  void drawBusy(bool busy){
    if(busy){drawDisabled.clear();for(const auto&c:children){drawDisabled.push_back({c.window,IsWindowEnabled(c.window)!=FALSE});EnableWindow(c.window,FALSE);}}
    else{for(const auto&c:drawDisabled)EnableWindow(c.first,c.second);drawDisabled.clear();}
  }
  void reloadDraw(bool keepHistory=false){
    if(tab!=Edit||drawJob.valid())return;auto state=owner.read();table::Document doc;const table::Table*t=current(doc);
    int index=int(SendMessageW(list,CB_GETCURSEL,0,0));
    if(t!=drawContext){drawnIndex=t?positionFrame(*t):0;keepHistory=false;keys.clear();}
    drawContext=t;drawReady=t!=nullptr;drawEditable=t&&selectedSource()==1&&t->length>=256;
    // USER cycles have rootBin 1. Do not silently pitch-shift a calibrated,
    // multi-cycle factory frame by copying it into that representation.
    drawCopySupported=!t||t->rootBin==1;
    drawnRevision=owner.readAssetsRevision?owner.readAssetsRevision():0;
    SendMessageW(drawFrames,CB_RESETCONTENT,0,0);int count=t?t->frames:1;drawnIndex=std::clamp(drawnIndex,0,count-1);
    for(int f=0;f<count;++f){auto label=L"EDITING: "+std::to_wstring(f+1)+L"/"+std::to_wstring(count);SendMessageW(drawFrames,CB_ADDSTRING,0,LPARAM(label.c_str()));}
    SendMessageW(drawFrames,CB_SETCURSEL,drawnIndex,0);
    if(!keepHistory){
      drawn={};if(t)drawn=draw::fromSamples(t->pcm.data()+size_t(drawnIndex)*t->length,t->length,256);
      if(drawEditable&&doc.draw){const auto&authored=doc.draw->slots[size_t(index)];
        if(authored.hash==documentState::contentHash(t->length,t->frames,t->pcm))for(const auto&f:authored.frames)
          if(f.index==drawnIndex&&documentState::validDrawFrame(f,*t)){drawn.length=f.length;drawn.points=f.points;break;}}
      history.reset(drawn);}
    SendMessageW(drawResolution,CB_SETCURSEL,drawn.length==32?0:drawn.length==64?1:drawn.length==128?2:3,0);
    EnableWindow(GetDlgItem(window,IdUndo),drawEditable&&history.canUndo());EnableWindow(GetDlgItem(window,IdRedo),drawEditable&&history.canRedo());
    for(int id=IdTransform;id<IdTransform+5;++id)EnableWindow(GetDlgItem(window,id),drawEditable);EnableWindow(tableOps,drawEditable);EnableWindow(drawTool,drawEditable);for(int id=IdShape;id<IdShape+5;++id)EnableWindow(GetDlgItem(window,id),drawEditable);EnableWindow(drawStamp,drawEditable);
    EnableWindow(drawResolution,drawReady);EnableWindow(drawFrames,drawReady);EnableWindow(copyFrame,drawCopySupported);
    EnableWindow(GetDlgItem(window,IdPreviousFrame),drawReady&&drawnIndex>0);EnableWindow(GetDlgItem(window,IdNextFrame),drawReady&&drawnIndex+1<count);
    SetWindowTextW(copyFrame,t?L"COPY FRAME":L"NEW FRAME");
    char text[256];std::snprintf(text,sizeof text,"%s | FRAME %d / %d | %s | %s",drawEditable?"DRAW USER":"READ ONLY",drawnIndex+1,count,
      tool==draw::Tool::Harmonics?(std::string("HARMONIC 1-")+std::to_string(draw::harmonicBars(drawn.length))).c_str():(std::to_string(drawn.length)+" POINTS").c_str(),drawEditable?"APPLIED WHEN THE STROKE ENDS":"COPY TO A USER SLOT TO DRAW");
    {std::wstring t=upper(wide(drawCopySupported?text:"MULTI-CYCLE ROM FRAME | COPY UNAVAILABLE"));setStatus(t);}InvalidateRect(window,nullptr,FALSE);
  }
  // Returns true when a publication job was started.
  bool publishDraw(bool copy,bool pushHistory=true){
    if(preparing()||!drawReady&&!copy||(!copy&&!drawEditable)||(copy&&!drawCopySupported))return false;
    auto doc=owner.readAssets?owner.readAssets():table::Document{};
    int targetSlot=copy?importTarget():int(SendMessageW(list,CB_GETCURSEL,0,0));
    if(targetSlot<0||targetSlot>=16)return false;
    if(copy&&doc.slots[targetSlot]){wchar_t q[160];swprintf_s(q,L"PRESS COPY FRAME AGAIN TO REPLACE USER %d WITH ONE FRAME",targetSlot+1);if(!confirm(IdCopyFrame,q))return false;}
    uint64_t revision=owner.readAssetsRevision?owner.readAssetsRevision():0;
    if(!copy&&revision!=drawnRevision){reloadDraw();setStatus(L"DOCUMENT CHANGED | DRAW RELOADED",true);historyBefore=history;drawnBefore=drawn;return false;}
    draw::Frame authored=drawn;int selectedFrame=copy?0:drawnIndex,oscillator=vco;pushDrawHistory=pushHistory;
    drawJob=worker.submit([doc,authored,targetSlot,selectedFrame,oscillator,revision,copy]()mutable{
      auto old=doc.slots[targetSlot];int length=copy?256:old->playback.length,count=copy?1:old->playback.frames;
      std::vector<float>samples=copy?std::vector<float>(size_t(length)):old->playback.pcm;
      auto changed=draw::playback(authored,length);std::copy(changed.begin(),changed.end(),samples.begin()+ptrdiff_t(size_t(selectedFrame)*length));
      auto metadata=doc.draw?std::make_shared<table::DrawDocument>(*doc.draw):std::make_shared<table::DrawDocument>();
      auto&entry=metadata->slots[size_t(targetSlot)];
      if(copy||!old||entry.hash!=documentState::contentHash(old->playback.length,old->playback.frames,old->playback.pcm))entry.frames.clear();
      entry.frames.erase(std::remove_if(entry.frames.begin(),entry.frames.end(),[&](const table::DrawFrame&f){return f.index==selectedFrame;}),entry.frames.end());
      table::DrawFrame record;record.index=uint16_t(selectedFrame);record.length=authored.length;record.points=authored.points;entry.frames.push_back(record);
      entry.hash=documentState::contentHash(length,count,samples);
      doc.slots[targetSlot]=table::prepareUser(std::move(samples),length,count,copy?"DRAW FRAME":old->name,copy?0:old->sourceRate,copy?0:old->transforms,copy?std::vector<float>{}:old->playback.positions);
      doc.draw=metadata;return DrawPublication{std::move(doc),targetSlot,oscillator,revision,copy};
    });
    drawBusy(true);setStatus(L"PREPARING COMPLETED EDIT | AUDIO THREAD UNCHANGED");SetTimer(window,1,20,nullptr);
    return true;
  }
  void drawFinished(){
    if(!drawJob.valid()||drawJob.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return;
    try{auto publication=drawJob.get();drawBusy(false);
      if(owner.readAssetsRevision&&owner.readAssetsRevision()!=publication.revision)throw std::runtime_error("Document changed while preparing DRAW; edit cancelled");
      auto state=owner.read();if(state[oscParam(publication.vco,0)]!=0)state[oscParam(publication.vco,0)]=1;
      state[oscParam(publication.vco,2)]=publication.slot/15.;auto validated=encodeDocument(state,publication.doc);(void)validated;
      if(!owner.restoreDocument||!owner.restoreDocument(state,publication.doc))throw std::runtime_error("Document handoff busy; DRAW edit not applied");
      owner.lastTableSource[publication.vco]=2;
      // Undo history is committed only after a successful publication (§12.8).
      if(pushDrawHistory)history.push(drawn);
      if(publication.copy){drawnIndex=0;drawContext=nullptr;}
      bool keep=publication.vco==vco&&!publication.copy&&!publication.table;
      if(publication.vco==vco){SendMessageW(bank,CB_SETCURSEL,std::size(table::FamilyNames),0);drawContext=&publication.doc.slots[publication.slot]->playback;}
      auto saved=history;auto staged=drawn;populate();if(keep){history=saved;drawn=staged;reloadDraw(true);}
      if(publication.table&&publication.vco==vco){drawnIndex=pendingIndex;reloadDraw();setStatus(publication.done);}
    }catch(const std::exception&e){
      // Keep Undo/Redo: return to the state before the refused command.
      drawBusy(false);restoreBefore();reloadDraw(true);setStatus(e.what(),true);
    }
  }
  // TABLE... commands change the whole USER table (frame count or many frames) on the worker.
  void tableCommand(int k){
    if(k<1||k>4||preparing()||!drawEditable||drawJob.valid())return;
    if(k==3){if(!keys.erase(drawnIndex))keys.insert(drawnIndex);InvalidateRect(window,nullptr,FALSE);
      wchar_t t[96];swprintf_s(t,L"FRAME %d %s  |  %d KEYFRAMES",drawnIndex+1,keys.count(drawnIndex)?L"IS A KEYFRAME":L"IS NO LONGER A KEYFRAME",int(keys.size()));setStatus(t);return;}
    if(k==2&&!confirm(IdTableOps,L"CHOOSE DELETE FRAME AGAIN TO DELETE FRAME "+std::to_wstring(drawnIndex+1)))return;
    if(k==4){if(keys.size()<2){setStatus(L"MORPH FILL: MARK AT LEAST TWO KEYFRAMES WITH KEY ON/OFF",true);return;}
      if(!confirm(IdTableOps,L"CHOOSE MORPH FILL AGAIN TO REPLACE THE FRAMES BETWEEN THE KEYFRAMES"))return;}
    auto doc=owner.readAssets?owner.readAssets():table::Document{};int targetSlot=int(SendMessageW(list,CB_GETCURSEL,0,0));
    if(targetSlot<0||targetSlot>=16||!doc.slots[targetSlot])return;
    uint64_t revision=owner.readAssetsRevision?owner.readAssetsRevision():0;
    if(revision!=drawnRevision){reloadDraw();setStatus(L"DOCUMENT CHANGED | DRAW RELOADED",true);return;}
    int frame=drawnIndex,oscillator=vco;auto keySet=keys;
    pendingIndex=k==1?frame+1:k==2?std::max(0,frame-1):frame;
    if(k==1)keys=table::edit::shiftKeys(keys,frame,true);else if(k==2)keys=table::edit::shiftKeys(keys,frame,false);
    pushDrawHistory=false;
    drawJob=worker.submit([doc,targetSlot,frame,oscillator,revision,k,keySet]()mutable{
      auto old=doc.slots[targetSlot];table::edit::TableData t{old->playback.length,old->playback.frames,old->playback.pcm};int filled=0;
      if(k==1)table::edit::duplicateFrame(t,frame);else if(k==2)table::edit::deleteFrame(t,frame);else filled=table::edit::morphFill(t,keySet);
      auto metadata=doc.draw?std::make_shared<table::DrawDocument>(*doc.draw):std::make_shared<table::DrawDocument>();auto&entry=metadata->slots[size_t(targetSlot)];
      if(entry.hash!=documentState::contentHash(old->playback.length,old->playback.frames,old->playback.pcm))entry.frames.clear();
      std::vector<table::DrawFrame>kept;for(auto f:entry.frames){int i=f.index;
        if(k==1&&i>frame)++i;
        if(k==2){if(i==frame)continue;if(i>frame)--i;}
        if(k==4){bool inside=false;for(auto it=keySet.begin();std::next(it)!=keySet.end();++it)inside|=i>*it&&i<*std::next(it);if(inside)continue;}
        f.index=uint16_t(i);kept.push_back(f);}
      entry.frames=kept;entry.hash=documentState::contentHash(t.length,t.frames,t.pcm);
      doc.slots[targetSlot]=table::prepareUser(std::move(t.pcm),t.length,t.frames,old->name,old->sourceRate,old->transforms,t.frames==old->playback.frames?old->playback.positions:std::vector<float>{}); // DUPLICATE/DELETE fall back to even spacingdoc.draw=metadata;
      std::wstring done=k==1?L"FRAME DUPLICATED":k==2?L"FRAME DELETED":L"MORPH FILL: "+std::to_wstring(filled)+L" FRAMES";
      return DrawPublication{std::move(doc),targetSlot,oscillator,revision,false,true,done};
    });
    drawBusy(true);setStatus(L"PREPARING TABLE COMMAND | AUDIO THREAD UNCHANGED");SetTimer(window,1,20,nullptr);
  }
  bool inPlot(int x,int y)const{auto p=zr(programmerGrid::plot());return x>=p.x&&x<p.x+p.w&&y>=p.y&&y<p.y+p.h;}
  int logical(int v)const{return int(std::lround(double(v)*96/dpi));}
  void drawPoint(int x,int y){
    int index=programmerGrid::pointAt(logical(x),drawn.length);double amplitude=programmerGrid::levelAt(logical(y));
    switch(tool){
    case draw::Tool::Pencil:draw::stroke(drawn,lastPoint,lastAmplitude,index,amplitude);lastPoint=index;lastAmplitude=amplitude;break;
    case draw::Tool::Line:drawn=draw::line(beforeStroke,strokePath.front(),{index,amplitude});break;
    case draw::Tool::Curve:strokePath.push_back({index,amplitude});drawn=draw::curve(beforeStroke,strokePath);break;
    case draw::Tool::Smooth:draw::smooth(drawn,index);break;
    case draw::Tool::Harmonics:{auto p=programmerGrid::plot();int K=draw::harmonicBars(drawn.length),lx=logical(x);
      int bar=std::clamp(1+(lx-p.x)*K/p.w,1,K);double amp=std::clamp(double(p.y+p.h-logical(y))/p.h,0.,1.);
      int from=lastPoint<1?bar:lastPoint;for(int k=std::min(from,bar);k<=std::max(from,bar);++k){double t=from==bar?1.:double(k-from)/(bar-from);draw::setHarmonic(strokeSpectrum,k,lastAmplitude+(amp-lastAmplitude)*t);}
      lastPoint=bar;lastAmplitude=amp;drawn=draw::fromSpectrum(strokeSpectrum,drawn.length);
      double peak=draw::spectrumPeak(strokeSpectrum,drawn.length);wchar_t t[128];
      if(peak>1)swprintf_s(t,L"HARMONIC %d: %.0f%%  |  CLIPS (PEAK %.2f): LOWER A BAR OR NORMALIZE",bar,amp*100,peak);else swprintf_s(t,L"HARMONIC %d: %.0f%%",bar,amp*100);
      setStatus(t,peak>1);break;}}
    RECT r=win(zr(programmerGrid::canvas()));InvalidateRect(window,&r,FALSE);
  }
  bool strokeStart(int x,int y){
    if(!drawEditable||preparing()||!inPlot(x,y))return false;
    if(owner.readAssetsRevision&&owner.readAssetsRevision()!=drawnRevision){reloadDraw();return true;}
    beforeStroke=drawn;drawing=true;lastPoint=programmerGrid::pointAt(logical(x),drawn.length);lastAmplitude=programmerGrid::levelAt(logical(y));
    strokePath.assign(1,{lastPoint,lastAmplitude});
    if(tool==draw::Tool::Harmonics){strokeSpectrum=draw::spectrum(drawn);lastPoint=0;}
    drawPoint(x,y);SetCapture(window);return true;
  }
  void strokeEnd(int x,int y){
    drawPoint(x,y);drawing=false;ReleaseCapture();
    if(!(drawn==beforeStroke)){rememberBefore(beforeStroke);if(!publishDraw(false)){restoreBefore();InvalidateRect(window,nullptr,FALSE);}}
  }
  void drawCommand(int id,int code){
    if(id==IdDrawFrames&&code==CBN_SELENDOK){drawnIndex=int(SendMessageW(drawFrames,CB_GETCURSEL,0,0));reloadDraw();return;}
    if(id==IdPreviousFrame||id==IdNextFrame){drawnIndex+=id==IdNextFrame?1:-1;reloadDraw();return;}
    if(id==IdPoints&&code==CBN_SELENDOK&&!preparing()){
      int choice=int(SendMessageW(drawResolution,CB_GETCURSEL,0,0));
      if(choice>=0&&choice<4){rememberBefore(drawn);drawn=draw::resized(drawn,32<<choice);if(drawEditable){if(!publishDraw(false))restoreBefore();}else reloadDraw(true);}return;}
    if(id==IdCopyFrame){rememberBefore(drawn);publishDraw(true);return;}
    if(id>=IdShape&&id<IdShape+5&&!preparing()&&drawEditable){rememberBefore(drawn);draw::shape(drawn,draw::Shape(id-IdShape));
      if(!publishDraw(false)){restoreBefore();InvalidateRect(window,nullptr,FALSE);}return;}
    if(id==IdTableOps&&code==CBN_SELENDOK){int k=int(SendMessageW(tableOps,CB_GETCURSEL,0,0));SendMessageW(tableOps,CB_SETCURSEL,0,0);tableCommand(k);return;}
    if(id==IdTool&&code==CBN_SELENDOK){tool=draw::Tool(std::clamp(int(SendMessageW(drawTool,CB_GETCURSEL,0,0)),0,4));reloadDraw(true);return;}
    if(id==IdStamp&&code==CBN_SELENDOK){int k=int(SendMessageW(drawStamp,CB_GETCURSEL,0,0));SendMessageW(drawStamp,CB_SETCURSEL,0,0);
      if(k<1||k>7||preparing()||!drawEditable)return;
      rememberBefore(drawn);if(k==7)draw::transform(drawn,draw::Transform::Clear);else drawn=draw::stamp(draw::Stamp(k-1),drawn.length);
      if(!publishDraw(false)){restoreBefore();InvalidateRect(window,nullptr,FALSE);}return;}
    if(id>=IdTransform&&id<=IdRedo&&!preparing()&&drawEditable){
      rememberBefore(drawn);bool changed=true;
      if(id==IdUndo)changed=history.undo(drawn);else if(id==IdRedo)changed=history.redo(drawn);else draw::transform(drawn,draw::Transform(id-IdTransform));
      if(changed&&!publishDraw(false,id<IdUndo)){restoreBefore();InvalidateRect(window,nullptr,FALSE);}return;}
  }
