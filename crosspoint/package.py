"""Package the two install options after a release build."""
import hashlib
import json
from pathlib import Path
import subprocess
import sys
from zipfile import ZipFile, ZIP_DEFLATED

from stage import BUILD, HERE, OUTPUT, ROOT

env = 'sticky-gh_release'
images = BUILD / '.pio/build' / env
dest = OUTPUT / 'release'
dest.mkdir(exist_ok=True)
source = subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=HERE, text=True).strip()
sdk = subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=ROOT / 'dessen', text=True).strip()
tag = 'https://github.com/opisaac9001/Enve-Pocket/tree/' + source
notices = OUTPUT / 'LICENSE'
subprocess.run([sys.executable, 'scripts/build_release_license.py', '--env', env, '--output', notices],
               cwd=ROOT, check=True)
license_text = (f'Enve Pocket source and build scripts\n{tag}/crosspoint\n'
                f'Dessen SDK and runtime\nhttps://github.com/Free-Ink/dessen/tree/{sdk}\n\n'
                + notices.read_text())
factory = (images / 'firmware.factory.bin').read_bytes()
app = (images / 'firmware.bin').read_bytes()
if (factory[:1] != b'\xe9' or app[:1] != b'\xe9' or len(app) > 0x640000 or
        factory[0x10000:] != app or factory[0x8000:0x8c00] != (images / 'partitions.bin').read_bytes() or
        b'Enve Pocket' not in app or any(s in factory for s in
        (b'SCREENSHOT_START:', b'TAP_OK', b'/Users/', b'/Volumes/', b'CMD:WIFI:'))):
    raise SystemExit('Expected a matched, non-diagnostic Sticky build')

firmware = dest / 'Enve-Pocket-Sticky.zip'
plugins = dest / 'Enve-Pocket-Dessen.zip'
with ZipFile(firmware, 'w', ZIP_DEFLATED) as out:
    out.writestr('Enve-Pocket-Sticky.factory.bin', factory)
    out.writestr('Enve-Pocket-Sticky.update.bin', app)
    out.writestr('LICENSE.txt', license_text)
    out.write(HERE / 'README.md', 'INSTALL.md')

with ZipFile(plugins, 'w', ZIP_DEFLATED) as out:
    for folder in sorted((HERE / 'apps').iterdir()):
        path = Path('plugins') / ('enve-' + folder.name)
        image = (OUTPUT / path / 'app.bin').read_bytes()
        manifest = (OUTPUT / path / 'manifest.json').read_bytes()
        if not image.startswith(b'DSN1') or image not in app or not json.loads(manifest)['version']:
            raise SystemExit(f'Build both packages together. Check {folder.name}.')
        out.writestr(str(path / 'app.bin'), image)
        out.writestr(str(path / 'manifest.json'), manifest)
    out.write(HERE / 'README.md', 'INSTALL.md')
    out.writestr('SOURCES.txt', license_text.split('CrossPoint Reader firmware licenses')[0])

update = dest / 'Enve-Pocket-Sticky.update.bin'
update.write_bytes(app)
with (dest / 'SHA256SUMS').open('w') as sums:
    print(hashlib.sha256(app).hexdigest(), update.name, sep='  ', file=sums)
    for path in (firmware, plugins):
        with ZipFile(path) as z:
            if z.testzip() is not None:
                raise SystemExit(f'Bad archive {path}')
        print(hashlib.sha256(path.read_bytes()).hexdigest(), path.name, sep='  ', file=sums)
print(dest)
