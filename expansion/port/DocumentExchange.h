// GPL-2.0-or-later. Three fixed document slots; only non-RT producer owns storage.
#pragma once
#include "StateExchange.h"
#include "ArpEdit.h"
namespace xs {
class DocumentExchange {
  using PlayValues=std::array<arp::Pattern::Play,4>;
  struct Slot {table::Document assets;PlayValues loadValues{};StateMessage message;std::atomic<unsigned>status{0};};
  std::array<Slot,3>slots;
  std::atomic<int>pending{-1};
  std::mutex uiOnly;
  StateMailbox outgoing;
  StateMessage latest;
  uint64_t requested=0;
  int latestSlot=0;
  void refreshLatest(){
    StateMessage message;
    if(outgoing.consume(message)){
      if(message.generation>=requested)latest=message;
      else if(!latest.applyParameters)latest.value=message.value; // pending asset-only edit doesn't supersede host automation
    }
  }
  bool restorePartial(table::Document doc,arp::edit::Changes edits){
    refreshLatest();
    int selected=-1;for(int i=0;i<3;++i){unsigned free=0;if(slots[i].status.compare_exchange_strong(free,3,std::memory_order_acq_rel)){selected=i;break;}}
    if(selected<0)return false;
    auto&slotData=slots[selected];slotData.assets=std::move(doc);
    slotData.message=latest;slotData.message.generation=++requested;slotData.message.applyParameters=false;slotData.message.preservePerformance=false;
    slotData.message.arpEditSlots=edits.slots;slotData.message.arpEditKeep=edits.keep;slotData.message.arpEditChords=edits.chords;slotData.message.arpLoadPlay=edits.loadPlay;slotData.message.arpLibrarySlots=edits.librarySlots;
    for(int i=0;i<4;++i)if(edits.loadPlay&(1u<<i))slotData.loadValues[i]=slotData.assets.arp->slots[i].play;
    int superseded=pending.exchange(-1,std::memory_order_acq_rel);
    if(superseded>=0){
      const auto&prior=slots[superseded].message;
      for(int i=0;i<4;++i)if((prior.arpLoadPlay&~edits.loadPlay)&(1u<<i))
        slotData.loadValues[i]=slots[superseded].loadValues[i];
      slotData.message.arpLoadPlay|=prior.arpLoadPlay;
      slotData.message.arpLibrarySlots|=prior.arpLibrarySlots;
      if(prior.applyParameters){slotData.message.value=prior.value;slotData.message.preservePerformance=prior.preservePerformance;slotData.message.applyParameters=true;}
      else {slotData.message.arpEditSlots|=prior.arpEditSlots;slotData.message.arpEditKeep|=prior.arpEditKeep;slotData.message.arpEditChords|=prior.arpEditChords;}
      slots[superseded].assets={};slots[superseded].status.store(0,std::memory_order_release);
    }
    latest=slotData.message;latestSlot=selected;slotData.status.store(1,std::memory_order_release);pending.store(selected,std::memory_order_release);
    return true;
  }
public:
  DocumentExchange(){slots[0].status=2;}
  bool restore(const State&s,const table::Document&doc={},bool preserve=false){
    std::lock_guard<std::mutex>lock(uiOnly);
    int selected=-1;
    for(int i=0;i<3;++i){unsigned free=0;if(slots[i].status.compare_exchange_strong(free,3,std::memory_order_acq_rel)){selected=i;break;}}
    if(selected<0)return false; // Caller may retry off RT; never wait in render.
    auto&slot=slots[selected];slot.assets=doc;slot.message={s,++requested,preserve};latest=slot.message;latestSlot=selected;
    slot.status.store(1,std::memory_order_release);
    int superseded=pending.exchange(selected,std::memory_order_acq_rel);
    if(superseded>=0){slots[superseded].assets={};slots[superseded].status.store(0,std::memory_order_release);}
    return true;
  }
  bool restoreMatrixTarget(int slot,int destination){
    if(slot<0||slot>=MatrixSlots||!validDocumentMatrixTarget(destination))return false;
    std::lock_guard<std::mutex>lock(uiOnly);
    auto doc=slots[latestSlot].assets;doc.matrixTargets[slot]=uint8_t(destination);
    return restorePartial(std::move(doc),{});
  }
  bool restoreArpEdit(const arp::edit::Request&r){
    if(r.kind==arp::edit::Kind::LearnedChord)return false;
    std::lock_guard<std::mutex>lock(uiOnly);
    auto doc=slots[latestSlot].assets;arp::edit::Changes edits;
    if(!arp::edit::apply(doc,r,edits))return false;
    return restorePartial(std::move(doc),edits);
  }
  bool restoreLearnedChord(const arp::edit::Request&r,uint64_t generation){
    std::lock_guard<std::mutex>lock(uiOnly);
    if(r.kind!=arp::edit::Kind::LearnedChord||generation!=requested)return false;
    auto doc=slots[latestSlot].assets;arp::edit::Changes edits;
    if(!arp::edit::apply(doc,r,edits))return false;
    return restorePartial(std::move(doc),edits);
  }
  const PlayValues& loadedPlayValues(int owner)const{return slots[owner].loadValues;}
  bool audioRestore(StateMessage&message,const table::Document*&doc,int&owner){
    int index=pending.exchange(-1,std::memory_order_acq_rel);if(index<0)return false;
    slots[index].status.store(2,std::memory_order_release);message=slots[index].message;doc=&slots[index].assets;owner=index;return true;
  }
  void audioPublish(const State&s,uint64_t generation,unsigned owners,bool numericChanged=true){
    if(numericChanged)outgoing.publish({s,generation});
    for(int i=0;i<3;++i)if(!(owners&(1u<<i))&&slots[i].status.load(std::memory_order_acquire)==2)slots[i].status.store(0,std::memory_order_release);
  }
  std::pair<State,table::Document>snapshot(){
    std::lock_guard<std::mutex>lock(uiOnly);refreshLatest();
    auto saved=latest.value;
    const auto& assets=slots[latestSlot].assets;
    if(latest.arpLoadPlay&&assets.arp)
      arp::edit::loadedPlay(slots[latestSlot].loadValues,latest.arpLoadPlay,discrete(ArpSlot,saved[ArpSlot]),[&](int id,double value){saved[id]=value;});
    return {saved,assets};
  }
};
static_assert(std::atomic<int>::is_always_lock_free,"Document mailbox must be lock free");
}
