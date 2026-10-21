"""Bounded SDL checks using four real client executables for each wire format."""
import argparse
import json
import os
from pathlib import Path
import re
import subprocess

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--build', type=Path, required=True)
parser.add_argument('--output', type=Path, required=True)
args = parser.parse_args()
args.build = args.build.resolve()
args.output = args.output.resolve()
args.output.mkdir(parents=True, exist_ok=True)
environment = dict(os.environ, SDL_VIDEODRIVER='dummy')
results = []
for codec in ['text', 'binary']:
    children = []
    server_log = (args.output / f'{codec}-server.log').open('w')
    try:
        server = subprocess.Popen([str(args.build / 'raghav_server.exe'), '--format', codec],
                                  stdout=server_log, stderr=subprocess.STDOUT, env=environment)
        children.append(server)
        clients = []
        for i in range(4):
            capture = args.output / f'{codec}-client-{i + 1}.bmp'
            client = subprocess.Popen([str(args.build / 'raghav_multiplayer.exe'), '--format', codec,
                                       '--frames', '480', '--capture', str(capture)],
                                      stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, env=environment)
            clients.append((client, capture))
            children.append(client)
        ids = set()
        for i, (client, capture) in enumerate(clients):
            output, error = client.communicate(timeout=60)
            (args.output / f'{codec}-client-{i + 1}.log').write_text(output + error)
            match = re.search(r'local_id=(\d+).*max_remote_players=(\d+)', output)
            if client.returncode or not match or int(match[1]) == 0 or int(match[2]) != 3 or not capture.exists():
                raise RuntimeError(f'{codec} client {i + 1} failed: {output} {error}')
            ids.add(int(match[1]))
        if len(ids) != 4:
            raise RuntimeError('Clients did not receive distinct identities')
        results.append(dict(format=codec, clients=4, distinct_ids=sorted(ids), status='passed'))
    finally:
        for child in children:
            if child.poll() is None:
                child.kill()
            child.wait()
        server_log.close()
for name, extra in [('left', []), ('right', ['--inspect-right'])]:
    capture = args.output / f'offline-{name}.bmp'
    subprocess.run([str(args.build / 'raghav_game.exe'), '--frames', '2', '--capture', str(capture)] + extra,
                   env=environment, check=True, timeout=30)
    results.append(dict(view=name, inspection_fixture=name == 'right', status='passed'))
(args.output / 'results.json').write_text(json.dumps(results, indent=2) + '\n')
print(json.dumps(results, indent=2))
