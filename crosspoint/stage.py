"""Assemble a private build tree from pinned upstream sources and Pocket."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
from integrate import integrate

HERE = Path(__file__).resolve().parent
ROOT = Path(os.environ.get("POCKET_CROSSPOINT", "~/.cache/enve-pocket/crosspoint")).expanduser().resolve()
BUILD = ROOT.parent / "enve-sticky"
PIN = "82bb8a3cb7d0d711afc2a3d360c9c61e00d95171"
OUTPUT = HERE / "build"


def write(path, content):
    if not path.is_file() or path.read_text() != content:
        path.write_text(content)


def update(file, changes):
    text = (ROOT / file).read_text()
    for match, replacement in changes:
        if text.count(match) != 1:
            raise SystemExit(f"Unexpected upstream source in {file} near {match!r}")
        text = text.replace(match, replacement)
    write(BUILD / file, text)


def apps():
    assets = ['#pragma once', '#include <stdint.h>']
    entries = []
    for i, source in enumerate(sorted((HERE / 'apps').iterdir())):
        name = 'enve-' + source.name
        folder = OUTPUT / 'plugins' / name
        image = (folder / 'app.bin').read_bytes()
        if image[:4] != b'DSN1':
            raise SystemExit(f'Invalid Dessen image in {folder}')
        manifest = json.dumps(json.loads((folder / 'manifest.json').read_text()), separators=(',', ':'))
        assets.append(f'static const uint8_t app{i}[] = {{{",".join(map(str, image))}}};')
        entries.append(f'{{"{name}",app{i},sizeof app{i},{json.dumps(manifest)}}}')
    story = (OUTPUT / 'sample.epub').read_bytes()
    assets.append('static const uint8_t sampleBook[] = {' + ','.join(map(str, story)) + '};')
    assets.append('struct App { const char *name; const uint8_t *image; unsigned length; const char *manifest; };')
    assets.append('static const App bundle[] = {' + ',\n'.join(entries) + '};')
    return '\n'.join(assets) + '\n'


def page():
    html = (HERE.parent / 'firmware/main/setup.html').read_text()
    tools = (HERE / 'companion.html').read_text()
    return html.replace('<main>', '<main>\n' + tools, 1)


def stage(diagnostic):
    if subprocess.check_output(['git', '-C', ROOT, 'rev-parse', 'HEAD'], text=True).strip() != PIN:
        raise SystemExit("Run prepare.sh with a dedicated CrossPoint cache first.")
    if subprocess.check_output(['git', '-C', ROOT, 'status', '--porcelain', '--untracked-files=no']):
        raise SystemExit('Expected clean upstream sources and pinned submodules.')
    marker = BUILD / '.enve-source'
    if BUILD.exists() and (not marker.exists() or marker.read_text() != PIN):
        raise SystemExit(f"Use a fresh build location. {BUILD} already exists.")
    if not BUILD.exists():
        shutil.copytree(ROOT, BUILD, ignore=shutil.ignore_patterns('.git', '.pio', '.cache', '.dummy', 'build',
                                                                   'platformio.local.ini', '__pycache__'))
        marker.write_text(PIN)
    target = BUILD / 'src/pocket'
    target.mkdir(exist_ok=True)
    for f in list((HERE / 'native').glob('*')) + [HERE.parent / 'firmware/main' / name for name in
                                                ('network.cpp', 'network.hpp', 'sync.cpp', 'sync.hpp')]:
        write(target / f.name, f.read_text())
    boot = (HERE / 'BootActivity.cpp').read_text()
    if diagnostic:
        boot = boot.replace('    renderer.displayBuffer();', '    renderer.displayBuffer();\n    delay(3500);')
    write(BUILD / 'src/activities/boot_sleep/BootActivity.cpp', boot)
    mark = (OUTPUT / 'mark.raw').read_bytes()
    write(target / 'PocketMark.h', 'static const uint8_t mark[5000] = {' + ','.join(map(str, mark)) + '};\n')
    write(target / 'PocketApps.h', apps())
    write(target / 'PocketPage.h', 'static const char phonePage[] = R"Enve(' + page() + ')Enve";\n')
    # A fully charged Sticky can report USB absent even during a post-flash reset.
    update('lib/hal/HalGPIO.cpp', [
        ('  const bool usbConnected = isUsbConnected();',
         '''  if (BoardConfig::isSticky() && resetReason == ESP_RST_POWERON && !isPowerButtonPhysicallyPressed())
    return WakeupReason::AfterFlash;
  const bool usbConnected = isUsbConnected();''')])
    update('src/main.cpp', [('#include <Arduino.h>', '#include <Arduino.h>\nnamespace pocket { void installApps(); }'),
                            ('    FREEINK_DEVICE_METALIO_EINK4 || FREEINK_DEVICE_PICCO || FREEINK_DEVICE_WS397 || FREEINK_DEVICE_PAPERS3',
                             '    FREEINK_DEVICE_STICKY || FREEINK_DEVICE_METALIO_EINK4 || FREEINK_DEVICE_PICCO || FREEINK_DEVICE_WS397 || FREEINK_DEVICE_PAPERS3'),
                            ('  RECENT_BOOKS.loadFromFile();', '  RECENT_BOOKS.loadFromFile();\n  pocket::installApps();')])
    main = BUILD / 'src/main.cpp'
    before, commands = main.read_text().split('  // Handle incoming serial commands,', 1)
    if diagnostic:
        before = before.replace('  Serial.begin(115200);', '  Serial.begin(115200);\n  Serial0.begin(115200);')
        write(main, before + commands.replace('logSerial.', 'Serial0.'))
    else:
        write(main, before + commands[commands.index('  // Debug hook: poll WiFi'):])
    integrate(ROOT, BUILD, HERE, write, update)
    update('src/activities/plugins/DessenAppActivity.cpp', [
        ('#include "DessenAppActivity.h"', '#include "DessenAppActivity.h"\n#include "pocket/PocketActivity.h"'),
        ('#include <esp_random.h>', '#include <esp_random.h>\n#include <esp_rom_sys.h>'),
        ('void DessenAppActivity::showFrame() {\n  renderer.displayBuffer();',
         '''void DessenAppActivity::showFrame() {
  renderer.displayBuffer();
  static bool announced = false;
  if (!announced && appPath == "/plugins/enve-hearth/app.bin") {
    esp_rom_printf("Enve Pocket Hearth ready\\n");
    announced = true;
  }'''),
        ('            if (!activityManager.goToLibrary()) leaveApp();',
         '''            if (appPath == "/plugins/enve-hearth/app.bin" && Storage.exists("/plugins/enve-library/app.bin"))
              activityManager.replaceActivity(std::make_unique<DessenAppActivity>(renderer, mappedInput, "/plugins/enve-library/app.bin"));
            else if (!activityManager.goToLibrary()) leaveApp();'''),
        ('            activityManager.goToFileTransfer();', '''            if (appPath == "/plugins/enve-hearth/app.bin")
              activityManager.replaceActivity(std::make_unique<pocket::PocketActivity>(renderer, mappedInput));
            else
              activityManager.goToFileTransfer();''')])
    update('partitions.csv', [('spiffs,   data, spiffs,  0xc90000,0x360000,',
                               'pocket,   data, nvs,     0xc90000,0x80000,\nspiffs,   data, spiffs,  0xd10000,0x2e0000,')])
    base = (ROOT / 'platformio.ini').read_text()
    start = base.index('[env:sticky-gh_release]')
    end = base.index('[env:sticky-gh_release_rc]')
    config = base[start:end].replace('extends = base, firmware_tuned', 'extends = base')
    config = config.replace('${crosspoint.version}', '${crosspoint.version}+enve.2')
    config = config.replace('  -DFREEINK_DEVICE_STICKY=1', '  -DFREEINK_DEVICE_STICKY=1\n  -DENVE_CROSSPOINT=1')
    if diagnostic:
        config = config.rstrip() + '\n  -DCROSSPOINT_SERIAL_TEST_HOOKS=1\n\n'
    else:
        config = config.replace('-DENABLE_SERIAL_LOG', '-UENABLE_SERIAL_LOG')
        core = Path(os.environ.get('PLATFORMIO_CORE_DIR', '~/.platformio')).expanduser().resolve()
        config = config.rstrip() + f'\n  -ffile-prefix-map={core}=pio\n  -ffile-prefix-map={BUILD}=sticky\n\n'
    write(BUILD / 'platformio.ini', base[:start] + config + base[end:])
    print(BUILD)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--diagnostic', action='store_true')
    stage(parser.parse_args().diagnostic)
