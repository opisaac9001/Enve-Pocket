#include "BootActivity.h"
#include "pocket/Brand.h"

void BootActivity::onEnter() {
    Activity::onEnter();
    pocket::drawBrand(renderer);
    renderer.displayBuffer();
}
