"""Packaging must target the same classes, versions and products as the hosts."""
import json
from pathlib import Path
import plistlib
import re
import subprocess
import sys
import tempfile
import uuid
import xml.etree.ElementTree as ET

root = Path(__file__).resolve().parents[1]
def source(name):
    return (root/name).read_text(encoding='utf-8')

def require(value, text):
    if value not in text:
        raise ValueError(f'missing {value!r}')

version = re.search(r'project\(SKey VERSION ([\d.]+)', source('CMakeLists.txt'))[1]


def check_agent(plist):
    info = plistlib.loads(plist.read_bytes())
    require(version, [info['CFBundleShortVersionString']])
    if (info['CFBundleIdentifier'] != 'org.skey.SKey' or info['LSUIElement'] is not True
            or info['CFBundleExecutable'] != 'SKey'):
        raise ValueError('Expected the SKey menu-bar agent')
    return info


def check_package(package):
    require(f'SKey-{version}-macOS-universal.pkg', [package.name])
    with tempfile.TemporaryDirectory() as directory:
        expanded = Path(directory)/'expanded'
        subprocess.run(['pkgutil', '--expand-full', package, expanded], check=True)
        metadata = ET.parse(expanded/'PackageInfo').getroot()
        if metadata.get('install-location') != '/' or metadata.get('version') != version:
            raise ValueError('Wrong package destination or version')
        scripts = [(node.tag, node.get('file')) for node in metadata.findall('scripts/*')]
        scripts_dir = expanded/'Scripts'
        script = scripts_dir/'postinstall'
        if (scripts != [('postinstall', './postinstall')] or list(scripts_dir.iterdir()) != [script]
                or script.is_symlink() or script.stat().st_mode & 0o777 != 0o755
                or script.read_bytes() != (root/'packaging/macos/postinstall').read_bytes()):
            raise ValueError('Expected only the reviewed ownership postinstall')
        subprocess.run(['/bin/sh', '-n', script], check=True)

        payload = expanded/'Payload'
        app = payload/'Applications/SKey.app'
        for path in payload.rglob('*'):
            if path in (app.parent, app):
                continue
            if app not in path.parents or path.suffix == '.app':
                raise ValueError(f'Unexpected package member: {path.relative_to(payload)}')
        info = check_agent(app/'Contents/Info.plist')
        resources = app/'Contents/Resources'
        catalog = json.loads(subprocess.check_output(
            ['xcrun', 'assetutil', '--info', resources/'Assets.car']))
        if not any(asset.get('AssetType') == 'IconImageStack' and
                   asset.get('Name') == info['CFBundleIconName'] for asset in catalog):
            raise ValueError('Missing macOS app icon in the packaged catalog')

        # Decode the actual legacy file, including the smallest and Retina sizes.
        icns = (resources/info['CFBundleIconFile']).with_suffix('.icns')
        frames = Path(directory)/'app.iconset'
        subprocess.run(['iconutil', '-c', 'iconset', icns, '-o', frames], check=True)
        for size in (16, 32, 128, 256, 512):
            for scale in ('', '@2x'):
                if not (frames/f'icon_{size}x{size}{scale}.png').is_file():
                    raise ValueError(f'Missing legacy icon size {size}{scale}')
        for arch in ('arm64', 'x86_64'):
            subprocess.run(['xcrun', 'lipo', app/'Contents/MacOS/SKey',
                            '-verify_arch', arch], check=True)
        subprocess.run(['codesign', '--verify', '--strict', app], check=True)


# CTest runs before packaging on every OS. Both macOS workflows then check
# the final installer itself, independently of how the staging tree was built.
mac = root/'platform/macos'
check_agent(mac/'Info.plist')
if (mac/'Settings.plist').exists():
    raise ValueError('Settings must be part of SKey.app')
if len(sys.argv) > 1:
    package, = sys.argv[1:]
    check_package(Path(package))

require(f'current_version{{{version.replace(".",",")}}}', source('platform/windows/formats.hpp'))
service = next(line for line in source('platform/windows/host.hpp').splitlines() if 'CLSID service_id' in line)
d1,d2,d3,*tail = [int(x,16) for x in re.findall('0x[0-9a-fA-F]+',service)]
guid = uuid.UUID(bytes=d1.to_bytes(4,'big')+d2.to_bytes(2,'big')+d3.to_bytes(2,'big')+bytes(tail))
nsis = source('packaging/windows.nsi')
require('{'+str(guid)+'}', nsis.lower())
init = nsis.split('Function .onInit', 1)[1].split('FunctionEnd', 1)[0]
require('SetSilent silent', init)
require(r'File /oname=SetupUI.exe "${BIN}\SKey.exe"', init)
require(r'"$PLUGINSDIR\SetupUI.exe" --install=$host', init)
install = nsis.split('Section "Install"', 1)[1].split('SectionEnd', 1)[0]
commands = [line.strip() for line in install.splitlines() if line.strip() and not line.lstrip().startswith(';')]
launch = r"""Exec '"$WINDIR\explorer.exe" "$INSTDIR\SKey.exe"'"""
if nsis.count(launch) != 1:
    raise ValueError('Expected one desktop launch after installation')
before, failure = install.split('IfErrors metadataError launch')
require(r'regsvr32.exe" /s "$INSTDIR\skey_tsf.dll"', before)
require('CreateShortcut', before)
require('WriteRegStr HKLM "${ARP}" "UninstallString"', before)
require('metadataError:', failure)
if commands[-5:] != ['launch:', '!insertmacro OpenSKey', 'done:', '${EnableX64FSRedirection}', 'Call finishSplash']:
    raise ValueError('Expected Explorer to launch SKey just before the splash closes')
print(f'Version {version} and TSF class {guid} match packaging')
