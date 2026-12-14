// JokerMenu: a story-mode menu for GTA VI under the Xbox layers (VODKA, larp, darner). Loaded from the layer's mods
// folder as a plain DLL. Opens with F8 (Settings › Open key).
#include <windows.h>

#include "core/core.h"
#include "features/features.h"
#include "render/gfx.h"
#include "ui/lang.h"
#include "ui/menu.h"

namespace {

void menuMain() {
    gfx::startOverlay();
    feat::init();
    ui::notify(T("JokerMenu is ready: press F8"), 0xE80F);
    bool wasOpen = false;
    for (;;) {
        feat::tick();
        ui::tick();
        if (wasOpen && !ui::isOpen()) feat::onClose();
        wasOpen = ui::isOpen();
        jm::wait(0);
    }
}

}  // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(module);
        jm::start(module, menuMain);
    }
    return TRUE;
}
