// GPL-2.0-or-later. Bridge between preset metadata (PresetMeta.h) and the patch
// document (table::Document::meta, saved as the EDT "META" sub-chunk by
// EditorData.h). Off the audio path.
#pragma once
#include "DocumentAssets.h"
#include "PresetMeta.h"
#include <memory>
namespace xs::presets {
static_assert(MaxMetaBytes == 16384 && MetaChunkVersion == 1, "keep in step with EditorData.h MaxMetaChunkBytes/MetaChunkVersion");
// Stores `m` (sanitised) in the document. Throws only if the JSON exceeds 16 KiB,
// which the field limits make impossible for a sanitised Meta.
inline void setMeta(table::Document &doc, const Meta &m) {
  auto bytes = encodeMeta(sanitized(m));
  doc.meta = std::make_shared<const std::string>(bytes.begin(), bytes.end());
}
inline void clearMeta(table::Document &doc) { doc.meta.reset(); }
// False when the document carries no (valid) metadata; `out` is then untouched.
inline bool getMeta(const table::Document &doc, Meta &out) {
  if (!doc.meta || doc.meta->empty()) return false;
  return decodeMeta(reinterpret_cast<const uint8_t *>(doc.meta->data()), doc.meta->size(), out);
}
// The bytes of an .XseDev preset file: the sound plus its metadata.
template <class S> std::vector<uint8_t> encodePreset(const S &s, table::Document doc, const Meta &m) {
  setMeta(doc, m); return encodeDocument(s, doc);
}
} // namespace xs::presets
