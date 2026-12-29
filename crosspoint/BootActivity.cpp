#include "BootActivity.h"
#include "fontIds.h"
#include "pocket/PocketMark.h"
#include <GfxRenderer.h>

void BootActivity::onEnter() {
    Activity::onEnter();
    const int center = renderer.getScreenHeight() / 2;
    const int left = (renderer.getScreenWidth() - 200) / 2;
    renderer.clearScreen();
    for (int y = 0; y < 200; ++y) {
        for (int x = 0; x < 200; ++x) {
            if (mark[y * 25 + x / 8] & (128 >> (x % 8)))
                renderer.drawPixel(left + x, center - 126 + y);
        }
    }
    renderer.drawCenteredText(UI_12_FONT_ID, center + 84, "Enve Pocket", true, EpdFontFamily::BOLD);
    renderer.displayBuffer();
}
