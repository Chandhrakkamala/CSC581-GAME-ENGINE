"""Measure code reuse between games with a line diff (Milestone 5 writeup).

The assignment asks: "use a diff tool to determine the number and percentage of
lines of code that remained the same across your first, second, and third
games." This script does that with Python's difflib (the same longest-common-
subsequence line diff that `diff` uses), standard library only.

    python tools/compare_code.py first=games/chandhra_game second=games/space_invaders \
                                 third=games/brick_breaker
    python tools/compare_code.py a=games/chandhra_game b=games/raghav_game --out docs/code_reuse.md

Each game is a folder (or file). Source lines are normalised before comparing:
leading/trailing whitespace removed, runs of spaces collapsed, blank lines and
comment-only lines dropped (keep comments with --keep-comments), and lines that
are only braces/punctuation such as "}" or "};" dropped (keep them with
--keep-trivial), so formatting and boilerplate never count as reuse or change.

Reported for every pair (A -> B):
  * diff:        lines kept / removed / added, as `diff` would report them
                 (files concatenated in path order)
  * any order:   lines of B that also occur in A regardless of position
                 (moving a function between files is not a change)
  * with engine: the same, counting the shared engine as code every game
                 uses unchanged (--engine, default engine/)
and for all games together: lines common to every game, with and without the
engine.

Whole programs (--engine set): each game is also treated as ONE file holding
everything it is built from, the engine followed by the game's own code. The
three whole files are diffed: lines the same in each pair, and lines the same
in all three (the first two are diffed, then the lines they share are diffed
against the third). --dump DIR writes those whole files (whole_<name>.txt) so
any other diff tool can be run on them too.
"""
import argparse
import csv
import difflib
import itertools
import re
import sys
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DEFAULT_EXTENSIONS = [".cpp", ".hpp", ".h", ".cc", ".cxx", ".hxx"]


def source_files(path, extensions):
    path = Path(path)
    if path.is_file():
        return [path]
    if not path.is_dir():
        sys.exit(f"not found: {path}")
    return sorted(p for p in path.rglob("*") if p.is_file() and p.suffix.lower() in extensions)


TRIVIAL = re.compile(r"^[{}()\[\];,]+$")


def normalise(text, keep_comments, keep_trivial=False):
    """Returns the meaningful lines of one file."""
    if not keep_comments:
        text = re.sub(r"/\*.*?\*/", lambda m: "\n" * m.group(0).count("\n"), text, flags=re.S)
    lines = []
    for raw in text.splitlines():
        line = raw
        if not keep_comments:
            line = re.sub(r"//.*$", "", line)   # rough: also trims "//" inside strings, rare in this code
        line = " ".join(line.split())
        if line and (keep_trivial or not TRIVIAL.match(line)):
            lines.append(line)
    return lines


def load(path, extensions, keep_comments, keep_trivial=False):
    files = source_files(path, extensions)
    lines = []
    per_file = {}
    for f in files:
        content = normalise(f.read_text(encoding="utf-8", errors="replace"), keep_comments, keep_trivial)
        per_file[str(f)] = len(content)
        lines += content
    return {"files": files, "lines": lines, "per_file": per_file}


def diff_counts(a, b):
    matcher = difflib.SequenceMatcher(None, a, b, autojunk=False)
    kept = sum(block.size for block in matcher.get_matching_blocks())
    return kept, len(a) - kept, len(b) - kept


def any_order_common(a, b):
    return sum((Counter(a) & Counter(b)).values())


def pct(part, whole):
    return 100.0 * part / whole if whole else 0.0


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("games", nargs="+", help="NAME=PATH for each game, in order (first, second, third)")
    parser.add_argument("--engine", default="engine", help="shared engine folder ('' to skip)")
    parser.add_argument("--ext", nargs="+", default=DEFAULT_EXTENSIONS, help="source file extensions")
    parser.add_argument("--keep-comments", action="store_true", help="count comment lines too")
    parser.add_argument("--keep-trivial", action="store_true", help="count brace/punctuation-only lines too")
    parser.add_argument("--details", action="store_true", help="also list per-file line counts")
    parser.add_argument("--dump", type=Path, help="write each whole program (engine + game) to DIR/whole_<name>.txt")
    parser.add_argument("--out", type=Path, help="write the Markdown report here (CSV next to it)")
    args = parser.parse_args()

    games = []
    for spec in args.games:
        if "=" not in spec:
            sys.exit(f"expected NAME=PATH, got {spec!r}")
        name, path = spec.split("=", 1)
        games.append((name, path, load(path, args.ext, args.keep_comments, args.keep_trivial)))
    if len(games) < 2:
        sys.exit("give at least two games")
    engine = load(args.engine, args.ext, args.keep_comments, args.keep_trivial) if args.engine else {"lines": [], "files": []}
    e = len(engine["lines"])

    out = ["# Code reuse between games", ""]
    out.append(f"Lines counted: non-blank{'' if args.keep_comments else ', non-comment'}"
               f"{'' if args.keep_trivial else ', non-brace-only'} lines in "
               f"{', '.join(args.ext)} files, whitespace-normalised. Diff: Python difflib (LCS line diff).")
    out.append("")
    out.append("## Size")
    out.append("")
    out.append("| Code | Folder | Files | Lines |")
    out.append("|---|---|---|---|")
    if args.engine:
        out.append(f"| Engine (shared) | `{args.engine}` | {len(engine['files'])} | {e:,} |")
    for name, path, data in games:
        total = len(data["lines"])
        engine_note = f" (+{e:,} engine = {total + e:,}; engine is {pct(e, total + e):.1f}%)" if e else ""
        out.append(f"| {name} | `{path}` | {len(data['files'])} | {total:,}{engine_note} |")
    out.append("")

    rows = []
    out.append("## Game to game")
    out.append("")
    out.append("| From → to | Kept (diff) | Removed | Added | % of new game unchanged (diff) "
               "| % changed (diff) | % unchanged (any order) |" + (" % unchanged incl. engine |" if e else ""))
    out.append("|---|---|---|---|---|---|---|" + ("---|" if e else ""))
    for (na, _, a), (nb, _, b) in itertools.combinations(games, 2):
        la, lb = a["lines"], b["lines"]
        kept, removed, added = diff_counts(la, lb)
        common = any_order_common(la, lb)
        changed = pct(removed + added, len(la) + len(lb))   # share of all lines in either version that differ
        row = {
            "from": na, "to": nb, "lines_from": len(la), "lines_to": len(lb),
            "kept": kept, "removed": removed, "added": added,
            "pct_unchanged_diff": round(pct(kept, len(lb)), 2),
            "pct_changed_diff": round(changed, 2),
            "pct_unchanged_any_order": round(pct(common, len(lb)), 2),
            "pct_unchanged_with_engine": round(pct(kept + e, len(lb) + e), 2) if e else "",
        }
        rows.append(row)
        out.append(f"| {na} → {nb} | {kept:,} | {removed:,} | {added:,} | {row['pct_unchanged_diff']:.1f}% "
                   f"| {changed:.1f}% | {row['pct_unchanged_any_order']:.1f}% |"
                   + (f" {row['pct_unchanged_with_engine']:.1f}% |" if e else ""))
    out.append("")
    out.append("* *Kept / removed / added*: what `diff` reports going from the first game's code to the second's.")
    out.append("* *% of new game unchanged (diff)*: kept ÷ lines of the newer game.")
    out.append("* *% changed (diff)*: (removed + added) ÷ (lines of both games).")
    out.append("* *Any order*: lines of the newer game that appear anywhere in the older one.")
    if e:
        out.append("* *Incl. engine*: (kept + engine lines) ÷ (newer game + engine lines): the share of everything "
                   "the newer game runs that is identical to what the older game ran.")
    out.append("")

    if len(games) >= 3:
        common_all = Counter(games[0][2]["lines"])
        for _, _, data in games[1:]:
            common_all &= Counter(data["lines"])
        shared = sum(common_all.values())
        out.append("## All games together")
        out.append("")
        out.append("| | Lines |")
        out.append("|---|---|")
        out.append(f"| Lines present in every game (any order) | {shared:,} |")
        for name, _, data in games:
            n = len(data["lines"])
            line = f"| … as a share of {name} | {pct(shared, n):.1f}% of {n:,}"
            if e:
                line += f"; incl. engine {pct(shared + e, n + e):.1f}% of {n + e:,}"
            out.append(line + " |")
        out.append("")

    if e:
        # Each game as one whole file: the engine, then the game's own code.
        whole = [(name, engine["lines"] + data["lines"]) for name, _, data in games]
        out.append("## Whole programs (engine + game as one file)")
        out.append("")
        out.append("Each game is one file: the shared engine followed by that game's own code.")
        out.append("")
        out.append("| From → to | Lines (from / to) | Same (diff) | Different (removed + added) "
                   "| % of new program the same | % different |")
        out.append("|---|---|---|---|---|---|")
        for (na, a), (nb, b) in itertools.combinations(whole, 2):
            kept, removed, added = diff_counts(a, b)
            out.append(f"| {na} → {nb} | {len(a):,} / {len(b):,} | {kept:,} | {removed + added:,} "
                       f"| {pct(kept, len(b)):.1f}% | {pct(removed + added, len(a) + len(b)):.1f}% |")
        out.append("")
        if len(whole) >= 3:
            # Lines the same in all programs: keep what the first two share (in order), then diff on.
            shared = whole[0][1]
            for _, lines in whole[1:]:
                matcher = difflib.SequenceMatcher(None, shared, lines, autojunk=False)
                shared = [line for block in matcher.get_matching_blocks()
                          for line in shared[block.a:block.a + block.size]]
            names = ", ".join(n for n, _ in whole)
            out.append(f"**Lines the same in all {len(whole)} programs ({names}): {len(shared):,}**")
            out.append("")
            out.append("| Program | Lines | Same in all | % same | % different |")
            out.append("|---|---|---|---|---|")
            for name, lines in whole:
                out.append(f"| {name} | {len(lines):,} | {len(shared):,} | {pct(len(shared), len(lines)):.1f}% "
                           f"| {pct(len(lines) - len(shared), len(lines)):.1f}% |")
            total = sum(len(lines) for _, lines in whole)
            out.append(f"| all together | {total:,} | {len(shared) * len(whole):,} "
                       f"| {pct(len(shared) * len(whole), total):.1f}% "
                       f"| {pct(total - len(shared) * len(whole), total):.1f}% |")
            out.append("")
        if args.dump:
            args.dump.mkdir(parents=True, exist_ok=True)
            for name, lines in whole:
                (args.dump / f"whole_{name}.txt").write_text("\n".join(lines) + "\n", encoding="utf-8")
            out.append(f"Whole programs written to `{args.dump}` (whole_<name>.txt).")
            out.append("")

    if args.details:
        out.append("## Files")
        out.append("")
        for label, data in ([("engine", engine)] if e else []) + [(n, d) for n, _, d in games]:
            out.append(f"**{label}**")
            out.append("")
            for f, count in data.get("per_file", {}).items():
                out.append(f"* `{f}`: {count}")
            out.append("")

    report = "\n".join(out) + "\n"
    print(report)
    if args.out:
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(report, encoding="utf-8")
        with open(args.out.with_suffix(".csv"), "w", newline="") as f:
            writer = csv.DictWriter(f, fieldnames=list(rows[0]))
            writer.writeheader()
            writer.writerows(rows)
        print(f"written to {args.out} and {args.out.with_suffix('.csv')}")


if __name__ == "__main__":
    main()
