"""Create inspected source packages from an explicit allowlist; never include private notes."""
import argparse
import hashlib
import json
from pathlib import Path
import zipfile

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--output', type=Path, default=root / 'dist')
args = parser.parse_args()
args.output.mkdir(parents=True, exist_ok=True)
manifest = []
for kind in ['team', 'individual']:
    paths = [root / 'CMakeLists.txt', root / 'README.md']
    directories = ['engine', 'demo', 'tests', 'benchmarks', 'docs/milestone3-evidence/experiments',
                   'games' if kind == 'team' else 'games/raghav_game']
    for directory in directories:
        paths.extend(p for p in (root / directory).rglob('*') if p.is_file() and
                     p.suffix in ['.cpp', '.hpp', '.py', '.txt', '.md', '.png', '.svg', '.json', '.jsonl', '.csv', '.log'])
    archive = args.output / f'milestone3-{kind}-source.zip'
    with zipfile.ZipFile(archive, 'w', zipfile.ZIP_DEFLATED) as package:
        for path in sorted(set(paths)):
            relative = path.relative_to(root).as_posix()
            if '__pycache__' in path.parts or 'milestone3-private' in path.parts:
                raise RuntimeError(f'Private/generated path entered allowlist: {relative}')
            content = path.read_bytes()
            if kind == 'individual' and relative == 'CMakeLists.txt':
                cmake = content.decode()
                start = cmake.index('# Vampire Survivors (multiplayer):')
                end = cmake.index('if(BUILD_TESTING)', start)
                content = (cmake[:start] + cmake[end:]).encode()
            if kind == 'individual' and relative == 'README.md':
                content = b'''# Relic Run, Milestone 3 source package

Requires CMake 3.20+, C++17, SDL3, Threads, ZeroMQ, cppzmq and pkg-config.
In MSYS2 MinGW64 install mingw-w64-x86_64-{gcc,cmake,ninja,sdl3,zeromq,cppzmq,pkgconf}.

    cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
    cmake --build build
    ctest --test-dir build --output-on-failure

Run build/raghav_game.exe offline. For multiplayer, run build/raghav_server.exe
and four instances of build/raghav_multiplayer.exe. Pass --format binary to
both server and clients for binary mode. O changes scaling; P pauses; A/D move;
Space jumps; R restarts; F2 reveals hidden objects. Escape exits.

This package omits the teammate game and its SDL3_image dependency. The root
CMake file is adapted only to remove that game block. All engine/game/test
sources are unchanged. See benchmarks/README.md and
docs/milestone3-evidence/experiments/ for performance methodology and evidence.
Visible-window playtests and the student-authored paper remain separate tasks.
No individual paper or private journal is included.
'''
            package.writestr(relative, content)
        names = package.namelist()
        if any('milestone3-private' in n or n.endswith(('.exe', '.dll', '.bmp')) for n in names):
            raise RuntimeError('Disallowed archive member')
    with zipfile.ZipFile(archive) as package:
        if package.testzip() is not None:
            raise RuntimeError('Archive integrity check failed')
    manifest.append(dict(package=archive.name, files=len(names),
                         sha256=hashlib.sha256(archive.read_bytes()).hexdigest(), members=names))
(args.output / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
print(json.dumps([{k: v for k, v in row.items() if k != 'members'} for row in manifest], indent=2))
