"""Run allocator_benchmark, average the trials, and write tables and charts.

Milestone 5 writeup helper. Standard library only (works in MSYS2 Python).

    python benchmarks/run_allocator_benchmark.py
    python benchmarks/run_allocator_benchmark.py --trials 10 --capacity 1024 4096 16384

Use a Release build (the default path is build-release/), otherwise the
numbers measure unoptimized code:

    cmake -S . -B build-release -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build build-release --target allocator_benchmark

Writes to --out (default benchmarks/results/allocator/):
    raw.csv          every trial, as printed by the benchmark
    summary.csv      mean / sample stdev / min per capacity and mode
    summary.md       Markdown table with speed-ups relative to the heap
    chart_<cap>.svg  bar chart (mean with stdev error bars) per capacity
    metadata.json    machine, command line and settings
"""
import argparse
import csv
import io
import json
import platform
import statistics
import subprocess
import sys
from datetime import datetime
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
MODES = ["heap", "fixed", "chunked"]
LABELS = {"heap": "Heap (new/delete)", "fixed": "Fixed pool", "chunked": "Chunked pool"}
COLORS = {"heap": "#a04726", "fixed": "#245a81", "chunked": "#3c8d5a"}
TIMES = ["create_destroy_ms", "iterate_ms"]
COUNTS = ["heap_allocations", "chunks_allocated", "chunks_reclaimed", "peak_live", "peak_kb", "end_kb"]


def find_executable(given):
    if given:
        return Path(given)
    for folder in ["build-release", "build"]:
        for name in ["allocator_benchmark.exe", "allocator_benchmark"]:
            candidate = ROOT / folder / name
            if candidate.exists():
                if folder != "build-release":
                    print(f"warning: using {candidate}; build-release/ not found, numbers may be unoptimized",
                          file=sys.stderr)
                return candidate
    sys.exit("allocator_benchmark not found; build it first (see the top of this script)")


def run(exe, frames, capacity, trials):
    command = [str(exe), str(frames), str(capacity), str(trials)]
    print("running:", " ".join(command), flush=True)
    output = subprocess.run(command, check=True, capture_output=True, text=True).stdout
    rows = list(csv.DictReader(io.StringIO("\n".join(l for l in output.splitlines() if not l.startswith("#")))))
    for row in rows:
        row["capacity"] = capacity
        row["frames"] = frames
    return rows


def summarize(rows):
    out = []
    for capacity in sorted({r["capacity"] for r in rows}):
        for mode in MODES:
            group = [r for r in rows if r["capacity"] == capacity and r["mode"] == mode]
            if not group:
                continue
            entry = {"capacity": capacity, "mode": mode, "trials": len(group)}
            for field in TIMES:
                values = [float(r[field]) for r in group]
                entry[field + "_mean"] = statistics.mean(values)
                entry[field + "_stdev"] = statistics.stdev(values) if len(values) > 1 else 0.0
                entry[field + "_min"] = min(values)
            for field in COUNTS:
                entry[field] = statistics.mean(float(r[field]) for r in group)
            out.append(entry)
    return out


def markdown(summary, frames):
    lines = []
    for capacity in sorted({s["capacity"] for s in summary}):
        group = {s["mode"]: s for s in summary if s["capacity"] == capacity}
        heap = group.get("heap")
        lines.append(f"### capacity {capacity}, {frames} frames, {next(iter(group.values()))['trials']} trials\n")
        lines.append("| Mode | Create + destroy (ms) | vs heap | Iterate (ms) | vs heap | Heap allocations "
                     "| Chunks added / freed | Peak KB |")
        lines.append("|---|---|---|---|---|---|---|---|")
        for mode in MODES:
            s = group.get(mode)
            if not s:
                continue
            def ratio(field):
                if not heap or s[field + "_mean"] == 0:
                    return "–"
                r = heap[field + "_mean"] / s[field + "_mean"]
                if mode == "heap":
                    return "1.00×"
                if abs(r - 1) < 0.02:
                    return "about equal"
                return f"{r:.2f}× faster" if r > 1 else f"{1 / r:.2f}× slower"
            lines.append(
                f"| {LABELS[mode]} "
                f"| {s['create_destroy_ms_mean']:.2f} ± {s['create_destroy_ms_stdev']:.2f} | {ratio('create_destroy_ms')} "
                f"| {s['iterate_ms_mean']:.2f} ± {s['iterate_ms_stdev']:.2f} | {ratio('iterate_ms')} "
                f"| {s['heap_allocations']:,.0f} "
                f"| {s['chunks_allocated']:.0f} / {s['chunks_reclaimed']:.0f} "
                f"| {s['peak_kb']:.1f} |")
        lines.append("")
    lines.append("Values are mean ± sample standard deviation across trials.")
    return "\n".join(lines) + "\n"


def svg_chart(summary, capacity, frames):
    """Grouped bar chart: one group per timing, one bar per mode, stdev whiskers."""
    group = {s["mode"]: s for s in summary if s["capacity"] == capacity}
    width, height = 640, 380
    left, right, top, bottom = 70, 20, 50, 70
    plot_w, plot_h = width - left - right, height - top - bottom
    ymax = max(group[m][f + "_mean"] + group[m][f + "_stdev"] for m in group for f in TIMES) * 1.15 or 1
    parts = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{height}" '
             f'font-family="Segoe UI, Helvetica, Arial, sans-serif" font-size="12">',
             f'<rect width="{width}" height="{height}" fill="white"/>',
             f'<text x="{width / 2}" y="24" text-anchor="middle" font-size="15" font-weight="600">'
             f'Allocator cost ({frames} frames, capacity {capacity})</text>']
    # Axis and grid.
    for i in range(6):
        value = ymax * i / 5
        y = top + plot_h - plot_h * i / 5
        parts.append(f'<line x1="{left}" y1="{y:.1f}" x2="{left + plot_w}" y2="{y:.1f}" stroke="#e5e5e5"/>')
        parts.append(f'<text x="{left - 8}" y="{y + 4:.1f}" text-anchor="end" fill="#555">{value:.0f}</text>')
    parts.append(f'<text x="18" y="{top + plot_h / 2}" transform="rotate(-90 18 {top + plot_h / 2})" '
                 f'text-anchor="middle" fill="#333">milliseconds (total)</text>')
    group_w = plot_w / len(TIMES)
    bar_w = group_w / (len(MODES) + 1.5)
    for g, field in enumerate(TIMES):
        gx = left + g * group_w + bar_w * 0.75
        for b, mode in enumerate(m for m in MODES if m in group):
            s = group[mode]
            mean, stdev = s[field + "_mean"], s[field + "_stdev"]
            x = gx + b * bar_w
            h = plot_h * mean / ymax
            y = top + plot_h - h
            parts.append(f'<rect x="{x:.1f}" y="{y:.1f}" width="{bar_w * 0.9:.1f}" height="{h:.1f}" '
                         f'fill="{COLORS[mode]}"/>')
            cx = x + bar_w * 0.45
            y1 = top + plot_h - plot_h * (mean + stdev) / ymax
            y2 = top + plot_h - plot_h * max(mean - stdev, 0) / ymax
            parts.append(f'<line x1="{cx:.1f}" y1="{y1:.1f}" x2="{cx:.1f}" y2="{y2:.1f}" stroke="#222"/>')
            parts.append(f'<text x="{cx:.1f}" y="{y1 - 5:.1f}" text-anchor="middle" fill="#222">{mean:.1f}</text>')
        label = "create + destroy" if field == "create_destroy_ms" else "iterate (update loop)"
        parts.append(f'<text x="{left + g * group_w + group_w / 2:.1f}" y="{top + plot_h + 20}" '
                     f'text-anchor="middle" fill="#333">{label}</text>')
    parts.append(f'<line x1="{left}" y1="{top + plot_h}" x2="{left + plot_w}" y2="{top + plot_h}" stroke="#333"/>')
    # Legend.
    lx = left
    for mode in MODES:
        if mode not in group:
            continue
        parts.append(f'<rect x="{lx}" y="{height - 26}" width="12" height="12" fill="{COLORS[mode]}"/>')
        parts.append(f'<text x="{lx + 18}" y="{height - 16}" fill="#333">{LABELS[mode]}</text>')
        lx += 170
    parts.append("</svg>")
    return "\n".join(parts) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--exe", help="path to allocator_benchmark (default: build-release/)")
    parser.add_argument("--frames", type=int, default=20000)
    parser.add_argument("--capacity", type=int, nargs="+", default=[4096])
    parser.add_argument("--trials", type=int, default=5)
    parser.add_argument("--out", type=Path, default=ROOT / "benchmarks" / "results" / "allocator")
    args = parser.parse_args()

    exe = find_executable(args.exe)
    rows = []
    for capacity in args.capacity:
        rows += run(exe, args.frames, capacity, args.trials)
    summary = summarize(rows)

    args.out.mkdir(parents=True, exist_ok=True)
    fields = ["capacity", "frames"] + [k for k in rows[0] if k not in ("capacity", "frames")]
    with open(args.out / "raw.csv", "w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=fields)
        writer.writeheader()
        writer.writerows(rows)
    with open(args.out / "summary.csv", "w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=list(summary[0]))
        writer.writeheader()
        writer.writerows(summary)
    table = markdown(summary, args.frames)
    (args.out / "summary.md").write_text(table, encoding="utf-8")
    for capacity in args.capacity:
        (args.out / f"chart_{capacity}.svg").write_text(svg_chart(summary, capacity, args.frames), encoding="utf-8")
    (args.out / "metadata.json").write_text(json.dumps({
        "date": datetime.now().isoformat(timespec="seconds"),
        "executable": str(exe),
        "frames": args.frames, "capacities": args.capacity, "trials": args.trials,
        "platform": platform.platform(), "processor": platform.processor(),
        "python": platform.python_version(),
    }, indent=2), encoding="utf-8")

    print()
    print(table)
    print(f"written to {args.out}")


if __name__ == "__main__":
    main()
