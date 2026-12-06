// GPL-2.0-or-later. Offline sampled-frame attribution, never compiled in plugin.
#pragma once
#include <array>
#include <cstdint>
#include <intrin.h>
namespace engineProfile {
enum Id {Next,Voice,Control,FilterTargets,Envelope,Oscillator,TableHead,Analytic,Filter,Lfo,Prepare,Width,Topology,Retire,Allocate,Transitions,NoteSharing,MemberBatch,MemberTable,MemberAnalytic,MemberFilter,SharedAdvance,Count};
inline constexpr const char* Names[]={"fixed_engine_and_summing","voice_other_and_mixing","modulation_control","filter_targets","envelopes","oscillator_dispatch","table_head_and_reader","analytic_generation","filter_audio","global_lfos","parameter_preparation","width_panning","live_unison_topology","retiring_voices","note_allocation","mode_transitions","note_sharing_and_materialization","member_lane_batch","member_table_lanes","member_analytic_lanes","member_filter_lanes","shared_note_advancement"};
struct Counter {uint64_t inclusive=0,exclusive=0,calls=0;};
inline std::array<Counter,Count> counters{};
inline bool enabled=false;
struct Scope {
 inline static Scope*top=nullptr;Scope*parent=nullptr;uint64_t start=0,children=0;int id=-1;
 explicit Scope(int category){if(!enabled)return;id=category;parent=top;top=this;unsigned aux;start=__rdtscp(&aux);}
 ~Scope(){if(id<0)return;unsigned aux;uint64_t elapsed=__rdtscp(&aux)-start;auto&c=counters[id];c.inclusive+=elapsed;c.exclusive+=elapsed-children;++c.calls;if(parent)parent->children+=elapsed;top=parent;}
};
}
