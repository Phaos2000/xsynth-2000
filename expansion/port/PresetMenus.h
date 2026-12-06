// GPL-2.0-or-later. Themed menus owned by the preset manager: the browser row menu and
// the header name-field menu. Command ids are local to these menus.
#pragma once
#include "ThemedMenu.h"
namespace xs::presets::menus {
enum Command { MoreLikeThis = 1, BreedWithCurrent, Favourite, Rename, Delete, ShowInExplorer,
               Save, SaveAsNew, Init, ImportFile, ImportDssi, ExportFile, Browse };
inline xs::menu::Menu rowMenu(const Library &lib, int entry) {
  using xs::menu::MenuItem; const auto &e = lib.entries[size_t(entry)]; bool user = e.source == Source::User;
  return {MenuItem::header(e.meta.name), MenuItem::action("More like this", MoreLikeThis), MenuItem::action("Breed with current", BreedWithCurrent),
          MenuItem::separator(), MenuItem::check("Favourite", Favourite, lib.isFavourite(e)),
          user ? MenuItem::action("Rename...", Rename) : MenuItem::action("Rename...", Rename).disabled(),
          user ? MenuItem::action("Delete", Delete) : MenuItem::action("Delete", Delete).disabled(),
          user ? MenuItem::action("Show in Explorer", ShowInExplorer) : MenuItem::action("Show in Explorer", ShowInExplorer).disabled()};
}
// Right-click on the header's preset name (design 3.1).
inline xs::menu::Menu nameMenu(bool favourite, bool userPreset, bool hasPreset) {
  using xs::menu::MenuItem;
  auto onlyIf = [](MenuItem m, bool ok) { return ok ? m : m.disabled(); };
  return {MenuItem::action("Browse...", Browse), onlyIf(MenuItem::check("Favourite", Favourite, favourite), hasPreset), MenuItem::separator(),
          onlyIf(MenuItem::action("Save", Save), userPreset), MenuItem::action("Save as new...", SaveAsNew),
          onlyIf(MenuItem::action("Rename...", Rename), userPreset), onlyIf(MenuItem::action("Delete", Delete), userPreset),
          onlyIf(MenuItem::action("Show in Explorer", ShowInExplorer), userPreset), MenuItem::separator(),
          MenuItem::action("Init", Init), MenuItem::action("Import file...", ImportFile), MenuItem::action("Import Xsynth-DSSI bank...", ImportDssi),
          MenuItem::action("Export file...", ExportFile)};
}
} // namespace xs::presets::menus
