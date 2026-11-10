"""Build portable source archives and a Windows Relic Run runtime folder.

Does not commit, upload, or include unrelated untracked personal files.
Run with the bundled Python or another Python 3.10+ after building build-m4.
"""
import argparse
import hashlib
import json
import shutil
import subprocess
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
NEW = [
    'cmake/CopyRuntime.cmake', 'tools/package_milestone4.py',
    'games/raghav_game/RelicRunEvents.hpp', 'games/raghav_game/RelicRunNetwork.cpp',
    'games/raghav_game/RelicRunNetwork.hpp', 'games/raghav_game/RelicRunReplay.cpp',
    'games/raghav_game/RelicRunReplay.hpp', 'tests/RelicRunEventTests.cpp',
    'tests/RelicRunNetworkTests.cpp', 'tests/InputDeviceTests.cpp',
    'docs/milestone4/RELIC_RUN_INTEGRATION.md',
    'docs/milestone4/SHARED_ENGINE_NOTES.md',
    'docs/milestone4/VALIDATION.md',
]

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--build',default='build-m4')
    parser.add_argument('--output',default='dist/milestone4')
    args=parser.parse_args()
    output=(ROOT/args.output).resolve()
    if not output.is_relative_to(ROOT):
        raise SystemExit('Output must remain inside the project')
    output.mkdir(parents=True,exist_ok=True)
    tracked=subprocess.check_output(['git','ls-files','-z'],cwd=ROOT).decode().split('\0')
    files=sorted({p for p in tracked+NEW if p and (ROOT/p).is_file()
                  and not p.startswith(('docs/milestone3-private/','docs/milestone3-evidence/'))})
    for individual,name in [(False,'milestone4-team-source.zip'),(True,'milestone4-relic-run-source.zip')]:
        with zipfile.ZipFile(output/name,'w',zipfile.ZIP_DEFLATED) as archive:
            for p in files:
                if individual and (p.startswith('games/chandhra_game/') or Path(p).name.startswith('Vampire')):
                    continue
                archive.write(ROOT/p,p)
            archive.writestr('M4_BUILD.txt',
                'Configure with your SDL3/ZeroMQ toolchain.\n'
                'cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug'+
                (' -DENGINE_BUILD_CHANDHRA_GAME=OFF' if individual else '')+
                '\ncmake --build build\nctest --test-dir build --output-on-failure\n'
                'Offline: -DENGINE_WITH_NETWORKING=OFF\n'
                'Game: raghav_game. Multiplayer: raghav_server then raghav_multiplayer.\n'
                'Full instructions: docs/milestone4/RELIC_RUN_INTEGRATION.md\n')
    build=(ROOT/args.build).resolve()
    runtime=output/'relic-run-windows'
    runtime.mkdir(exist_ok=True)
    for name in ['raghav_game.exe','raghav_multiplayer.exe','raghav_server.exe']:
        shutil.copy2(build/name,runtime/name)
    for dll in build.glob('*.dll'): shutil.copy2(dll,runtime/dll.name)
    # Retain the toolchain's installed notices beside redistributed runtimes.
    cache=(build/'CMakeCache.txt').read_text(encoding='utf-8')
    compiler=next((line.split('=',1)[1] for line in cache.splitlines()
                   if line.startswith('CMAKE_CXX_COMPILER:FILEPATH=')),None)
    if compiler:
        licenses=Path(compiler).parent.parent/'share/licenses'
        for name in ['SDL3','gcc-libs','libiconv','libsodium','libwinpthread','winpthreads','zeromq','libzmq']:
            if (licenses/name).is_dir():
                shutil.copytree(licenses/name,runtime/'licenses'/name,dirs_exist_ok=True)
    (runtime/'README.txt').write_text(
        'Relic Run M4 for Windows x64\nOffline: open raghav_game.exe\n'
        'Network: run raghav_server.exe, then raghav_multiplayer.exe on each computer.\n'
        'Other computer: raghav_multiplayer.exe --host SERVER_IP\n'
        'A/D move, Space jump, R restart, P pause, O scale, 1/2/3 speed.\n'
        'F5 record, F6 end, F7 play, F8 pause/resume, F9 return.\n'
        'Cross the pit first; touch the blue relay on the far bank to open the shared bridge.\n'
        'Requires Windows x64 and an appropriate graphics driver. DLLs must stay beside the EXEs.\n',encoding='utf-8')
    with zipfile.ZipFile(output/'milestone4-relic-run-windows.zip','w',zipfile.ZIP_DEFLATED) as archive:
        for p in sorted(runtime.rglob('*')):
            if p.is_file(): archive.write(p,'relic-run-windows/'+p.relative_to(runtime).as_posix())
    manifest={p.name:hashlib.sha256(p.read_bytes()).hexdigest() for p in output.glob('*.zip')}
    (output/'sha256.json').write_text(json.dumps(manifest,indent=2)+'\n')
    print(json.dumps({'archives':list(manifest),'runtime':str(runtime)},indent=2))

if __name__=='__main__':main()
