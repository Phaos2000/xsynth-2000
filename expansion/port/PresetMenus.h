// GPL-2.0-or-later. Themed menus owned by the preset manager: the browser row menu and
// the header name-field menu. Command ids are local to these menus.
#pragma once
#include "ThemedMenu.h"
namespace xs::presets::menus {
enum Command { MoreLikeThis = 1, BreedWithCurrent, Favourite, Rename, Delete, ShowInExplorer,
               Save, SaveAsNew, Init, ImportFile, ImportDssi, ExportFile, Browse };
inline xs::menu::Menu rowMenu(const Library &lib, int entry) {
  using xs::menu::MenuItem; const auto &e = lib.entries[size_t(entry)]; bool user = e.source == Source::User;
  // File actions exist only for user presets; factory rows leave them out instead of greying them.
  xs::menu::Menu m{MenuItem::header(e.meta.name), MenuItem::action("Nearby...", MoreLikeThis), MenuItem::action("Breed with current...", BreedWithCurrent),
                   MenuItem::separator(), MenuItem::check("Favourite", Favourite, lib.isFavourite(e))};
  if (user) for (auto item : {MenuItem::action("Rename...", Rename), MenuItem::action("Delete", Delete), MenuItem::action("Show in Explorer", ShowInExplorer)}) m.push_back(item);
  return m;
}
// Right-click on the header's preset name (design 3.1).
inline xs::menu::Menu nameMenu(bool favourite, bool userPreset, bool hasPreset) {
  using xs::menu::MenuItem;
  // Same rule as the row menu: actions that cannot apply are left out, not greyed.
  xs::menu::Menu m{MenuItem::action("Browse...", Browse)};
  if (hasPreset) m.push_back(MenuItem::check("Favourite", Favourite, favourite));
  m.push_back(MenuItem::separator());
  if (userPreset) m.push_back(MenuItem::action("Save", Save));
  m.push_back(MenuItem::action("Save as new...", SaveAsNew));
  if (userPreset) for (auto item : {MenuItem::action("Rename...", Rename), MenuItem::action("Delete", Delete), MenuItem::action("Show in Explorer", ShowInExplorer)}) m.push_back(item);
  for (auto item : {MenuItem::separator(), MenuItem::action("Init", Init), MenuItem::action("Import file...", ImportFile), MenuItem::action("Import Xsynth-DSSI bank...", ImportDssi), MenuItem::action("Export file...", ExportFile)}) m.push_back(item);
  return m;
}
} // namespace xs::presets::menus
