"""Opt-in macOS test with the release Application identity; never installs a pkg."""
import os
from pathlib import Path
import plistlib
import select
import shutil
import signal
import subprocess
import tempfile

src = Path(__file__).resolve().parents[1]/'platform/macos'
identity = os.environ['APPLE_SIGN_APP_IDENTITY']


def run(*args):
    return subprocess.check_output(args, stderr=subprocess.STDOUT, text=True)


def make_app(root, version, signer=identity, identifier='org.skey.SKey'):
    app = root/'Applications/SKey.app'
    (app/'Contents/MacOS').mkdir(parents=True)
    shutil.copy(work/'probe', app/'Contents/MacOS/SKey')
    info = plistlib.loads((src/'Info.plist').read_bytes())
    info.update(CFBundleShortVersionString=version, CFBundleIdentifier=identifier)
    (app/'Contents/Info.plist').write_bytes(plistlib.dumps(info))
    run('codesign', '--force', '--options', 'runtime', '--sign', signer, app)
    return app


def package(name, **kwargs):
    root = work/name
    app = make_app(root, '0.6.1', **kwargs)
    if name == 'damaged':
        with (app/'Contents/MacOS/SKey').open('ab') as f:
            f.write(b'corruption')
    pkg = root.with_suffix('.pkg')
    run('pkgbuild', '--root', root, '--identifier', 'org.skey.desktop',
        '--version', '0.6.1', '--install-location', '/', pkg)
    return pkg


def requirement(app):
    return next(line for line in run('codesign', '-dr', '-', app).splitlines()
                if line.startswith('designated =>'))


def message(process):
    if not select.select([process.stdout], [], [], 25)[0]:
        raise TimeoutError(process.pid)
    return process.stdout.readline().decode().strip()


def check(mode, pkg, expected):
    current = make_app(work/mode, '0.6.0')
    old = current.stat().st_ino
    rule = requirement(current)
    if mode == 'readonly':
        current.parent.chmod(0o555)
    elif mode == 'readonly-bundle':
        current.chmod(0o555)
    # itemReplacementDirectory uses the per-user TemporaryItems folder,
    # independent of TMPDIR. Compare directory entries, not file contents.
    staging = Path(run('getconf', 'DARWIN_USER_TEMP_DIR').strip())/'TemporaryItems'
    before = set(staging.glob('NSIRD_SKey_*'))
    env = dict(os.environ, PROBE_MODE=mode)
    with subprocess.Popen([current/'Contents/MacOS/SKey', pkg], env=env,
                          stdout=subprocess.PIPE, bufsize=0) as process:
        try:
            if mode in ('success', 'rollback'):
                assert message(process) == 'replacing'
                assert message(process) == 'relaunching'
            if mode == 'rollback':
                assert message(process) == 'aborting 0.6.1'
            if expected == 'ready':
                assert message(process) == f'retired {process.pid}'
            result = message(process)
            print(mode, process.pid, '→', result, flush=True)
            if expected == 'ready':
                assert process.wait(timeout=5) == 0
                state, pid, version, rest = result.split(' ', 3)
                path, visible = rest.rsplit(' ', 1)
                assert state == 'ready' and version == '0.6.1'
                assert Path(path).samefile(current) and visible == '0'
                assert int(pid) != process.pid and current.stat().st_ino != old
                command = run('ps', '-p', pid, '-o', 'command=').strip()
                print(rule)
                assert Path(command.removesuffix(' --skey-relaunch')).samefile(current/'Contents/MacOS/SKey')
                os.kill(int(pid), signal.SIGTERM)
            else:
                assert result == expected and process.poll() is None
                assert current.stat().st_ino == old
            run('codesign', '--verify', '--strict', current)
            assert requirement(current) == rule
            assert list(current.parent.iterdir()) == [current]
            assert not set(staging.glob('NSIRD_SKey_*')) - before
        finally:
            current.parent.chmod(0o755)
            current.chmod(0o755)
            if process.poll() is None:
                process.terminate()


with tempfile.TemporaryDirectory() as directory:
    work = Path(directory).resolve()
    run('xcrun', 'swiftc', '-O', '-parse-as-library', '-swift-version', '5',
        src/'ReleaseTag.swift', src/'Updater.swift', src/'AppUpdate.swift', src/'UpdateWindow.swift',
        Path(__file__).with_name('AppUpdateProbe.swift'), '-o', work/'probe')
    good = package('good')
    check('success', good, 'ready')
    check('version', good, 'rejected')
    check('readonly', good, 'installer')
    check('readonly-bundle', good, 'installer')
    check('rollback', good, 'rollback')
    check('no-team', package('adhoc', signer='-'), 'rejected')
    check('identifier', package('different', identifier='org.skey.Other'), 'rejected')
    check('signature', package('damaged'), 'rejected')
