"""Run isolated localhost worker processes and retain all trial evidence."""
import argparse
import csv
import hashlib
import json
import os
from pathlib import Path
import platform
import statistics
import subprocess
import sys


def trial(executable, codec, clients, static, moving, iterations):
    command = [str(executable), '--format', codec, '--clients', str(clients),
               '--static', str(static), '--moving', str(moving), '--iterations', str(iterations)]
    processes = []
    try:
        server = subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        processes.append(server)
        workers = []
        for index in range(clients):
            worker = subprocess.Popen([str(executable), '--client', '--clients', str(clients), '--index', str(index)],
                                      stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
            workers.append(worker)
            processes.append(worker)
        output, error = server.communicate(timeout=120)
        if server.returncode:
            raise RuntimeError(f'server exited {server.returncode}: {error}')
        for worker in workers:
            _, error = worker.communicate(timeout=15)
            if worker.returncode:
                raise RuntimeError(f'worker exited {worker.returncode}: {error}')
        return json.loads(output)
    finally:
        for process in processes:
            if process.poll() is None:
                process.kill()
            process.wait()


def source_identity(root):
    digest = hashlib.sha256()
    files = [root / 'CMakeLists.txt']
    for directory in ['engine', 'games', 'demo', 'tests', 'benchmarks']:
        files.extend(p for p in (root / directory).rglob('*') if p.suffix in ['.cpp', '.hpp', '.py', '.txt'])
    for path in sorted(files):
        digest.update(str(path.relative_to(root)).encode())
        digest.update(path.read_bytes())
    head = subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=root, text=True).strip()
    return head, digest.hexdigest()


def summarize(rows, output):
    groups = {}
    for row in rows:
        if row['status'] == 'passed':
            key = tuple(row[k] for k in ['family', 'clients', 'static', 'moving', 'format'])
            groups.setdefault(key, []).append(row)
    results = []
    for key, trials in groups.items():
        times = [r['elapsed_ms'] for r in trials]
        entry = dict(zip(['family', 'clients', 'static', 'moving', 'format'], key))
        entry.update(n=len(times), mean_ms=statistics.mean(times),
                     variance_ms2=statistics.variance(times) if len(times) > 1 else None,
                     stdev_ms=statistics.stdev(times) if len(times) > 1 else None,
                     setup_mean_ms=statistics.mean(r['setup_ms'] for r in trials),
                     encode_mean_ms=statistics.mean(r['encode_ms'] for r in trials),
                     exchange_mean_ms=statistics.mean(r['exchange_ms'] for r in trials))
        results.append(entry)
    (output / 'summary.json').write_text(json.dumps(results, indent=2) + '\n')
    if results:
        with (output / 'summary.csv').open('w', newline='') as stream:
            writer = csv.DictWriter(stream, fieldnames=list(results[0]))
            writer.writeheader()
            writer.writerows(results)
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--executable', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--iterations', type=int, default=1000)
    parser.add_argument('--repetitions', type=int, default=5)
    parser.add_argument('--pilot', action='store_true')
    args = parser.parse_args()
    if args.iterations < 1 or args.repetitions < 1:
        parser.error('iterations and repetitions must be positive')
    args.executable = args.executable.resolve()
    args.output.mkdir(parents=True, exist_ok=True)
    raw = args.output / 'trials.jsonl'
    if raw.exists():
        parser.error('output already contains trials; choose a new directory')
    root = Path(__file__).resolve().parents[1]
    head, source_hash = source_identity(root)
    metadata = dict(head=head, source_sha256=source_hash, executable_sha256=hashlib.sha256(args.executable.read_bytes()).hexdigest(),
                    platform=platform.platform(), processor=platform.processor(), cpu_count=os.cpu_count(),
                    iterations=args.iterations, repetitions=args.repetitions, warmup=50, outstanding_window=1,
                    static_policy='initial manifest only', timing='simulation through all client scene-application acknowledgments')
    (args.output / 'metadata.json').write_text(json.dumps(metadata, indent=2) + '\n')
    conditions = ([('pilot', 4, 100, 100)] if args.pilot else
                  [('clients', c, 100, 10) for c in [2, 3, 4]] +
                  [('moving', 4, 100, n) for n in [10, 100, 500]] +
                  [('static', 4, n, 100) for n in [10, 100, 500]])
    rows = []
    for family, clients, static, moving in conditions:
        for repetition in range(args.repetitions):
            for codec in (['text', 'binary'] if repetition % 2 == 0 else ['binary', 'text']):
                row = dict(family=family, clients=clients, static=static, moving=moving, format=codec, repetition=repetition + 1)
                try:
                    row.update(trial(args.executable, codec, clients, static, moving, args.iterations))
                    if not row['final_state_verified'] or row['applied_updates'] != args.iterations * clients:
                        raise RuntimeError('incomplete applied work')
                    row['status'] = 'passed'
                except Exception as error:
                    row.update(status='failed', error=str(error))
                rows.append(row)
                with raw.open('a') as stream:
                    stream.write(json.dumps(row) + '\n')
                print(f'{family} {clients}/{static}/{moving} {codec} run {repetition + 1}: {row["status"]}', flush=True)
                if row['status'] != 'passed':
                    summarize(rows, args.output)
                    return 1
    summarize(rows, args.output)
    return 0


if __name__ == '__main__':
    sys.exit(main())
