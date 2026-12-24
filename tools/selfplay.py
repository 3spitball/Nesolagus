#!/usr/bin/env python3
"""Dev-only self-play runner for Nesolagus.

Modes
-----
fixed    Direct UCI self-play with a fixed `go depth N` or `go nodes N` limit.
         This mode is deterministic for a nonzero `Seed` and records compact
         decision logs, latency, timing-by-complexity, and movetext hashes.
clocked  Self-play through cutechess-cli at a real time control, parsed with
         the same decision/anomaly analyzer as tools/match.py.

Engine spec syntax: NAME;CMD[;OPT=VAL,OPT=VAL]. Without --white-spec/--black-spec
both seats use --engine (default build/nesolagus.exe) configured from
--level/--style/--hash-mb. Fixed mode requires `python-chess`; clocked mode
requires cutechess-cli.
"""

import argparse
import hashlib
import os
import sys
import time
from collections import Counter, OrderedDict

import neso_harness as h

try:
    import chess
except ImportError:  # pragma: no cover - exercised only without dev deps
    chess = None


STYLES = ("Balanced", "Solid", "Aggressive")
MAX_SEED = 2147483647


def _set_option(options, key, value):
    """Return options with KEY=VALUE replaced in place (case-insensitive)."""
    value = str(value)
    out = []
    found = False
    for old_key, old_value in options:
        if old_key.lower() == key.lower():
            if not found:
                out.append((old_key, value))
                found = True
        else:
            out.append((old_key, old_value))
    if not found:
        out.append((key, value))
    return out


def _get_option(options, key, default=None):
    for old_key, old_value in options:
        if old_key.lower() == key.lower():
            return old_value
    return default


def _default_spec(args, seat):
    level = getattr(args, "white_level" if seat == "white" else "black_level")
    if level is None:
        level = args.level
    style = getattr(args, "white_style" if seat == "white" else "black_style")
    if style is None:
        style = args.style
    name = "Nesolagus-L%d-%s" % (level, style)
    options = [
        ("Level", str(level)),
        ("Style", style),
        ("Hash", str(args.hash_mb)),
        ("MoveOverhead", str(args.move_overhead_ms)),
        ("OwnBook", "false" if args.no_own_book else "true"),
        ("Seed", str(args.seed if args.seed is not None else 0)),
    ]
    return h.EngineSpec(name=name, cmd=args.engine, options=options)


def prepare_specs(args):
    """Build white/black engine specs with distinct, cutechess-safe labels."""
    spec_w = (
        h.parse_engine_spec(args.white_spec)
        if args.white_spec
        else _default_spec(args, "white")
    )
    spec_b = (
        h.parse_engine_spec(args.black_spec)
        if args.black_spec
        else _default_spec(args, "black")
    )
    if args.seed is not None:
        spec_w.options = _set_option(spec_w.options, "Seed", args.seed)
        spec_b.options = _set_option(spec_b.options, "Seed", args.seed)
    if spec_w.name == spec_b.name:
        spec_w.name = spec_w.name + "A"
        spec_b.name = spec_b.name + "B"
    if not h.ENGINE_NAME_RE.match(spec_w.name) or not h.ENGINE_NAME_RE.match(
        spec_b.name
    ):
        raise h.HarnessError("engine labels must be safe for cutechess-cli")
    return spec_w, spec_b


def seed_for_game(base_seed, game_index):
    """Per-game Seed used with --vary-seed (always nonzero)."""
    if base_seed and base_seed > 0:
        return ((base_seed - 1 + game_index) % MAX_SEED) + 1
    return game_index + 1


def _termination_after_move(board, claim_draw):
    """Return (result, reason) if the game ended, else None."""
    if board.is_checkmate():
        if board.turn == chess.BLACK:
            return "1-0", "White mates"
        return "0-1", "Black mates"
    if board.is_stalemate():
        return "1/2-1/2", "Stalemate"
    if board.is_insufficient_material():
        return "1/2-1/2", "Insufficient material"
    if hasattr(board, "is_seventyfive_moves") and board.is_seventyfive_moves():
        return "1/2-1/2", "75-move rule"
    if hasattr(board, "is_fivefold_repetition") and board.is_fivefold_repetition():
        return "1/2-1/2", "Fivefold repetition"
    if claim_draw and hasattr(board, "can_claim_fifty_moves") and board.can_claim_fifty_moves():
        return "1/2-1/2", "50-move rule"
    if (
        claim_draw
        and hasattr(board, "can_claim_threefold_repetition")
        and board.can_claim_threefold_repetition()
    ):
        return "1/2-1/2", "Threefold repetition"
    if board.is_game_over(claim_draw=claim_draw):
        return "1/2-1/2", "Draw"
    return None


def _format_pgn(headers, san_moves, result, reason, start_fen=None):
    lines = []
    for key, value in headers:
        lines.append('[%s "%s"]' % (key, value))
    if start_fen is not None:
        lines.append('[SetUp "1"]')
        lines.append('[FEN "%s"]' % start_fen)
    lines.append("")
    lines.append("{%s}" % reason)
    lines.append("")

    move_number = 1
    white_to_move = True
    if start_fen is not None:
        fields = start_fen.split()
        if len(fields) >= 2 and fields[1] == "b":
            white_to_move = False
        if len(fields) >= 6:
            try:
                move_number = max(1, int(fields[5]))
            except ValueError:
                pass

    tokens = []
    for index, san in enumerate(san_moves):
        if white_to_move:
            tokens.append("%d. %s" % (move_number, san))
        elif index == 0:
            tokens.append("%d... %s" % (move_number, san))
        else:
            tokens.append(san)
        if not white_to_move:
            move_number += 1
        white_to_move = not white_to_move
    tokens.append(result)
    text = " ".join(tokens)
    # Wrap long movetext for readable PGN at roughly 80 columns.
    wrapped = []
    line = ""
    for token in text.split():
        candidate = token if not line else line + " " + token
        if len(candidate) > 80 and line:
            wrapped.append(line)
            line = token
        else:
            line = candidate
    if line:
        wrapped.append(line)
    lines.extend(wrapped)
    return "\n".join(lines)


def _empty_engine_stats():
    return {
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
        "complexity_sum": 0.0,
        "pressure_sum": 0.0,
        "style_bias_abs_sum": 0.0,
        "noise_abs_sum": 0.0,
        "candidate_count": 0,
    }


def _finalize_engine_stats(stats):
    count = stats["decisions"]
    stats["complexity_mean"] = (
        round(stats.pop("complexity_sum") / count, 3) if count else 0.0
    )
    stats["pressure_mean"] = (
        round(stats.pop("pressure_sum") / count, 3) if count else 0.0
    )
    candidate_count = stats.pop("candidate_count")
    stats["style_bias_abs_mean"] = (
        round(stats.pop("style_bias_abs_sum") / candidate_count, 2)
        if candidate_count
        else 0.0
    )
    stats["noise_abs_mean"] = (
        round(stats.pop("noise_abs_sum") / candidate_count, 2)
        if candidate_count
        else 0.0
    )
    stats["score"] = round(stats["score"], 2)


def _result_outcome(result, color):
    if result == "1/2-1/2":
        return 0.5
    white_won = result == "1-0"
    if color == "white":
        return 1.0 if white_won else 0.0
    return 1.0 if not white_won else 0.0


def _find_bestmove(lines):
    for line in reversed(lines):
        if line.startswith("bestmove"):
            parts = line.split()
            return parts[1] if len(parts) > 1 else None
    return None


def run_fixed(args):
    if chess is None:
        raise h.HarnessError("fixed self-play requires python-chess")
    spec_a, spec_b = prepare_specs(args)
    specs = OrderedDict([(spec_a.name, spec_a), (spec_b.name, spec_b)])
    base_seeds = {
        name: int(_get_option(spec.options, "Seed", "0") or 0)
        for name, spec in specs.items()
    }
    out_dir = args.out_dir
    os.makedirs(out_dir, exist_ok=True)
    pgn_path = os.path.join(out_dir, "selfplay.pgn")
    log_path = os.path.join(out_dir, "selfplay.log")
    json_path = os.path.join(out_dir, "summary.json")
    txt_path = os.path.join(out_dir, "summary.txt")

    if args.fen:
        try:
            initial_board = chess.Board(args.fen)
        except ValueError as exc:
            raise h.HarnessError("invalid --fen: %s" % exc)
        if not initial_board.is_valid():
            raise h.HarnessError("--fen is not a valid position")
        start_fen = initial_board.fen()
    else:
        initial_board = chess.Board()
        start_fen = None

    labels = list(specs.keys())
    white_spec_label, black_spec_label = labels[0], labels[1]
    engines = OrderedDict((name, _empty_engine_stats()) for name in labels)
    color_stats = {
        name: {
            "white": {"games": 0, "wins": 0, "draws": 0, "losses": 0, "score": 0.0},
            "black": {"games": 0, "wins": 0, "draws": 0, "losses": 0, "score": 0.0},
        }
        for name in labels
    }
    pair_points = {}
    results = Counter()
    reasons = Counter()
    first_moves = Counter()
    openings = Counter()
    latencies = []
    complexity_latency = []
    anomalies = []
    anomaly_count = 0
    probability_issues = []
    decisions = {
        "total": 0,
        "book": 0,
        "mistakes": 0,
        "mate_locks": 0,
        "fallbacks": 0,
    }
    game_details = []
    pgn_games = []
    log_sections = []
    started = time.time()

    def anomaly(message):
        nonlocal anomaly_count
        anomaly_count += 1
        if len(anomalies) < 12:
            anomalies.append(message)

    limit_cmd = "go %s %d" % (args.limit_kind, args.limit)
    procs = OrderedDict()
    try:
        for name, spec in specs.items():
            procs[name] = h.UciProcess(spec, debug=True, handshake_timeout=30.0)

        for game_index in range(args.games):
            swap = (not args.no_swap) and (game_index % 2 == 1)
            white_name = black_spec_label if swap else white_spec_label
            black_name = white_spec_label if swap else black_spec_label
            board = initial_board.copy()
            if args.fen:
                board = chess.Board(start_fen)
            moves_uci = []
            san_moves = []
            game_seeds = {}
            for name in labels:
                base = base_seeds[name]
                seed = seed_for_game(base, game_index) if args.vary_seed else base
                game_seeds[name] = seed
                proc = procs[name]
                proc.send("setoption name Seed value %d" % seed)
                proc.send("ucinewgame")
                ready = proc.command(
                    "isready",
                    expect=lambda line: line.strip() == "readyok",
                    timeout=30.0,
                )
                if not any(line.strip() == "readyok" for line in ready):
                    raise h.HarnessError("engine %s did not answer isready" % name)
            game_log = [
                "=== Game %d: %s (White) vs %s (Black) ==="
                % (game_index + 1, white_name, black_name)
            ]
            result = None
            reason = None
            while True:
                if len(moves_uci) >= args.max_plies:
                    result, reason = "1/2-1/2", "maximal game length"
                    break
                ended = _termination_after_move(
                    board, claim_draw=not args.no_claim_draw
                )
                if ended:
                    result, reason = ended
                    break
                side = "white" if board.turn == chess.WHITE else "black"
                name = white_name if side == "white" else black_name
                proc = procs[name]
                if args.fen:
                    position = "position fen %s" % start_fen
                else:
                    position = "position startpos"
                if moves_uci:
                    position += " moves " + " ".join(moves_uci)
                proc.send(position)
                game_log.append("> %s: %s" % (name, position))
                started_move = time.perf_counter()
                lines = proc.command(
                    limit_cmd,
                    expect=lambda line: line.startswith("bestmove"),
                    timeout=args.move_timeout,
                )
                latency_ms = (time.perf_counter() - started_move) * 1000.0
                latencies.append(round(latency_ms, 1))
                game_log.append("> %s: %s" % (name, limit_cmd))
                for line in lines:
                    game_log.append("< %s: %s" % (name, line))

                decision = None
                decision_issues = []
                for line in lines:
                    if "info string decision " not in line:
                        continue
                    try:
                        decision = h.parse_decision(line)
                        decision_issues.extend(h.validate_decision(decision))
                    except ValueError as exc:
                        decision = None
                        decision_issues.append("parse error: %s" % exc)
                bestmove_text = _find_bestmove(lines)
                if bestmove_text is None or bestmove_text in ("(none)", "0000"):
                    anomaly(
                        "game %d: %s returned no legal bestmove in a live position"
                        % (game_index + 1, name)
                    )
                    if board.turn == chess.WHITE:
                        result, reason = "0-1", "no legal move"
                    else:
                        result, reason = "1-0", "no legal move"
                    break
                try:
                    move = board.parse_uci(bestmove_text)
                except ValueError:
                    move = None
                if move is None or move not in board.legal_moves:
                    anomaly(
                        "game %d: %s played illegal bestmove %s"
                        % (game_index + 1, name, bestmove_text)
                    )
                    if board.turn == chess.WHITE:
                        result, reason = "0-1", "illegal move"
                    else:
                        result, reason = "1-0", "illegal move"
                    break

                st = engines[name]
                if decision is None:
                    # A single legal move is answered instantly by the UCI
                    # layer without a debug decision line (forced-move path).
                    forced = len(list(board.legal_moves)) == 1
                    if "nesolagus" in specs[name].cmd.lower() and not forced:
                        anomaly(
                            "game %d: %s emitted no decision record for %s"
                            % (game_index + 1, name, bestmove_text)
                        )
                else:
                    decisions["total"] += 1
                    st["decisions"] += 1
                    if decision.get("book") == 1:
                        decisions["book"] += 1
                        st["book"] += 1
                    if decision.get("mistake") == 1:
                        decisions["mistakes"] += 1
                        st["mistakes"] += 1
                    if decision.get("mate_lock") == 1:
                        decisions["mate_locks"] += 1
                        st["mate_locks"] += 1
                    if decision.get("fallback") == 1:
                        decisions["fallbacks"] += 1
                        st["fallbacks"] += 1
                    complexity = decision.get("complexity", 0.0)
                    pressure = decision.get("pressure", 0.0)
                    if isinstance(complexity, (int, float)):
                        st["complexity_sum"] += float(complexity)
                    if isinstance(pressure, (int, float)):
                        st["pressure_sum"] += float(pressure)
                    candidates = decision.get("candidates", [])
                    if candidates:
                        st["candidate_count"] += len(candidates)
                        st["style_bias_abs_sum"] += sum(
                            abs(float(c.get("style_bias", 0))) for c in candidates
                        )
                        st["noise_abs_sum"] += sum(
                            abs(float(c.get("noise", 0))) for c in candidates
                        )
                    if decision.get("move") != move.uci():
                        anomaly(
                            "game %d: %s decision move %s != bestmove %s"
                            % (
                                game_index + 1,
                                name,
                                decision.get("move"),
                                move.uci(),
                            )
                        )
                    if not decision.get("book") and isinstance(
                        complexity, (int, float)
                    ):
                        complexity_latency.append((float(complexity), latency_ms))
                for issue in decision_issues:
                    st["issues"] += 1
                    if len(probability_issues) < 20:
                        probability_issues.append("%s: %s" % (name, issue))
                if not moves_uci:
                    first_moves[move.uci()] += 1
                san_moves.append(board.san(move))
                moves_uci.append(move.uci())
                board.push(move)

                ended = _termination_after_move(board, claim_draw=not args.no_claim_draw)
                if ended:
                    result, reason = ended
                    break

            if result is None:
                result, reason = "1/2-1/2", "maximal game length"
            results[result] += 1
            reasons[reason] += 1
            import datetime

            date_text = datetime.date.today().strftime("%Y.%m.%d")
            header_pairs = [
                ("Event", "Nesolagus self-play (%s %d)" % (args.limit_kind, args.limit)),
                ("Site", "local"),
                ("Date", date_text),
                ("Round", str(game_index + 1)),
                ("White", white_name),
                ("Black", black_name),
                ("Result", result),
                ("PlyCount", str(len(moves_uci))),
                ("Termination", reason),
            ]
            pgn_games.append(
                _format_pgn(header_pairs, san_moves, result, reason, start_fen)
            )
            for color, name in (("white", white_name), ("black", black_name)):
                outcome = _result_outcome(result, color)
                st = engines[name]
                st["games"] += 1
                st["score"] += outcome
                if outcome == 1.0:
                    st["wins"] += 1
                elif outcome == 0.5:
                    st["draws"] += 1
                else:
                    st["losses"] += 1
                cs = color_stats[name][color]
                cs["games"] += 1
                cs["score"] += outcome
                if outcome == 1.0:
                    cs["wins"] += 1
                elif outcome == 0.5:
                    cs["draws"] += 1
                else:
                    cs["losses"] += 1
            first, second = sorted((white_name, black_name))
            white_outcome = _result_outcome(result, "white")
            score_first = (
                white_outcome if first == white_name else 1.0 - white_outcome
            )
            entry = pair_points.setdefault((first, second), [0, 0.0])
            entry[0] += 1
            entry[1] += score_first

            opening_key = " ".join(san_moves[:6]) if san_moves else "(empty)"
            openings[opening_key] += 1
            movetext_sha = hashlib.sha256(
                " ".join(moves_uci).encode("utf-8")
            ).hexdigest()
            game_details.append(
                {
                    "game": game_index + 1,
                    "white": white_name,
                    "black": black_name,
                    "white_seed": game_seeds[white_name],
                    "black_seed": game_seeds[black_name],
                    "result": result,
                    "termination": reason,
                    "plies": len(moves_uci),
                    "movetext_sha256": movetext_sha,
                    "opening": opening_key,
                }
            )
            log_sections.append("\n".join(game_log))
    finally:
        for proc in procs.values():
            proc.quit()

    for st in engines.values():
        _finalize_engine_stats(st)
    sorted_latencies = sorted(latencies)
    latency_stats = {
        "count": len(latencies),
        "min": round(sorted_latencies[0], 1) if sorted_latencies else None,
        "median": h._median(sorted_latencies),
        "p90": h._percentile(sorted_latencies, 0.9),
        "max": round(sorted_latencies[-1], 1) if sorted_latencies else None,
    }
    ratings, ratings_converged = h.fit_ratings(labels, pair_points)
    elo = h.pair_elo(labels, engines) if len(labels) == 2 else None
    summary = {
        "games": len(game_details),
        "results": dict(results),
        "reasons": dict(reasons),
        "engines": engines,
        "engine_order": labels,
        "elo": elo,
        "ratings": ratings,
        "ratings_converged": ratings_converged,
        "pair_points": [
            {"a": a, "b": b, "games": games, "score_a": round(score_a, 2)}
            for (a, b), (games, score_a) in sorted(pair_points.items())
        ],
        "decisions": {
            "total": decisions["total"],
            "book": decisions["book"],
            "mistakes": decisions["mistakes"],
            "mate_locks": decisions["mate_locks"],
            "fallbacks": decisions["fallbacks"],
            "probability_issues": sum(st["issues"] for st in engines.values()),
            "probability_issue_samples": probability_issues,
        },
        "latency_ms": latency_stats,
        "margin_ms": {
            "count": 0,
            "min": None,
            "median": None,
            "worst": None,
        },
        "latency_samples_ms": latencies,
        "margin_samples_ms": [],
        "timing_by_complexity": h.timing_buckets(complexity_latency),
        "first_moves": dict(first_moves),
        "openings": dict(openings),
        "ecos": {},
        "anomalies": {"count": anomaly_count, "samples": anomalies},
        "results_by_color": color_stats,
        "games_detail": game_details,
        "distinct_movetexts": len({d["movetext_sha256"] for d in game_details}),
        "meta": {
            "mode": "fixed",
            "limit_kind": args.limit_kind,
            "limit": args.limit,
            "max_plies": args.max_plies,
            "seed_override": args.seed,
            "vary_seed": args.vary_seed,
            "swap_colors": not args.no_swap,
            "fen": start_fen,
            "elapsed_seconds": round(time.time() - started, 1),
        },
    }
    h.write_json(json_path, summary)
    with open(pgn_path, "w", encoding="utf-8", newline="\n") as handle:
        handle.write("\n\n".join(pgn_games) + "\n")
    with open(log_path, "w", encoding="utf-8", newline="\n") as handle:
        handle.write("\n\n".join(log_sections) + "\n")
    title = "fixed self-play (%s %d, %d games)" % (
        args.limit_kind,
        args.limit,
        args.games,
    )
    text = h.format_summary(summary, title)
    with open(txt_path, "w", encoding="utf-8") as handle:
        handle.write(text + "\n")
    print(text, flush=True)
    problems = anomaly_count + summary["decisions"]["probability_issues"]
    if args.fail_on_anomalies and problems:
        return 1
    return 0


def run_clocked(args):
    if not args.tc:
        raise h.HarnessError("clocked self-play requires --tc (e.g. 1+0, 3+2)")
    if args.vary_seed:
        raise h.HarnessError("--vary-seed is only supported in fixed mode")
    fixed_only = [
        flag
        for flag, used in (
            ("--fen", args.fen is not None),
            ("--limit-kind", args.limit_kind != "depth"),
            ("--limit", args.limit != 8),
            ("--max-plies", args.max_plies != 240),
            ("--no-swap", args.no_swap),
            ("--no-claim-draw", args.no_claim_draw),
            ("--move-timeout", args.move_timeout != 60.0),
        )
        if used
    ]
    if fixed_only:
        raise h.HarnessError(
            "%s only supported in fixed mode" % ", ".join(fixed_only)
        )
    spec_w, spec_b = prepare_specs(args)
    out_dir = args.out_dir
    os.makedirs(out_dir, exist_ok=True)
    pgn_path = os.path.join(out_dir, "selfplay.pgn")
    log_path = os.path.join(out_dir, "selfplay.log")
    json_path = os.path.join(out_dir, "summary.json")
    txt_path = os.path.join(out_dir, "summary.txt")
    cutechess = h.find_cutechess(args.cutechess)
    command = h.build_cutechess_command(
        cutechess,
        [spec_w, spec_b],
        args.tc,
        args.games,
        pgn_path,
        maxmoves=args.maxmoves,
        concurrency=args.concurrency,
        srand=args.srand,
    )
    started = time.time()
    exit_code = h.run_cutechess(command, log_path, verbose=not args.quiet)
    if exit_code != 0:
        raise h.HarnessError(
            "cutechess-cli exited %d for self-play; see %s" % (exit_code, log_path)
        )
    if not os.path.isfile(pgn_path):
        raise h.HarnessError(
            "cutechess-cli produced no PGN for self-play; see %s" % log_path
        )
    summary = h.analyze_match(
        h.read_text_auto(pgn_path),
        h.read_text_auto(log_path),
        [spec_w.name, spec_b.name],
    )
    if summary["games"] != args.games:
        raise h.HarnessError(
            "expected %d self-play games, got %d; see %s"
            % (args.games, summary["games"], log_path)
        )
    summary["meta"] = {
        "mode": "clocked",
        "tc": args.tc,
        "games": args.games,
        "maxmoves": args.maxmoves,
        "seed_override": args.seed,
        "elapsed_seconds": round(time.time() - started, 1),
    }
    h.write_json(json_path, summary)
    title = "clocked self-play (%s, %d games, maxmoves %d)" % (
        args.tc,
        args.games,
        args.maxmoves,
    )
    text = h.format_summary(summary, title)
    with open(txt_path, "w", encoding="utf-8") as handle:
        handle.write(text + "\n")
    print(text, flush=True)
    problems = summary["anomalies"]["count"] + summary["decisions"]["probability_issues"]
    if args.fail_on_anomalies and problems:
        return 1
    return 0


def build_parser():
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("--mode", choices=("fixed", "clocked"), default="fixed")
    parser.add_argument("--engine", default=os.path.join("build", "nesolagus.exe"))
    parser.add_argument("--white-spec", default=None, help="full white engine spec")
    parser.add_argument("--black-spec", default=None, help="full black engine spec")
    parser.add_argument("--level", type=int, default=6)
    parser.add_argument("--white-level", type=int, default=None)
    parser.add_argument("--black-level", type=int, default=None)
    parser.add_argument("--style", choices=STYLES, default="Balanced")
    parser.add_argument("--white-style", choices=STYLES, default=None)
    parser.add_argument("--black-style", choices=STYLES, default=None)
    parser.add_argument("--hash-mb", type=int, default=8)
    parser.add_argument("--move-overhead-ms", type=int, default=30)
    parser.add_argument("--no-own-book", action="store_true")
    parser.add_argument("--seed", type=int, default=None, help="Seed base for both seats")
    parser.add_argument("--vary-seed", action="store_true", help="fixed mode: per-game nonzero Seed")
    parser.add_argument("--games", type=int, default=20)
    parser.add_argument("--out-dir", default=os.path.join("results", "selfplay"))
    parser.add_argument("--quiet", action="store_true")
    parser.add_argument("--fail-on-anomalies", action="store_true")
    # Fixed-mode options.
    parser.add_argument("--limit-kind", choices=("depth", "nodes"), default="depth")
    parser.add_argument("--limit", type=int, default=8)
    parser.add_argument("--max-plies", type=int, default=240)
    parser.add_argument("--fen", default=None, help="fixed mode: starting FEN")
    parser.add_argument("--no-swap", action="store_true", help="fixed mode: keep seat colors")
    parser.add_argument("--no-claim-draw", action="store_true")
    parser.add_argument("--move-timeout", type=float, default=60.0)
    # Clocked-mode options.
    parser.add_argument("--tc", default=None, help="clocked mode: e.g. 1+0, 3+2")
    parser.add_argument("--maxmoves", type=int, default=120)
    parser.add_argument("--concurrency", type=int, default=1)
    parser.add_argument("--cutechess", default=None, help="path to cutechess-cli")
    parser.add_argument("--srand", type=int, default=None)
    return parser


def main(argv=None):
    parser = build_parser()
    args = parser.parse_args(argv)
    try:
        if args.games <= 0:
            raise h.HarnessError("--games must be positive")
        if args.games % 2:
            raise h.HarnessError(
                "use an even --games so both engines play equal White/Black games"
            )
        if args.mode == "fixed":
            if args.limit <= 0:
                raise h.HarnessError("--limit must be positive")
            if args.max_plies <= 0:
                raise h.HarnessError("--max-plies must be positive")
            if args.vary_seed and args.seed is not None and args.seed < 0:
                raise h.HarnessError("--seed must be nonnegative")
            return run_fixed(args)
        return run_clocked(args)
    except h.HarnessError as exc:
        print("selfplay: error: %s" % exc, file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
