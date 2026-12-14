#pragma once
namespace feat {
void init();     // languages, settings, pages
void tick();     // held effects, every frame
void onClose();  // the menu closed: settings are saved
}  // namespace feat
