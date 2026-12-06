// GPL-2.0-or-later. Short parameter names (MORPH list, mutation report). Portable: no Windows.
#pragma once
#include "ExpansionParameters.h"
#include <cstdio>
namespace xs::morph {
inline void paramName(int id, char *out, size_t size) {
  for(int k = 0; k < int(sizeof DestinationParams / sizeof *DestinationParams); ++k) if(DestinationParams[k] == id && k != 11) { std::snprintf(out, size, "%s", Destinations[k]); return; }
  if(id == 23) { std::snprintf(out, size, "Volume"); return; }
  if(id == 4) { std::snprintf(out, size, "LFO 1 Rate"); return; }
  if(id == 11) { std::snprintf(out, size, "EG1 Sustain"); return; }
  if(id == 17) { std::snprintf(out, size, "EG2 Sustain"); return; }
  if(id == 27) { std::snprintf(out, size, "Hard Sync"); return; }
  if(id == 28) { std::snprintf(out, size, "VCF Slope"); return; }
  if(id == DistMode) { std::snprintf(out, size, "Dist Mode"); return; }
  if(id == DistDrive) { std::snprintf(out, size, "Dist Drive"); return; }
  if(id == DistMix) { std::snprintf(out, size, "Dist Mix"); return; }
  if(id == DistOutput) { std::snprintf(out, size, "Dist Output"); return; }
  if(id == DistPlace) { std::snprintf(out, size, "Dist Place"); return; }
  if(id == Width) { std::snprintf(out, size, "Width"); return; }
  if(id == VcfBKeytrack) { std::snprintf(out, size, "VCF B Keytrack"); return; }
  if(id == VcfBType) { std::snprintf(out, size, "VCF B Type"); return; }
  if(id == VcfBSlope) { std::snprintf(out, size, "VCF B Slope"); return; }
  if(id == VcfRoute) { std::snprintf(out, size, "VCF Route"); return; }
  if(id == Eg2Sync) { std::snprintf(out, size, "EG2 Loop"); return; }
  if(id == Eg2Rate) { std::snprintf(out, size, "EG2 Rate"); return; }
  if(id >= ExtraLfoFirst && id < NewMatrixFirst) {
    const char *f[] = {"Rate", "Pitch", "Filter", "Wave", "Clock", "Phase", "Polarity", "Digital", "Division"};
    std::snprintf(out, size, "LFO %d %s", (id - ExtraLfoFirst) / 9 + 2, f[(id - ExtraLfoFirst) % 9]); return;
  }
  if(matrixSlot(id) >= 0) { std::snprintf(out, size, "Matrix %d Amt", matrixSlot(id) + 1); return; }
  if(id >= OscSourceFirst && id < PositionRouteFirst) { const char *f[] = {"Source", "Table", "Slot", "Position", "Sample", "Frame"}; std::snprintf(out, size, "VCO%d %s", (id - OscSourceFirst) / 6 + 1, f[(id - OscSourceFirst) % 6]); return; }
  if(id >= RasterFirst && id < PreWidthCount) { std::snprintf(out, size, "VCO%d Raster", id - RasterFirst + 1); return; }
  if(id >= 34 && id < MatrixFirst) { std::snprintf(out, size, "%s", extraSpecs[id - 34].name); return; }
  std::snprintf(out, size, "Param %d", id);
}
} // namespace xs::morph
