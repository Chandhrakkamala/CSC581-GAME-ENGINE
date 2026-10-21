# Milestone 3 snapshot experiments

`SnapshotBenchmark.cpp` runs one server process and a separate process for each client. It shares the engine Scene, WireCodec, scene replication adapter, and ZeroMQ helpers with the game. The benchmark deliberately uses per-client REQ/REP with one outstanding iteration. Gameplay uses asynchronous PUB/SUB snapshots and client channels. These timings measure completed benchmark work, not game FPS or one-way network latency.

Build and run from the repository root:

```powershell
cmake -S . -B build-m3-release -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-m3-release --target snapshot_benchmark
python benchmarks/run_experiments.py --executable build-m3-release/snapshot_benchmark.exe --output experiment-new --iterations 1000 --repetitions 5
python benchmarks/plot_results.py experiment-new
```

The runner uses Python's standard library. Plotting additionally needs ReportLab, pypdfium2, and Pillow. Use an unused output directory; the runner refuses to overwrite trials. Localhost ports 34000-34031 must be available. Worker receives and sends have deadlines; owned subprocesses are terminated and reaped on failure. `--pilot` runs the 4-client/100-static/100-moving condition only. The pilot passed for both codecs before N=1,000 was retained.

## Work and timing

An initial manifest creates every static object, mover, and player on each client. Setup timing starts at manifest encoding and ends after all applied-state acknowledgments; process launch, readiness, and server scene construction are outside setup timing. After 50 untimed warmups, the measured interval covers exactly 1,000 fixed 16,667-microsecond simulation steps. Each step updates dynamic scene properties, serializes one snapshot, sends to all clients, and waits for every client to decode/apply and acknowledge that sequence. Static objects are not retransmitted. Final DONE messages and process cleanup are outside timing.

Each acknowledgment includes a state-derived checksum over scene identity and transform values. The server checks it on every iteration, including setup and warmup. This catches missing updates and inconsistent geometry; it is not a cryptographic identity test and does not validate every possible component. Codec fixtures and application tests provide separate evidence.

The three experiment families vary clients 2/3/4 with 100 statics and 10 movers; movers 10/100/500 with four clients and 100 statics; and statics 10/100/500 with four clients and 100 movers. Both formats receive five trials per condition, alternating format order across repetitions. Conditions run sequentially in a fixed family order, so thermal/background drift remains possible. Repeated equivalent conditions in different families are retained rather than merged.

`elapsed_ms` is total measured wall time. `scene_ms`, `encode_ms`, and `exchange_ms` are separately instrumented subintervals; exchange includes transport, client decoding/application, checksums on all endpoints, and acknowledgment waits. They do not isolate those mechanisms. `payload_bytes` counts sent snapshot bytes across clients, excluding acknowledgments and manifest. `applied_updates` must equal iterations times clients. `summary.csv` reports arithmetic means, sample variance using n-1, and sample standard deviation. Graph error bars are sample standard deviations, not confidence intervals.

## Recorded outcome

All 90 trials passed; no failed main-study trial was discarded. The raw records and environment are under `docs/milestone3-evidence/experiments/`. With four clients, 100 statics, and 500 movers, mean elapsed time was 2,340.05 ms for text and 1,554.97 ms for binary, with sample standard deviations 129.22 and 39.64 ms. In the client-count family at four clients and 10 movers, means were 271.98 and 240.40 ms. These are observations for this workload and machine, not universal speedup claims.

Binary encoding subintervals were lower, but exchange occupied most measured time for both formats. The remaining exchange difference cannot be assigned solely to bandwidth or decoding from these timers. Increasing static count also increases steady-state duration despite static-only setup transmission: scene iteration visits all IDs, and the correctness checksum reads all transforms every iteration. That observer cost is intentional and equal between codecs; the static family does not measure just network traffic. No renderer is present in the study.

The metadata records the launch-time working-tree digest and executable SHA-256. Follow-up application/test changes occurred after launch; `benchmark-inputs.json` records the unchanged source inputs used by the measured benchmark. A future compiler, operating system, or workload can change results. Regenerate data in a new directory after relevant code/build changes.

Figures 1, 2, and 3 are `clients.png`, `moving.png`, and `static.png` respectively, with SVG companions. Each can be traced to the condition rows in `summary.csv` and individual `trials.jsonl` entries. These technical notes and figures are evidence for the student's own analysis, not an authored reflection.
