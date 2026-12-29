def integrate(root, build, here, write, update):
    write(build / 'lib/KOReaderSync/VerifiedHttp.h', (here / 'VerifiedHttp.h').read_text())
    for name in ['lib/KOReaderSync/KOReaderSyncClient.cpp', 'src/sync/SyncRequest.cpp', 'src/sync/SyncRequest.h']:
        source = (root / name).read_text().replace('<SecureHttpClient.h>', '<VerifiedHttp.h>')
        source = source.replace('freeink::SecureHttpClient', 'pocket::VerifiedHttp')
        source = source.replace('  http.setInsecure();\n', '').replace('  if (http) http->setInsecure();\n', '')
        if 'setInsecure' in source or 'VerifiedHttp' not in source:
            raise SystemExit(f'Unexpected progress client in {name}')
        write(build / name, source)

    update('lib/KOReaderSync/KOReaderCredentialStore.h', [
        (' public:', ' public:\n  bool autoProgress = false;')])
    update('lib/KOReaderSync/KOReaderCredentialStore.cpp', [
        ('  doc["syncOnSleep"] = getSyncOnSleep();', '  doc["syncOnSleep"] = getSyncOnSleep();\n  doc["autoProgress"] = autoProgress;'),
        ('  setSyncOnSleep(doc["syncOnSleep"] | false);', '  setSyncOnSleep(doc["syncOnSleep"] | false);\n  autoProgress = doc["autoProgress"] | false;'),
        ('  username = user;', '  autoProgress = false;\n  username = user;'),
        ('  serverUrl = url;', '  if (serverUrl != url) autoProgress = false;\n  serverUrl = url;')])
    update('src/activities/reader/EpubReaderActivity.h', [
        ('#include "ReaderActivity.h"', '#include "ReaderActivity.h"\n#include "pocket/AutoSync.h"'),
        ('  std::shared_ptr<Epub> epub;', '  std::shared_ptr<Epub> epub;\n  pocket::AutoSync pocketSync;'),
        ('  void prepareForSleep() override;', '  void onExit() override;\n  void prepareForSleep() override;')])
    update('src/activities/reader/EpubReaderActivity.cpp', [
        ('  if (!progressLoaded) fallbackSpineIndex = currentSpineIndex;', '''  if (!isAtEndOfBook() && KOREADER_STORE.autoProgress) {
    RenderLock lock;
    auto position = getCurrentPosition();
    if (cachedVisibleTextOffset) {
      position.visibleTextOffset = *cachedVisibleTextOffset;
      position.hasVisibleTextOffset = true;
    }
    if (pocketSync.open(epub, renderer, position)) {
      currentSpineIndex = cachedSpineIndex = position.spineIndex;
      nextPageNumber = position.pageNumber;
      cachedChapterTotalPageCount = position.totalPages;
      cachedVisibleTextOffset = position.hasVisibleTextOffset ? std::optional<uint32_t>(position.visibleTextOffset)
                                                             : std::nullopt;
      progressLoaded = true;
    }
  }
  if (!progressLoaded) fallbackSpineIndex = currentSpineIndex;'''),
        ('void EpubReaderActivity::prepareForSleep() {', '''void EpubReaderActivity::onExit() {
  if (epub && acceptsRemoteInput() && !footnoteDepth && !isAtEndOfBook()) {
    pocketSync.close(epub, renderer, getCurrentPosition());
  }
  ReaderActivity::onExit();
}

void EpubReaderActivity::prepareForSleep() {
  pocketSync.cancel();'''),
        ('  }\n  toolbarUi->setModel(model);', '''  }
  const std::string heading = std::string("enve  /  ") + model.panelTitle;
  model.panelTitle = heading.c_str();
  toolbarUi->setModel(model);'''),
        ('  switch (moreItems[row].action) {\n    case MA::ROTATE_SCREEN:', '''  switch (moreItems[row].action) {
    case MA::SYNC:
      return KOREADER_STORE.autoProgress ? "Auto" : "";
    case MA::ROTATE_SCREEN:'''),
        ('    overlayPageStored = renderer.storeBwBuffer();\n    ++overlayPaintsAfterRender;',
         '    discardOverlayPage();\n    overlayPageStored = renderer.storeBwBuffer();\n    ++overlayPaintsAfterRender;')])

    write(build / 'src/network/OtaUpdater.cpp', (here / 'OtaUpdater.cpp').read_text())
    update('src/network/OtaUpdater.h', [('  size_t otaSize = 0;', '  std::string expectedHash;')])
    update('src/network/FirmwareBoardTag.h', [
        ('  bool mismatchFound = false;', '  bool matchFound = false;\n  bool mismatchFound = false;'),
        ('  bool mismatch() const', '  bool matched() const { return matchFound; }\n  bool mismatch() const')])
    update('src/network/FirmwareBoardTag.cpp', [
        ('      } else if (nameLen < MAX_NAME', '        matchFound = true;\n      } else if (nameLen < MAX_NAME')])
    update('src/activities/settings/OtaUpdateActivity.cpp', [
        (' + CROSSPOINT_VERSION).c_str()', ' + "v0.3.0-preview.2").c_str()'),
        ('tr(STR_CHECKING_UPDATE)', '"Checking Enve Pocket"'),
        ('options, 2, 1,', 'options, 2, 0,'),
        ('  // Default the selection to Update so the hardware Confirm button installs,\n  // matching the pre-popup layout (Back = cancel, Confirm = update).\n', '')])
    update('src/activities/boot_sleep/SleepActivity.cpp', [
        ('#include "images/Logo120.h"', '#include "pocket/Brand.h"'),
        ('''  const auto pageWidth = renderer.getScreenWidth();
  const auto pageHeight = renderer.getScreenHeight();

  renderer.clearScreen();
  renderer.drawImage(Logo120, (pageWidth - 120) / 2, (pageHeight - 120) / 2, 120, 120);
  renderer.drawCenteredText(UI_10_FONT_ID, pageHeight / 2 + 70, tr(STR_CROSSPOINT), true, EpdFontFamily::BOLD);
  renderer.drawCenteredText(SMALL_FONT_ID, pageHeight / 2 + 95, tr(STR_SLEEPING));''',
         '''  pocket::drawBrand(renderer);
  renderer.drawCenteredText(SMALL_FONT_ID, renderer.getScreenHeight() / 2 + 128, tr(STR_SLEEPING));''')])
    update('src/activities/reader/EpubReaderMenuActivity.cpp', [
        ('      title(title),', '      title("enve  /  " + title),')])
    update('src/activities/settings/SettingsActivity.h', [
        ('  const char* headerTitle() const override;', '  mutable std::string sectionHeading;\n  const char* headerTitle() const override;')])
    update('src/activities/settings/SettingsActivity.cpp', [
        ('  return I18N.get(SETTINGS_SECTION_TITLES[static_cast<size_t>(section)]);',
         '''  sectionHeading = std::string("enve  /  ") + I18N.get(SETTINGS_SECTION_TITLES[static_cast<size_t>(section)]);
  return sectionHeading.c_str();''')])
