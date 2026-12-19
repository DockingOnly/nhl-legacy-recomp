"""Tests nhllegacy-import on STFS packages built from a copy of this PC's saves.

  python scripts/save-import-test.py [--saves <user root>] [--importer <exe>] [--work <folder>]

The saves folder (default %APPDATA%/NHLLegacyRecomp) is only read: its saves are copied into the
work folder (default out/save-import-test, emptied first). Everything is done on the copies:
  - PROFILE, BUILDYOURAI, HOCKEYCARD and two mode saves are renamed as a console would have named
    them and packed (scripts/stfs-pack.py) in different layouts: one or two hash-table copies,
    fragmented chains, the live table copy flipped, a renamed package file;
  - the packages go into a USB-style Content folder, with a gamer profile holding achievements,
    another game's package and a stray file;
  - they're imported into a copy of the saves folder, and every file is compared: imported saves
    equal the originals, replaced ones sit unchanged in the backup, the rest are untouched;
  - then the refusals: a damaged package, another game's package, two console profiles, a source
    inside the save folder; and an emulator's extracted content folder as the source.
Exits 1 if any check fails.
"""

import argparse
import hashlib
import os
import shutil
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
XUID = 'B13EBABEBABEBABE'
TITLE = '454109EC'
CONSOLE_PROFILE = 'E0000A1B2C3D4E5F'
OTHER_PROFILE = 'E0000F0F0F0F0F0F'

failures = []


def check(ok, what):
    print(('  ok    ' if ok else '  FAIL  ') + what)
    if not ok:
        failures.append(what)


def digest(path):
    with open(path, 'rb') as f:
        return hashlib.sha1(f.read()).hexdigest()


def snapshot(root):
    out = {}
    for base, _, files in os.walk(root):
        for name in files:
            full = os.path.join(base, name)
            out[os.path.relpath(full, root).replace('\\', '/')] = digest(full)
    return out


def saves_dir(root):
    return os.path.join(root, XUID, TITLE, '00000001')


def newest(names, kind):
    found = sorted(n for n in names if n.split(' ')[0] == kind)
    return found[-1] if found else None


def pack(folder, out, *flags):
    subprocess.run([sys.executable, os.path.join(HERE, 'stfs-pack.py'), 'pack', folder, out, *flags],
                   check=True, stdout=subprocess.DEVNULL)


def run(importer, *args):
    p = subprocess.run([importer, *args], capture_output=True, text=True, encoding='utf-8',
                       stdin=subprocess.DEVNULL)
    return p.returncode, p.stdout + p.stderr


def read_header(path):
    with open(path, 'rb') as f:
        h = f.read()
    display = h[8:0x108].decode('utf-16-be').split('\0')[0]
    name = h[0x108:0x132].split(b'\0')[0].decode('ascii')
    xuid, title = struct.unpack('>QI', h[0x138:0x144])
    return len(h), struct.unpack('>II', h[:8]), display, name, f'{xuid:016X}', f'{title:08X}'


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--saves', default=os.path.join(os.environ.get('APPDATA', ''), 'NHLLegacyRecomp'))
    parser.add_argument('--importer', default=os.path.join(REPO, 'out', 'build', 'win-amd64', 'RelWithDebInfo',
                                                           'nhllegacy-import.exe'))
    parser.add_argument('--work', default=os.path.join(REPO, 'out', 'save-import-test'))
    args = parser.parse_args()
    work = os.path.abspath(args.work)
    if os.path.exists(work):
        shutil.rmtree(work)
    os.makedirs(work)

    # 1. A copy of the saves folder: the source of the save files, and the import's target.
    live = os.path.join(work, 'user')
    shutil.copytree(os.path.join(args.saves, XUID), os.path.join(live, XUID))
    if os.path.isdir(os.path.join(args.saves, 'achievements')):
        shutil.copytree(os.path.join(args.saves, 'achievements'), os.path.join(live, 'achievements'))
    names = os.listdir(saves_dir(live))
    picks = {kind: newest(names, kind) for kind in ('PROFILE', 'BUILDYOURAI', 'HOCKEYCARD', 'DYNASTY', 'SEASON')}
    missing = [k for k, v in picks.items() if v is None]
    if missing:
        sys.exit(f'the saves folder has no {", ".join(missing)} save to test with')
    print('Test saves (copied from {}):'.format(args.saves))
    for kind, name in picks.items():
        print(f'  {name}')

    # 2. Console-style saves: the same bytes under a 2013 name.
    console = os.path.join(work, 'console')
    renamed = {}
    for i, (kind, name) in enumerate(picks.items()):
        new = f'{kind} 201311051200{i:02d}'
        renamed[kind] = new
        os.makedirs(os.path.join(console, new))
        shutil.copyfile(os.path.join(saves_dir(live), name, name), os.path.join(console, new, new))
    # A save with a subfolder and an empty file, for the reader's directory handling.
    extra = 'TOURNAMENT 20131105120500'
    os.makedirs(os.path.join(console, extra, 'extra'))
    with open(os.path.join(console, extra, extra), 'wb') as f:
        f.write(os.urandom(9000))
    open(os.path.join(console, extra, 'empty.bin'), 'wb').close()
    with open(os.path.join(console, extra, 'extra', 'notes.bin'), 'wb') as f:
        f.write(os.urandom(70000))

    # 3. A USB drive's Content folder.
    usb = os.path.join(work, 'usb', 'Content')
    pkg_dir = os.path.join(usb, CONSOLE_PROFILE, TITLE, '00000001')
    os.makedirs(pkg_dir)
    layouts = {
        'PROFILE': ['--fragment', '--flip-active', '--seed', '3'],
        'HOCKEYCARD': ['--flip-active', '--seed', '4'],
        'BUILDYOURAI': ['--read-only', '--fragment'],
        'DYNASTY': [],
        'SEASON': ['--read-only'],
    }
    for kind, flags in layouts.items():
        out = os.path.join(pkg_dir, renamed[kind] if kind != 'SEASON' else 'season copy.con')
        pack(os.path.join(console, renamed[kind]), out, '--display-name', f'{kind.title()} from the 360', *flags)
    pack(os.path.join(console, extra), os.path.join(pkg_dir, extra), '--fragment', '--flip-active')
    # The gamer profile, with three earned achievements (one already earned here) and one locked.
    gpd_folder = os.path.join(work, 'gpd')
    os.makedirs(gpd_folder)
    toml = os.path.join(live, 'achievements', f'{TITLE}.toml')
    existing = {}
    if os.path.exists(toml):
        current = None
        for line in open(toml, encoding='utf-8'):
            line = line.strip()
            if line.startswith('[unlocked.'):
                current = int(line[10:-1])
            elif current and line.startswith('filetime'):
                existing[current] = int(line.split('=')[1])
    already = next(iter(existing), 243)
    unlocks = {already: 130300000000000000, 9001: 130310000000000000, 9002: 130320000000000000}
    subprocess.run([sys.executable, os.path.join(HERE, 'stfs-pack.py'), 'gpd',
                    os.path.join(gpd_folder, f'{TITLE}.gpd'), '--unlocked',
                    *[f'{k}:{v}' for k, v in unlocks.items()], '--locked', '9003'],
                   check=True, stdout=subprocess.DEVNULL)
    with open(os.path.join(gpd_folder, 'Account'), 'wb') as f:
        f.write(os.urandom(404))
    profile_dir = os.path.join(usb, CONSOLE_PROFILE, 'FFFE07D1', '00010000')
    os.makedirs(profile_dir)
    pack(gpd_folder, os.path.join(profile_dir, CONSOLE_PROFILE), '--content-type', '10000',
         '--title-id', 'FFFE07D1', '--profile-id', CONSOLE_PROFILE)
    other_dir = os.path.join(usb, CONSOLE_PROFILE, '4D5307E6', '00000001')
    os.makedirs(other_dir)
    pack(os.path.join(console, renamed['DYNASTY']), os.path.join(other_dir, 'OTHERGAME'), '--title-id', '4D5307E6')
    with open(os.path.join(usb, 'readme.txt'), 'w') as f:
        f.write('not a package\n')

    before = snapshot(live)

    print('\nDry run')
    code, out = run(args.importer, os.path.join(work, 'usb'), '--user-root', live, '--dry-run')
    check(code == 0, f'exit code 0 (got {code})')
    check(snapshot(live) == before, 'nothing changed')
    check('Would import' in out, 'it says what it would import')

    print('\nImport the USB folder into the copy')
    code, out = run(args.importer, os.path.join(work, 'usb'), '--user-root', live)
    with open(os.path.join(work, 'import.log'), 'w', encoding='utf-8') as f:
        f.write(out)
    check(code == 0, f'exit code 0 (got {code})')
    check('6 saves imported, 1 skipped, 0 failed. 2 achievements added.' in out,
          'report: 6 imported, 1 skipped (the other game), 2 achievements')
    check('holds \'SEASON 20131105120004\'' in out, 'the renamed package goes in under the name inside it')
    after = snapshot(live)
    imported = {renamed[k] for k in renamed} | {extra}
    for save in sorted(imported):
        src = os.path.join(console, save)
        for base, _, files in os.walk(src):
            for name in files:
                rel = os.path.relpath(os.path.join(base, name), src).replace('\\', '/')
                key = f'{XUID}/{TITLE}/00000001/{save}/{rel}'
                check(after.get(key) == digest(os.path.join(base, name)), f'{save}/{rel} equals the original')
        size, (device, ctype), display, hname, xuid, title = read_header(
            os.path.join(live, XUID, TITLE, 'Headers', '00000001', save + '.header'))
        kind = save.split(' ')[0]
        want_display = f'{kind.title()} from the 360' if kind in layouts else save
        check((size, device, ctype, hname, xuid, title) == (0x148, 1, 1, save, XUID, TITLE)
              and display == want_display, f'{save}.header: name, profile, title, "{display}"')
    backup_root = None
    for line in out.splitlines():
        if line.startswith('Replaced saves are in '):
            backup_root = line[len('Replaced saves are in '):].strip()
    check(backup_root is not None and os.path.isdir(backup_root), 'a backup folder')
    backup = snapshot(backup_root) if backup_root else {}
    for path, sha in before.items():
        parts = path.split('/')
        save = None
        if len(parts) > 4 and parts[2] == 'Headers':
            save = parts[4][:-len('.header')]
        elif len(parts) > 3 and parts[2] == '00000001':
            save = parts[3]
        kind = save.split(' ')[0] if save else None
        if kind in ('PROFILE', 'BUILDYOURAI', 'HOCKEYCARD'):
            check(path not in after and backup.get(path) == sha, f'{path} moved to the backup unchanged')
        elif not path.startswith('achievements/'):
            if after.get(path) != sha:
                check(False, f'{path} untouched')
    changed = [p for p, s in after.items()
               if not any(f'/{x}' in p for x in imported) and not p.startswith(('achievements/', 'save-backups/'))
               and before.get(p) != s]
    check(not changed, 'every other save untouched' + (f' (changed: {changed[:5]})' if changed else ''))
    kinds = [n.split(' ')[0] for n in os.listdir(saves_dir(live))]
    check(all(kinds.count(k) == 1 for k in ('PROFILE', 'BUILDYOURAI', 'HOCKEYCARD')),
          'one PROFILE, BUILDYOURAI and HOCKEYCARD left: the imported ones')
    check(not os.path.exists(os.path.join(live, 'save-import-staging')), 'no staging folder left')
    merged = {}
    current = None
    for line in open(toml, encoding='utf-8'):
        line = line.strip()
        if line.startswith('[unlocked.'):
            current = int(line[10:-1])
        elif current and line.startswith('filetime'):
            merged[current] = int(line.split('=')[1])
    want = dict(existing)
    for k, v in unlocks.items():
        want.setdefault(k, v)
    check(merged == want, f'achievements: {len(existing)} kept with their times, 9001 and 9002 added, 9003 (locked) not')
    check(f'achievements/{TITLE}.toml' in backup or not existing, 'the old achievement file is in the backup')

    print('\nImport the same folder again')
    code, out = run(args.importer, os.path.join(work, 'usb'), '--user-root', live)
    check(code == 0 and '6 saves imported' in out and 'achievements added' not in out,
          'imports again, replacing its own saves; no achievements to add')
    kinds = [n.split(' ')[0] for n in os.listdir(saves_dir(live))]
    check(kinds.count('PROFILE') == 1, 'still one PROFILE')

    print('\nRefusals')
    scratch = os.path.join(work, 'scratch')
    bad = os.path.join(work, 'bad', renamed['PROFILE'])
    os.makedirs(os.path.dirname(bad))
    shutil.copyfile(os.path.join(pkg_dir, renamed['PROFILE']), bad)
    with open(bad, 'r+b') as f:
        f.seek(0xA000 + 40 * 0x1000 + 123)  # inside a data block
        b = f.read(1)
        f.seek(-1, 1)
        f.write(bytes([b[0] ^ 0xFF]))
    code, out = run(args.importer, bad, '--user-root', scratch)
    check(code == 1 and "doesn't match its hash" in out, 'a damaged package is refused')
    check(not os.path.exists(saves_dir(scratch)), '... and nothing is written')
    code, out = run(args.importer, bad, '--user-root', scratch, '--no-verify')
    check(code == 0, '--no-verify imports it anyway')
    shutil.rmtree(scratch)

    code, out = run(args.importer, os.path.join(other_dir, 'OTHERGAME'), '--user-root', scratch)
    check(code == 3 and 'another game' in out, "another game's package is skipped")

    two = os.path.join(work, 'two-profiles', 'Content')
    for profile, kind in ((CONSOLE_PROFILE, 'DYNASTY'), (OTHER_PROFILE, 'SEASON')):
        d = os.path.join(two, profile, TITLE, '00000001')
        os.makedirs(d)
        pack(os.path.join(console, renamed[kind]), os.path.join(d, renamed[kind]), '--profile-id', profile)
    code, out = run(args.importer, two, '--user-root', scratch)
    check(code == 2 and f'--profile {OTHER_PROFILE}' in out, 'two console profiles: asks which')
    code, out = run(args.importer, two, '--user-root', scratch, '--profile', OTHER_PROFILE)
    got = os.listdir(saves_dir(scratch)) if os.path.isdir(saves_dir(scratch)) else []
    check(code == 0 and got == [renamed['SEASON']], '--profile imports only that profile\'s saves')
    shutil.rmtree(scratch)

    code, out = run(args.importer, saves_dir(live), '--user-root', live)
    check(code == 1 and 'inside the game' in out, 'a source inside the save folder is refused')

    print('\nAn emulator\'s extracted content folder')
    xenia = os.path.join(work, 'xenia', 'content', CONSOLE_PROFILE, TITLE, '00000001')
    shutil.copytree(os.path.join(console, renamed['DYNASTY']), os.path.join(xenia, renamed['DYNASTY']))
    code, out = run(args.importer, os.path.join(work, 'xenia'), '--user-root', scratch)
    target = os.path.join(saves_dir(scratch), renamed['DYNASTY'], renamed['DYNASTY'])
    check(code == 0 and os.path.exists(target) and
          digest(target) == digest(os.path.join(console, renamed['DYNASTY'], renamed['DYNASTY'])),
          'an extracted save folder is imported as it is')

    print()
    if failures:
        print(f'{len(failures)} checks failed.')
        return 1
    print('All checks passed.')
    return 0


if __name__ == '__main__':
    sys.exit(main())
