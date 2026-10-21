"""Force one actual SDL client to vanish after four clients have joined."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import time

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--build', type=Path, required=True)
parser.add_argument('--output', type=Path, required=True)
args = parser.parse_args()
build, output = args.build.resolve(), args.output.resolve()
output.mkdir(parents=True, exist_ok=True)
environment = dict(os.environ, SDL_VIDEODRIVER='dummy')
children = []
server_path = output / 'server.log'
with server_path.open('w') as log:
    try:
        server = subprocess.Popen([str(build / 'raghav_server.exe'), '--format', 'binary'],
                                  stdout=log, stderr=subprocess.STDOUT, env=environment)
        children.append(server)
        clients = []
        for _ in range(4):
            client = subprocess.Popen([str(build / 'raghav_multiplayer.exe'), '--format', 'binary', '--frames', '1800'],
                                      stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, env=environment)
            children.append(client)
            clients.append(client)
        deadline = time.monotonic() + 10
        while '(4 connected)' not in server_path.read_text():
            if time.monotonic() > deadline or server.poll() is not None:
                raise RuntimeError('Four-client readiness failed')
            time.sleep(0.02)
        # Let the newest joined endpoint publish; final peer assertions verify this happened.
        time.sleep(0.5)
        clients[3].kill()
        clients[3].wait()
        for i, client in enumerate(clients[:3]):
            stdout, stderr = client.communicate(timeout=45)
            (output / f'survivor-{i + 1}.log').write_text(stdout + stderr)
            if client.returncode or 'max_remote_players=3' not in stdout:
                raise RuntimeError(f'Survivor failed: {stdout} {stderr}')
        log.flush()
        if 'timed out (3 connected)' not in server_path.read_text():
            raise RuntimeError('Server did not expire the vanished endpoint')
        result = dict(format='binary', clients=4, terminated_clients=1, survivors=3, timeout_ms=3000, status='passed')
        (output / 'results.json').write_text(json.dumps(result, indent=2) + '\n')
        print(json.dumps(result))
    finally:
        for child in children:
            if child.poll() is None:
                child.kill()
            child.wait()
