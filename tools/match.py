#!/usr/bin/env python3
"""Calibration match orchestrator for Nesolagus (dev-only).

Runs pairwise cutechess-cli matches (a gauntlet or a full round-robin),
collects PGNs and debug logs, validates decision records, and writes JSON
summaries with score, Elo difference + 95% CI, anomalies, clock margins,
and timing-by-complexity.

Engine spec syntax: NAME;CMD[;OPT=VAL,OPT=VAL]
  Use `args=...` for dev anchors, e.g.:
  --opponent "Random;python;args=C:/path/to/tools/anchor_engine.py --mode random --seed 1"
  On Windows, pass the absolute script path and real python.exe path (the shell
  `python` shim may not work under cutechess-cli), or use `dir=DIR;args=SCRIPT`.

Requires cutechess-cli on PATH or --cutechess, and Python 3.7+.
"""

import argparse
import os
import re
import sys
import time
from collections import OrderedDict

import neso_harness as h


DEFAULT_GAMES = 20
DEFAULT_MAXMOVES = 120


def slugify(name):
    slug = re.sub(r"[^A-Za-z0-9_.-]+", "_", name).strip("_")
    return slug or "engine"


def _merge_counter(target, source):
    for key, value in source.items():
        target[key] = target.get(key, 0) + value


def _merge_engine_stats(target, source):
    old_decisions = target.get("decisions", 0)
    old_candidates = target.get("candidate_count", 0)
    numeric = (
        "games",
        "wins",
        "draws",
        "losses",
        "score",
        "decisions",
        "book",
        "mistakes",
        "mate_locks",
        "fallbacks",
        "issues",
    )
    for key in numeric:
        target[key] = target.get(key, 0) + source.get(key, 0)
    new_decisions = source.get("decisions", 0)
    # Older cached pair summaries lack candidate_count; fall back to decisions
    # so their sample-weighted means are not silently dropped.
    new_candidates = source.get("candidate_count", new_decisions)
    target["candidate_count"] = old_candidates + new_candidates

    def merge_mean(key, old_weight, new_weight):
        total_weight = old_weight + new_weight
        if total_weight:
            target[key] = (
                target.get(key, 0.0) * old_weight
                + source.get(key, 0.0) * new_weight
            ) / total_weight
        else:
            target[key] = 0.0

    merge_mean("complexity_mean", old_decisions, new_decisions)
    merge_mean("pressure_mean", old_decisions, new_decisions)
    merge_mean("style_bias_abs_mean", old_candidates, new_candidates)
    merge_mean("noise_abs_mean", old_candidates, new_candidates)


def _stats_from_samples(samples):
    ordered = sorted(samples)
    return {
        "count": len(ordered),
        "min": ordered[0] if ordered else None,
        "median": h._median(ordered),
        "p90": h._percentile(ordered, 0.9),
        "max": ordered[-1] if ordered else None,
    }


def _merge_timing_buckets(target, source):
    if not target:
        return [
            {
                "range": bucket["range"],
                "count": bucket["count"],
                "mean_latency_ms": bucket["mean_latency_ms"],
            }
            for bucket in source
        ]
    for old, new in zip(target, source):
        old_count = old["count"]
        new_count = new["count"]
        if old_count + new_count:
            old_mean = old.get("mean_latency_ms") or 0.0
            new_mean = new.get("mean_latency_ms") or 0.0
            old["mean_latency_ms"] = round(
                (old_mean * old_count + new_mean * new_count) / (old_count + new_count), 1
            )
        old["count"] = old_count + new_count
    return target


def aggregate_pairings(pair_records):
    """Combine analyzed pairings into one summary shaped for format_summary."""
    engine_order = []
    engines = OrderedDict()
    results = {}
    reasons = {}
    first_moves = {}
    openings = {}
    ecos = {}
    pair_points = {}
    latencies = []
    margins = []
    worst_margin = None
    decisions = {
        "total": 0,
        "book": 0,
        "mistakes": 0,
        "mate_locks": 0,
        "fallbacks": 0,
        "probability_issues": 0,
        "probability_issue_samples": [],
    }
    anomalies = {"count": 0, "samples": []}
    timing = []

    for record in pair_records:
        summary = record["summary"]
        for name in summary["engine_order"]:
            if name not in engine_order:
                engine_order.append(name)
            if name not in engines:
                engines[name] = {
                    "games": 0,
                    "wins": 0,
                    "draws": 0,
                    "losses": 0,
                    "score": 0.0,
                    "decisions": 0,
                    "book": 0,
                    "mistakes": 0,
                    "mate_locks": 0,
                    "fallbacks": 0,
                    "issues": 0,
                    "complexity_mean": 0.0,
                    "pressure_mean": 0.0,
                    "style_bias_abs_mean": 0.0,
                    "noise_abs_mean": 0.0,
                    "candidate_count": 0,
                }
            _merge_engine_stats(engines[name], summary["engines"][name])
        _merge_counter(results, summary["results"])
        _merge_counter(reasons, summary["reasons"])
        _merge_counter(first_moves, summary["first_moves"])
        _merge_counter(openings, summary["openings"])
        _merge_counter(ecos, summary["ecos"])
        for pair in summary["pair_points"]:
            key = (pair["a"], pair["b"])
            entry = pair_points.setdefault(key, [0, 0.0])
            entry[0] += pair["games"]
            entry[1] += pair["score_a"]
        latencies.extend(summary.get("latency_samples_ms", []))
        margins.extend(summary.get("margin_samples_ms", []))
        pair_worst = summary.get("margin_ms", {}).get("worst")
        if pair_worst is not None:
            candidate = (
                pair_worst["margin_ms"],
                pair_worst["available_ms"],
                pair_worst["latency_ms"],
            )
            if worst_margin is None or candidate[0] < worst_margin[0]:
                worst_margin = candidate
        pair_decisions = summary["decisions"]
        for key in ("total", "book", "mistakes", "mate_locks", "fallbacks", "probability_issues"):
            decisions[key] += pair_decisions.get(key, 0)
        for sample in pair_decisions.get("probability_issue_samples", []):
            if len(decisions["probability_issue_samples"]) < 20:
                decisions["probability_issue_samples"].append(sample)
        anomalies["count"] += summary["anomalies"]["count"]
        for sample in summary["anomalies"]["samples"]:
            if len(anomalies["samples"]) < 12:
                anomalies["samples"].append(sample)
        timing = _merge_timing_buckets(timing, summary.get("timing_by_complexity", []))

    for name, st in engines.items():
        for key in ("complexity_mean", "pressure_mean", "style_bias_abs_mean", "noise_abs_mean"):
            st[key] = round(st[key], 3 if key in ("complexity_mean", "pressure_mean") else 2)
        st["score"] = round(st["score"], 2)

    ratings, ratings_converged = h.fit_ratings(engine_order, pair_points)
    elo = h.pair_elo(engine_order, engines)
    sorted_latencies = sorted(latencies)
    sorted_margins = sorted(margins)
    return {
        "games": sum(record["summary"]["games"] for record in pair_records),
        "results": results,
        "reasons": reasons,
        "engines": {name: engines[name] for name in engine_order},
        "engine_order": engine_order,
        "elo": elo,
        "ratings": ratings,
        "ratings_converged": ratings_converged,
        "pair_points": [
            {"a": a, "b": b, "games": games, "score_a": round(score_a, 2)}
            for (a, b), (games, score_a) in sorted(pair_points.items())
        ],
        "decisions": decisions,
        "latency_ms": {
            "count": len(latencies),
            "min": sorted_latencies[0] if sorted_latencies else None,
            "median": h._median(sorted_latencies),
            "p90": h._percentile(sorted_latencies, 0.9),
            "max": sorted_latencies[-1] if sorted_latencies else None,
        },
        "margin_ms": {
            "count": len(margins),
            "min": sorted_margins[0] if sorted_margins else None,
            "median": h._median(sorted_margins),
            "worst": (
                {
                    "margin_ms": worst_margin[0],
                    "available_ms": worst_margin[1],
                    "latency_ms": worst_margin[2],
                }
                if worst_margin
                else None
            ),
        },
        "timing_by_complexity": timing,
        "first_moves": first_moves,
        "openings": openings,
        "ecos": ecos,
        "anomalies": anomalies,
    }


def _pair_meta(spec_a, spec_b, tc, games, maxmoves):
    return {
        "engine_a": spec_a.name,
        "engine_b": spec_b.name,
        "tc": tc,
        "games": games,
        "maxmoves": maxmoves,
    }


def run_pairing(
    cutechess,
    spec_a,
    spec_b,
    tc,
    games,
    maxmoves,
    concurrency,
    out_dir,
    prefix,
    srand=None,
    resume=False,
    quiet=False,
):
    pgn_path = os.path.join(out_dir, prefix + ".pgn")
    log_path = os.path.join(out_dir, prefix + ".log")
    json_path = os.path.join(out_dir, prefix + ".json")
    meta = _pair_meta(spec_a, spec_b, tc, games, maxmoves)
    if resume and all(os.path.isfile(path) for path in (pgn_path, log_path, json_path)):
        import json

        with open(json_path, "r", encoding="utf-8") as handle:
            summary = json.load(handle)
        if summary.get("meta") == meta and summary.get("games") == games:
            print("[resume] %s vs %s (%s, %d games)" % (spec_a.name, spec_b.name, tc, games), flush=True)
            return {
                "a": spec_a.name,
                "b": spec_b.name,
                "prefix": prefix,
                "pgn": pgn_path,
                "log": log_path,
                "json": json_path,
                "summary": summary,
                "resumed": True,
            }
    for path in (pgn_path, log_path, json_path):
        if os.path.isfile(path):
            os.remove(path)
    command = h.build_cutechess_command(
        cutechess,
        [spec_a, spec_b],
        tc,
        games,
        pgn_path,
        maxmoves=maxmoves,
        concurrency=concurrency,
        srand=srand,
    )
    exit_code = h.run_cutechess(command, log_path, verbose=not quiet)
    if exit_code != 0:
        raise h.HarnessError(
            "cutechess-cli exited %d for %s vs %s; see %s"
            % (exit_code, spec_a.name, spec_b.name, log_path)
        )
    if not os.path.isfile(pgn_path):
        raise h.HarnessError(
            "cutechess-cli produced no PGN for %s vs %s; see %s"
            % (spec_a.name, spec_b.name, log_path)
        )
    summary = h.analyze_match(
        h.read_text_auto(pgn_path),
        h.read_text_auto(log_path),
        [spec_a.name, spec_b.name],
    )
    summary["meta"] = meta
    if summary["games"] != games:
        raise h.HarnessError(
            "expected %d games for %s vs %s, got %d; see %s"
            % (games, spec_a.name, spec_b.name, summary["games"], log_path)
        )
    h.write_json(json_path, summary)
    return {
        "a": spec_a.name,
        "b": spec_b.name,
        "prefix": prefix,
        "pgn": pgn_path,
        "log": log_path,
        "json": json_path,
        "summary": summary,
        "resumed": False,
    }


def format_pairing_line(record):
    summary = record["summary"]
    elo = summary.get("elo")
    if elo and elo.get("elo_diff") is not None:
        ci = " +/- %.1f" % elo["elo_ci95"] if elo.get("elo_ci95") is not None else ""
        elo_text = "Elo %+.1f%s" % (elo["elo_diff"], ci)
    elif elo:
        elo_text = "Elo n/a (extreme score)"
    else:
        elo_text = "Elo n/a"
    dec = summary["decisions"]
    return (
        "%s vs %s: %d games, %s %.2f-%.2f (%.1f%%), %s; "
        "decisions %d (book %d, mistakes %d, locks %d, fallbacks %d, issues %d); "
        "anomalies %d"
        % (
            record["a"],
            record["b"],
            summary["games"],
            elo["engine_a"] if elo else record["a"],
            elo["score_a"] if elo else summary["engines"][record["a"]]["score"],
            (elo["games"] - elo["score_a"]) if elo else summary["engines"][record["b"]]["score"],
            elo["score_pct"] if elo else 0.0,
            elo_text,
            dec["total"],
            dec["book"],
            dec["mistakes"],
            dec["mate_locks"],
            dec["fallbacks"],
            dec["probability_issues"],
            summary["anomalies"]["count"],
        )
    )


def build_parser():
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("--mode", choices=("gauntlet", "round-robin"), default="gauntlet")
    parser.add_argument(
        "--engine",
        action="append",
        required=True,
        help="engine spec NAME;CMD[;OPT=VAL,...] (repeatable)",
    )
    parser.add_argument(
        "--opponent",
        action="append",
        default=[],
        help="gauntlet opponent spec NAME;CMD[;OPT=VAL,...] (repeatable)",
    )
    parser.add_argument("--tc", required=True, help="time control, e.g. 1+0, 3+2, 5+3")
    parser.add_argument("--games", type=int, default=DEFAULT_GAMES, help="games per pairing")
    parser.add_argument("--maxmoves", type=int, default=DEFAULT_MAXMOVES)
    parser.add_argument("--concurrency", type=int, default=1)
    parser.add_argument("--cutechess", default=None, help="path to cutechess-cli")
    parser.add_argument("--srand", type=int, default=None)
    parser.add_argument("--out-dir", default=os.path.join("results", "match"))
    parser.add_argument("--resume", action="store_true", help="reuse completed pair JSONs")
    parser.add_argument("--quiet", action="store_true", help="suppress per-game console output")
    parser.add_argument(
        "--allow-odd-games",
        action="store_true",
        help="allow odd games per pairing (unequal white/black counts)",
    )
    parser.add_argument("--fail-on-anomalies", action="store_true")
    return parser


def main(argv=None):
    args = build_parser().parse_args(argv)
    try:
        engines = [h.parse_engine_spec(text) for text in args.engine]
        opponents = [h.parse_engine_spec(text) for text in args.opponent]
        if args.games <= 0:
            raise h.HarnessError("--games must be positive")
        if args.games % 2 and not args.allow_odd_games:
            raise h.HarnessError(
                "use an even --games so both engines play equal White/Black games "
                "(or pass --allow-odd-games)"
            )
        if args.mode == "gauntlet":
            if not opponents:
                raise h.HarnessError("gauntlet mode needs at least one --opponent")
            all_specs = engines + opponents
        else:
            if opponents:
                raise h.HarnessError("round-robin mode uses --engine only, not --opponent")
            if len(engines) < 2:
                raise h.HarnessError("round-robin mode needs at least two --engine specs")
            all_specs = list(engines)
        names = [spec.name for spec in all_specs]
        if len(set(names)) != len(names):
            raise h.HarnessError("engine names must be unique: %s" % ", ".join(names))
        cutechess = h.find_cutechess(args.cutechess)
        os.makedirs(args.out_dir, exist_ok=True)

        pairings = []
        if args.mode == "gauntlet":
            for engine in engines:
                for opponent in opponents:
                    pairings.append((engine, opponent))
        else:
            for i in range(len(engines)):
                for j in range(i + 1, len(engines)):
                    pairings.append((engines[i], engines[j]))

        records = []
        started = time.time()
        for index, (spec_a, spec_b) in enumerate(pairings, start=1):
            prefix = "%02d_%s_vs_%s" % (
                index,
                slugify(spec_a.name),
                slugify(spec_b.name),
            )
            print(
                "[%d/%d] %s vs %s (%s, %d games/pair)"
                % (index, len(pairings), spec_a.name, spec_b.name, args.tc, args.games),
                flush=True,
            )
            record = run_pairing(
                cutechess,
                spec_a,
                spec_b,
                args.tc,
                args.games,
                args.maxmoves,
                args.concurrency,
                args.out_dir,
                prefix,
                srand=args.srand,
                resume=args.resume,
                quiet=args.quiet,
            )
            records.append(record)
            print(format_pairing_line(record), flush=True)

        aggregate = aggregate_pairings(records)
        aggregate["meta"] = {
            "mode": args.mode,
            "tc": args.tc,
            "games_per_pairing": args.games,
            "maxmoves": args.maxmoves,
            "elapsed_seconds": round(time.time() - started, 1),
            "pairings": [
                {
                    "a": record["a"],
                    "b": record["b"],
                    "prefix": record["prefix"],
                    "pgn": record["pgn"],
                    "log": record["log"],
                    "json": record["json"],
                    "elo": record["summary"].get("elo"),
                }
                for record in records
            ],
        }
        h.write_json(os.path.join(args.out_dir, "summary.json"), aggregate)
        title = "%s %s (%d games per pairing, maxmoves %d)" % (
            args.mode,
            args.tc,
            args.games,
            args.maxmoves,
        )
        text = h.format_summary(aggregate, title)
        lines = "\n".join(format_pairing_line(record) for record in records)
        if lines:
            text = title + "\n" + lines + "\n\n" + h.format_summary(aggregate, None)
        with open(os.path.join(args.out_dir, "summary.txt"), "w", encoding="utf-8") as handle:
            handle.write(text + "\n")
        print("\n" + text, flush=True)

        problems = aggregate["anomalies"]["count"] + aggregate["decisions"]["probability_issues"]
        if args.fail_on_anomalies and problems:
            return 1
        return 0
    except h.HarnessError as exc:
        print("match: error: %s" % exc, file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
