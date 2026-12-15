#pragma once
namespace feat {
void init();     // languages, settings, pages
void tick();
void demo();  // the preview tool: fills the HUD with sample numbers     // held effects, every frame
void onClose();  // the menu closed: settings are saved
}  // namespace feat
