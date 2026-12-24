#!/usr/bin/env python3
"""Dev-only human-move benchmark extractor and evaluator for Nesolagus.

Subcommands
-----------
extract   Stream a CC0 Lichess standard PGN (optionally .zst), select one
          non-forced position per game from matching rating bands by seeded
          reservoir sampling, and write a temporary JSON benchmark. The
          dataset is never committed or shipped.
evaluate  Run Nesolagus level/style policies with OwnBook=false and a fixed
          Seed on every benchmark position, compare with the human moves and
          (optionally) a fixed-depth Stockfish reference, and write JSON/text
          summaries with confidence intervals.

Dev dependencies: python-chess, and zstandard only when reading .pgn.zst.
"""

import argparse
import datetime
import hashlib
import io
import json
import math
import os
import random
import re
import shutil
import sys
import tempfile
import time
import urllib.request
from collections import Counter, OrderedDict

import neso_harness as h

try:
    import chess
    import chess.pgn
except ImportError:  # pragma: no cover
    chess = None


MATE_CP = 100000
BLUNDER_CP = 200
LOSS_CAP_CP = 2000
HEADER_RE = re.compile(r'^\[(\w+)\s+"(.*)"\]\s*$')
COMPLEXITY_LABELS = [
    "[0.0,0.2)",
    "[0.2,0.4)",
    "[0.4,0.6)",
    "[0.6,0.8)",
    "[0.8,1.0]",
]
PHASES = ("opening", "middlegame", "endgame")
PHASE_PIECE_POINTS = {chess.QUEEN: 9, chess.ROOK: 5, chess.BISHOP: 3, chess.KNIGHT: 3} if chess else {}
STYLES = ("Balanced", "Solid", "Aggressive")
SF_CACHE_SCHEMA = 2


# ---------------------------------------------------------------------------
# Small statistics helpers (kept dependency-free)
# ---------------------------------------------------------------------------


def wilson_interval(successes, total, z=1.96):
    """Wilson score interval for a binomial proportion; returns [lo, hi]."""
    if total <= 0:
        return None
    p = float(successes) / total
    denom = 1.0 + z * z / total
    center = (p + z * z / (2.0 * total)) / denom
    spread = z * math.sqrt(
        (p * (1.0 - p) / total + z * z / (4.0 * total * total)) / (denom * denom)
    )
    return [round(max(0.0, center - spread), 4), round(min(1.0, center + spread), 4)]


def rate_summary(successes, total):
    if total <= 0:
        return {"count": 0, "total": 0, "rate": None, "ci95": None}
    return {
        "count": successes,
        "total": total,
        "rate": round(float(successes) / total, 4),
        "ci95": wilson_interval(successes, total),
    }


def mean_ci(values, cap=None):
    """Mean and normal-approximation 95% CI, optionally capping values."""
    if not values:
        return {"count": 0, "mean": None, "ci95": None, "median": None}
    data = [float(min(v, cap)) if cap is not None else float(v) for v in values]
    ordered = sorted(data)
    n = len(data)
    mean = sum(data) / n
    median = h._median(ordered)
    if n > 1:
        var = sum((x - mean) ** 2 for x in data) / (n - 1)
        half = 1.96 * math.sqrt(var / n)
        ci = [round(mean - half, 2), round(mean + half, 2)]
    else:
        ci = [round(mean, 2), round(mean, 2)]
    return {
        "count": n,
        "mean": round(mean, 2),
        "median": round(median, 2) if median is not None else None,
        "ci95": ci,
    }


def percentile(sorted_values, q):
    return h._percentile(sorted_values, q)


complexity_bucket = h.complexity_bucket


# ---------------------------------------------------------------------------
# extract
# ---------------------------------------------------------------------------


def parse_bands(text):
    bands = []
    for raw in text.split(","):
        raw = raw.strip()
        if not raw:
            continue
        match = re.match(r"^(\d+)\s*[:\-]\s*(\d+)$", raw)
        if not match:
            raise h.HarnessError("invalid rating band %r; use LO:HI" % raw)
        lo, hi = int(match.group(1)), int(match.group(2))
        if lo >= hi:
            raise h.HarnessError("rating band must have LO < HI: %r" % raw)
        bands.append((lo, hi))
    if not bands:
        raise h.HarnessError("at least one rating band is required")
    return bands


def _phase_for(board, ply):
    if ply < 20:
        return "opening"
    material = 0
    for piece in board.piece_map().values():
        material += PHASE_PIECE_POINTS.get(piece.piece_type, 0)
    if material <= 13:
        return "endgame"
    return "middlegame"


def iter_pgn_blocks(stream):
    """Yield one PGN game block at a time from a text stream."""
    block = []
    for line in stream:
        if line.startswith("[Event ") and block:
            text = "".join(block)
            if text.strip():
                yield text
            block = [line]
        else:
            block.append(line)
    if block:
        text = "".join(block)
        if text.strip():
            yield text


def scan_headers(block):
    headers = {}
    for line in block.splitlines():
        if not line:
            break
        match = HEADER_RE.match(line)
        if match:
            headers[match.group(1)] = match.group(2)
        elif line.startswith("[") and line.endswith("]"):
            continue
        else:
            break
    return headers


def ensure_source(source, cache_path=None, quiet=False):
    """Return a local path for SOURCE, downloading URLs to a temp cache."""
    if not re.match(r"^https?://", source):
        if not os.path.isfile(source):
            raise h.HarnessError("source file not found: %s" % source)
        return source, None
    name = os.path.basename(source.split("?", 1)[0]) or "source.pgn.zst"
    local = cache_path or os.path.join(tempfile.gettempdir(), name)
    if os.path.isfile(local) and os.path.getsize(local) > 0:
        return local, source
    os.makedirs(os.path.dirname(os.path.abspath(local)), exist_ok=True)
    partial = local + ".part"
    request = urllib.request.Request(
        source, headers={"User-Agent": "Nesolagus-dev/0.1 (CC0 benchmark extraction)"}
    )
    if not quiet:
        print("downloading %s -> %s" % (source, local), file=sys.stderr, flush=True)
    try:
        with urllib.request.urlopen(request, timeout=120) as response, open(
            partial, "wb"
        ) as out:
            copied = 0
            while True:
                chunk = response.read(1024 * 1024)
                if not chunk:
                    break
                out.write(chunk)
                copied += len(chunk)
                if not quiet and copied % (32 * 1024 * 1024) < 1024 * 1024:
                    print("  %.0f MB" % (copied / (1024.0 * 1024.0)), file=sys.stderr, flush=True)
        os.replace(partial, local)
    except Exception:
        if os.path.isfile(partial):
            try:
                os.remove(partial)
            except OSError:
                pass
        raise
    return local, source


def open_pgn_stream(path):
    raw = open(path, "rb")
    try:
        if path.lower().endswith(".zst"):
            try:
                import zstandard
            except ImportError:
                raise h.HarnessError(
                    "zstandard is required to read .pgn.zst files "
                    "(pip install zstandard) or pass a decompressed .pgn"
                )
            reader = zstandard.ZstdDecompressor().stream_reader(raw)
            text = io.TextIOWrapper(reader, encoding="utf-8", errors="replace", newline=None)
            return raw, text
        text = io.TextIOWrapper(raw, encoding="utf-8", errors="replace", newline=None)
        return raw, text
    except Exception:
        raw.close()
        raise


def extract_positions(args):
    if chess is None:
        raise h.HarnessError("extract requires python-chess")
    bands = parse_bands(args.bands)
    if args.per_band <= 0:
        raise h.HarnessError("--per-band must be positive")
    if args.min_ply < 1 or args.max_ply < args.min_ply:
        raise h.HarnessError("need 1 <= --min-ply <= --max-ply")
    local_source, url_label = ensure_source(args.source, args.cache, args.quiet)
    source_sha256 = h.file_sha256(local_source)
    source_bytes = os.path.getsize(local_source)
    rng = random.Random(args.seed)
    reservoirs = [[] for _ in bands]
    eligible_seen = [0 for _ in bands]
    stats = {
        "games_seen": 0,
        "skipped_variant": 0,
        "skipped_custom_position": 0,
        "skipped_unrated": 0,
        "skipped_rating_out_of_band": 0,
        "skipped_parse_error": 0,
        "skipped_short_game": 0,
        "skipped_forced_position": 0,
    }
    started = time.time()
    raw_handle, text_stream = open_pgn_stream(local_source)
    try:
        for block in iter_pgn_blocks(text_stream):
            if args.max_games and stats["games_seen"] >= args.max_games:
                break
            stats["games_seen"] += 1
            headers = scan_headers(block)
            variant = headers.get("Variant", "").strip().lower()
            if variant and variant != "standard":
                stats["skipped_variant"] += 1
                continue
            if "FEN" in headers or headers.get("SetUp") == "1":
                stats["skipped_custom_position"] += 1
                continue
            try:
                white_elo = int(headers["WhiteElo"])
                black_elo = int(headers["BlackElo"])
            except (KeyError, ValueError):
                stats["skipped_unrated"] += 1
                continue
            band_index = None
            for idx, (lo, hi) in enumerate(bands):
                if lo <= white_elo < hi and lo <= black_elo < hi:
                    band_index = idx
                    break
            if band_index is None:
                stats["skipped_rating_out_of_band"] += 1
                continue
            try:
                game = chess.pgn.read_game(io.StringIO(block))
                if game is None or game.errors:
                    stats["skipped_parse_error"] += 1
                    continue
                moves = list(game.mainline_moves())
            except Exception:
                stats["skipped_parse_error"] += 1
                continue
            if len(moves) <= args.min_ply:
                stats["skipped_short_game"] += 1
                continue
            feasible_max = min(args.max_ply, len(moves) - 1)
            if feasible_max < args.min_ply:
                stats["skipped_short_game"] += 1
                continue
            ply = rng.randint(args.min_ply, feasible_max)
            board = game.board()
            valid = True
            try:
                for move_index in range(ply):
                    board.push(moves[move_index])
            except Exception:
                valid = False
            if not valid:
                stats["skipped_parse_error"] += 1
                continue
            human_move = moves[ply]
            try:
                legal_count = board.legal_moves.count()
            except Exception:
                legal_count = 0
            if (
                legal_count < 2
                or board.is_game_over(claim_draw=False)
                or human_move not in board.legal_moves
            ):
                stats["skipped_forced_position"] += 1
                continue
            lo, hi = bands[band_index]
            fullmove = board.fullmove_number
            item = {
                "band_index": band_index,
                "band_low": lo,
                "band_high": hi,
                "band": "%d-%d" % (lo, hi),
                "game_index": stats["games_seen"] - 1,
                "ply": ply,
                "fullmove": fullmove,
                "fen": board.fen(),
                "human_move": human_move.uci(),
                "human_move_san": board.san(human_move),
                "phase": _phase_for(board, ply),
                "white_elo": white_elo,
                "black_elo": black_elo,
                "result": headers.get("Result", "*"),
                "time_control": headers.get("TimeControl", ""),
                "termination": headers.get("Termination", ""),
                "eco": headers.get("ECO", ""),
                "opening": headers.get("Opening", ""),
                "site": headers.get("Site", ""),
                "utc_date": headers.get("UTCDate", ""),
            }
            eligible_seen[band_index] += 1
            k = args.per_band
            reservoir = reservoirs[band_index]
            if len(reservoir) < k:
                reservoir.append(item)
            else:
                slot = rng.randrange(eligible_seen[band_index])
                if slot < k:
                    reservoir[slot] = item
            if not args.quiet and stats["games_seen"] % 2000 == 0:
                print(
                    "  scanned %d games (%d eligible, sampled %d)"
                    % (
                        stats["games_seen"],
                        sum(eligible_seen),
                        sum(len(r) for r in reservoirs),
                    ),
                    file=sys.stderr,
                    flush=True,
                )
    finally:
        try:
            text_stream.close()
        finally:
            try:
                raw_handle.close()
            except Exception:
                pass

    positions = []
    for band_index, reservoir in enumerate(reservoirs):
        ordered = sorted(reservoir, key=lambda item: item["game_index"])
        for slot, item in enumerate(ordered, start=1):
            item["id"] = "b%d-%03d" % (band_index, slot)
            positions.append(item)
    out_dir = os.path.dirname(os.path.abspath(args.out))
    if out_dir:
        os.makedirs(out_dir, exist_ok=True)
    metadata = {
        "schema_version": 1,
        "kind": "nesolagus_human_benchmark_positions",
        "created_utc": datetime.datetime.utcnow().strftime("%Y-%m-%dT%H:%M:%SZ"),
        "source_url": args.source_url or url_label,
        "source_basename": os.path.basename(local_source),
        "source_sha256": source_sha256,
        "source_bytes": source_bytes,
        "license": "CC0 1.0 Universal (Lichess open database; https://database.lichess.org/)",
        "data_handling": "held-out calibration benchmark only; never commit or ship this file",
        "seed": args.seed,
        "per_band": args.per_band,
        "bands": [
            {
                "label": "%d-%d" % (lo, hi),
                "low_inclusive": lo,
                "high_exclusive": hi,
                "eligible_games_at_sampled_ply": eligible_seen[idx],
                "sampled": len(reservoirs[idx]),
            }
            for idx, (lo, hi) in enumerate(bands)
        ],
        "band_rule": "both players inside [low_inclusive, high_exclusive); labels are 1400-1600 and 1600-1800 style ranges",
        "ply_rule": "ply = halfmoves already played before the sampled move; uniform in [min_ply, min(max_ply, len(moves)-1)]; one non-forced position per game",
        "min_ply": args.min_ply,
        "max_ply": args.max_ply,
        "phase_rule": "opening if ply < 20; else endgame if non-pawn material (Q9 R5 B3 N3) <= 13; else middlegame",
        "sampling": "seeded reservoir sampling over eligible (game, sampled-ply) pairs",
        "stats": stats,
        "sampled_total": len(positions),
        "elapsed_seconds": round(time.time() - started, 1),
    }
    payload = {"meta": metadata, "positions": positions}
    h.write_json(args.out, payload)
    print(
        "extract: %d positions from %d scanned games -> %s (%.1fs)"
        % (len(positions), stats["games_seen"], args.out, time.time() - started),
        flush=True,
    )
    for idx, (lo, hi) in enumerate(bands):
        print(
            "  band %d-%d: %d sampled / %d eligible games"
            % (lo, hi, len(reservoirs[idx]), eligible_seen[idx]),
            flush=True,
        )
    return 0


# ---------------------------------------------------------------------------
# Stockfish reference and move-loss evaluation
# ---------------------------------------------------------------------------


class StockfishEvaluator:
    def __init__(self, path, depth, threads, hash_mb, cache_path=None, enabled=True):
        self.enabled = enabled
        self.depth = depth
        self.threads = threads
        self.hash_mb = hash_mb
        self.cache_path = cache_path
        self.config = {
            "path": os.path.abspath(path) if path else None,
            "file": h.file_fingerprint(path),
            "sf_depth": depth,
            "threads": threads,
            "hash_mb": hash_mb,
            "mate_cp": MATE_CP,
        }
        self.cache = {}
        self.dirty = False
        self.proc = None
        if not enabled:
            return
        if not os.path.isfile(path):
            raise h.HarnessError("Stockfish not found: %s" % path)
        self._load_cache()
        spec = h.EngineSpec(
            name="StockfishRef",
            cmd=path,
            options=[
                ("Threads", str(threads)),
                ("Hash", str(hash_mb)),
                ("UCI_LimitStrength", "false"),
                ("Skill Level", "20"),
            ],
        )
        self.proc = h.UciProcess(spec, debug=False, handshake_timeout=30.0)

    def _load_cache(self):
        if not self.cache_path or not os.path.isfile(self.cache_path):
            return
        try:
            with open(self.cache_path, "r", encoding="utf-8") as handle:
                payload = json.load(handle)
            if payload.get("schema") == SF_CACHE_SCHEMA and payload.get("config") == self.config:
                self.cache = payload.get("evaluations", {})
        except Exception:
            self.cache = {}

    def save_cache(self):
        if not self.enabled or not self.cache_path or not self.dirty:
            return
        directory = os.path.dirname(os.path.abspath(self.cache_path))
        if directory:
            os.makedirs(directory, exist_ok=True)
        payload = {
            "schema": SF_CACHE_SCHEMA,
            "config": self.config,
            "evaluations": self.cache,
        }
        tmp = self.cache_path + ".tmp"
        with open(tmp, "w", encoding="utf-8") as handle:
            json.dump(payload, handle, sort_keys=True)
        os.replace(tmp, self.cache_path)
        self.dirty = False

    def _terminal_eval(self, board):
        if board.is_checkmate():
            return {"score": -MATE_CP, "bestmove": None, "terminal": "checkmate"}
        if board.is_stalemate():
            return {"score": 0, "bestmove": None, "terminal": "stalemate"}
        if board.is_insufficient_material():
            return {"score": 0, "bestmove": None, "terminal": "insufficient"}
        return None

    def evaluate(self, fen):
        if not self.enabled:
            return None
        cached = self.cache.get(fen)
        if cached is not None:
            return cached
        board = chess.Board(fen)
        terminal = self._terminal_eval(board)
        if terminal is not None:
            self.cache[fen] = terminal
            self.dirty = True
            return terminal
        self.proc.send("ucinewgame")
        self.proc.send("isready")
        self.proc.read_until(
            lambda line: line.strip() == "readyok", 30.0, "Stockfish readyok"
        )
        self.proc.send("position fen " + fen)
        go_cmd = "go depth %d" % self.depth
        lines = self.proc.command(
            go_cmd,
            expect=lambda line: line.startswith("bestmove"),
            timeout=120.0,
        )
        bestmove = None
        last_score = None
        last_mate = None
        for line in lines:
            if line.startswith("bestmove"):
                parts = line.split()
                bestmove = parts[1] if len(parts) > 1 else None
                continue
            match = re.search(r"\bscore (cp|mate) (-?\d+)", line)
            if match:
                if match.group(1) == "cp":
                    last_score = int(match.group(2))
                    last_mate = None
                else:
                    last_mate = int(match.group(2))
                    last_score = None
        if last_mate is not None:
            score = MATE_CP if last_mate > 0 else -MATE_CP
        elif last_score is not None:
            score = last_score
        else:
            raise h.HarnessError("Stockfish returned no score for FEN %s" % fen)
        result = {
            "score": score,
            "mate": last_mate is not None,
            "bestmove": bestmove,
            "depth": self.depth,
        }
        self.cache[fen] = result
        self.dirty = True
        return result

    def move_loss(self, fen, move_uci):
        """Return (loss_cp, before_eval, after_eval) for a legal move."""
        if not self.enabled:
            return None, None, None
        board = chess.Board(fen)
        before = self.evaluate(fen)
        try:
            move = chess.Move.from_uci(move_uci)
        except ValueError:
            return None, before, None
        if move not in board.legal_moves:
            return None, before, None
        board.push(move)
        after_opp = self.evaluate(board.fen())
        after_for_mover = -after_opp["score"]
        loss = max(0, before["score"] - after_for_mover)
        return loss, before, after_opp

    def close(self):
        if self.proc is not None:
            self.proc.quit()
            self.proc = None
        self.save_cache()


# ---------------------------------------------------------------------------
# Engine policy evaluation and metric aggregation
# ---------------------------------------------------------------------------


def _limit_positions(positions, max_positions):
    if not max_positions or max_positions >= len(positions):
        return positions
    groups = OrderedDict()
    for pos in positions:
        groups.setdefault(str(pos.get("band", "all")), []).append(pos)
    selected = []
    index = 0
    keys = list(groups.keys())
    while len(selected) < max_positions:
        added = False
        for key in keys:
            group = groups[key]
            if index < len(group) and len(selected) < max_positions:
                selected.append(group[index])
                added = True
        if not added:
            break
        index += 1
    selected_ids = {pos["id"] for pos in selected}
    return [pos for pos in positions if pos["id"] in selected_ids]


def _positions_signature(positions):
    digest = hashlib.sha256()
    for pos in positions:
        digest.update(
            ("%s|%s|%s\n" % (pos["id"], pos["fen"], pos["human_move"])).encode("utf-8")
        )
    return digest.hexdigest()


def _parse_last_decision(lines):
    decision = None
    issues = []
    parse_errors = []
    for line in lines:
        if "info string decision " not in line:
            continue
        try:
            decision = h.parse_decision(line)
            issues.extend(h.validate_decision(decision))
        except ValueError as exc:
            parse_errors.append(str(exc))
    return decision, issues, parse_errors


def _search_stats(lines):
    depth = 0
    seldepth = 0
    nodes = 0
    nps = 0
    for line in lines:
        if not line.startswith("info "):
            continue
        match = re.search(r"\bdepth (\d+)", line)
        if match:
            depth = max(depth, int(match.group(1)))
        match = re.search(r"\bseldepth (\d+)", line)
        if match:
            seldepth = max(seldepth, int(match.group(1)))
        match = re.search(r"\bnodes (\d+)", line)
        if match:
            nodes = max(nodes, int(match.group(1)))
        match = re.search(r"\bnps (\d+)", line)
        if match:
            nps = max(nps, int(match.group(1)))
    return depth, seldepth, nodes, nps


def evaluate_engine_position(proc, pos, movetime_ms, seed, label):
    board = chess.Board(pos["fen"])
    proc.send("ucinewgame")
    proc.send("isready")
    proc.read_until(lambda line: line.strip() == "readyok", 30.0, "%s readyok" % label)
    proc.send("position fen " + pos["fen"])
    started = time.perf_counter()
    lines = proc.command(
        "go movetime %d" % movetime_ms,
        expect=lambda line: line.startswith("bestmove"),
        timeout=max(20.0, movetime_ms / 1000.0 + 20.0),
    )
    latency_ms = (time.perf_counter() - started) * 1000.0
    bestmove = None
    for line in reversed(lines):
        if line.startswith("bestmove"):
            parts = line.split()
            bestmove = parts[1] if len(parts) > 1 else None
            break
    decision, issues, parse_errors = _parse_last_decision(lines)
    depth, seldepth, nodes, nps = _search_stats(lines)
    return {
        "id": pos["id"],
        "bestmove": bestmove,
        "decision": decision,
        "decision_issues": issues,
        "decision_parse_errors": parse_errors,
        "latency_ms": round(latency_ms, 1),
        "depth": depth,
        "seldepth": seldepth,
        "nodes": nodes,
        "nps": nps,
    }


def _policy_metrics(decision, human_move, nll_floor):
    """Return top-k, rank, probability, and NLL metrics for one decision."""
    if decision is None:
        return {
            "found": False,
            "rank": None,
            "top1": False,
            "top3": False,
            "human_prob": 0.0,
            "nll": -math.log(nll_floor),
            "nll_finite": False,
            "zero_prob": True,
            "candidate_count": 0,
        }
    candidates = list(decision.get("candidates", []))

    def sort_key(item):
        index, cand = item
        return (-float(cand.get("probability", 0.0)), -int(cand.get("deep", 0)), index)

    ordered = [cand for _, cand in sorted(enumerate(candidates), key=sort_key)]
    rank = None
    human_prob = 0.0
    found = False
    for index, cand in enumerate(ordered, start=1):
        if cand.get("move") == human_move:
            rank = index
            human_prob = float(cand.get("probability", 0.0))
            found = True
            break
    if not found:
        # A move missing from the logged candidate list has zero probability.
        rank = None
        human_prob = 0.0
    nll = -math.log(max(human_prob, nll_floor))
    return {
        "found": found,
        "rank": rank,
        "top1": bool(rank == 1),
        "top3": bool(rank is not None and rank <= 3),
        "human_prob": human_prob,
        "nll": nll,
        "nll_finite": human_prob > 0.0,
        "zero_prob": human_prob <= 0.0,
        "candidate_count": len(candidates),
    }


def _summarize_blast_losses(items):
    losses = [item["loss_cp"] for item in items if item.get("loss_cp") is not None]
    blunders = sum(1 for loss in losses if loss >= BLUNDER_CP)
    capped = [min(loss, LOSS_CAP_CP) for loss in losses]
    mean = mean_ci(capped)
    return {
        "n": len(items),
        "evaluated": len(losses),
        "blunders": blunders,
        "blunder_rate": rate_summary(blunders, len(losses)),
        "mean_loss_cp": mean["mean"],
        "mean_loss_ci95": mean["ci95"],
        "median_loss_cp": mean["median"],
    }


def _blunder_groups(records, key_name, keys=None):
    """Aggregate blunder flags/losses by one record field."""
    groups = OrderedDict()
    for key in keys or []:
        groups[key] = []
    for record in records:
        key = record.get(key_name, "unknown")
        groups.setdefault(key, []).append(record)
    return OrderedDict(
        (key, _summarize_blast_losses(items)) for key, items in groups.items()
    )


def _blunder_profile(records, include_complexity=True):
    """Build overall/by-band/by-phase (and optionally by-complexity) summaries."""
    profile = {
        "overall": _summarize_blast_losses(records),
        "by_band": _blunder_groups(records, "band"),
        "by_phase": _blunder_groups(records, "phase", list(PHASES)),
    }
    if include_complexity:
        profile["by_complexity"] = [
            _blunder_groups(records, "complexity_bucket", [index])[index]
            for index in range(len(COMPLEXITY_LABELS))
        ]
    return profile


def _paired_blunder(engine_records, human_records):
    """Paired engine-minus-human blunder delta, CI, and 2x2 counts."""
    human_by_id = {record["id"]: record for record in human_records}
    diffs = []
    counts = {"both": 0, "engine_only": 0, "human_only": 0, "neither": 0}
    for record in engine_records:
        human = human_by_id.get(record["id"])
        if (
            human is None
            or record.get("loss_cp") is None
            or human.get("loss_cp") is None
        ):
            continue
        engine_blunder = record["loss_cp"] >= BLUNDER_CP
        human_blunder = human["loss_cp"] >= BLUNDER_CP
        diffs.append(100.0 * (int(engine_blunder) - int(human_blunder)))
        if engine_blunder and human_blunder:
            counts["both"] += 1
        elif engine_blunder:
            counts["engine_only"] += 1
        elif human_blunder:
            counts["human_only"] += 1
        else:
            counts["neither"] += 1
    summary = mean_ci(diffs)
    return {
        "n": len(diffs),
        "mean_delta_pp": summary["mean"],
        "ci95_pp": summary["ci95"],
        "counts": counts,
    }


def _level_config(args, level, style):
    return {
        "engine": os.path.abspath(args.engine),
        "engine_file": h.file_fingerprint(args.engine),
        "level": level,
        "style": style,
        "movetime_ms": args.movetime_ms,
        "seed": args.seed,
        "hash_mb": args.hash_mb,
        "move_overhead_ms": args.move_overhead_ms,
        "own_book": False,
        "nll_floor": args.nll_floor,
        "stockfish": None
        if not args.stockfish or args.no_stockfish
        else {
            "path": os.path.abspath(args.stockfish),
            "file": h.file_fingerprint(args.stockfish),
            "depth": args.sf_depth,
            "threads": args.sf_threads,
            "hash_mb": args.sf_hash_mb,
        },
    }


def evaluate_level_style(args, positions, level, style, sf, human_base_records, positions_sig, out_dir):
    label = "Level%d_%s" % (level, style)
    slug = "level%d_%s" % (level, style.lower())
    result_path = os.path.join(out_dir, slug + ".json")
    config = _level_config(args, level, style)
    if args.resume and os.path.isfile(result_path):
        try:
            with open(result_path, "r", encoding="utf-8") as handle:
                cached = json.load(handle)
            if (
                cached.get("config") == config
                and cached.get("positions_signature") == positions_sig
            ):
                print("[resume] %s" % label, flush=True)
                return cached
        except Exception:
            pass
    if not os.path.isfile(args.engine):
        raise h.HarnessError("engine not found: %s" % args.engine)
    spec = h.EngineSpec(
        name="NesolagusEval",
        cmd=args.engine,
        options=[
            ("Level", str(level)),
            ("Style", style),
            ("Hash", str(args.hash_mb)),
            ("MoveOverhead", str(args.move_overhead_ms)),
            ("OwnBook", "false"),
            ("Seed", str(args.seed)),
        ],
    )
    started = time.time()
    engine_records = []
    anomalies = []
    anomaly_count = 0
    decision_issue_count = 0
    with h.UciProcess(spec, debug=True, handshake_timeout=30.0) as proc:
        for index, pos in enumerate(positions, start=1):
            try:
                raw = evaluate_engine_position(proc, pos, args.movetime_ms, args.seed, label)
            except h.HarnessError as exc:
                raise h.HarnessError(
                    "%s failed on position %s: %s" % (label, pos["id"], exc)
                )
            decision = raw["decision"]
            if decision is None:
                anomaly_count += 1
                if len(anomalies) < 12:
                    anomalies.append(
                        "%s: missing decision on %s (%s)"
                        % (label, pos["id"], "; ".join(raw["decision_parse_errors"]))
                    )
            if raw["decision_issues"]:
                decision_issue_count += len(raw["decision_issues"])
                anomaly_count += len(raw["decision_issues"])
                if len(anomalies) < 12:
                    anomalies.append(
                        "%s: %s: %s"
                        % (label, pos["id"], raw["decision_issues"][0])
                    )
            board = chess.Board(pos["fen"])
            bestmove = raw["bestmove"]
            legal = False
            if bestmove and bestmove not in ("(none)", "0000"):
                try:
                    move = board.parse_uci(bestmove)
                    legal = move in board.legal_moves
                except ValueError:
                    legal = False
            if not legal:
                anomaly_count += 1
                if len(anomalies) < 12:
                    anomalies.append("%s: %s: illegal bestmove %r" % (label, pos["id"], bestmove))
            policy = _policy_metrics(decision, pos["human_move"], args.nll_floor)
            complexity = 0.0
            if decision is not None:
                try:
                    complexity = float(decision.get("complexity", 0.0))
                except (TypeError, ValueError):
                    complexity = 0.0
            # Stockfish blunder loss for the engine's selected move.
            engine_loss = None
            if sf.enabled and legal:
                engine_loss, _, _ = sf.move_loss(pos["fen"], bestmove)
            engine_records.append(
                {
                    "id": pos["id"],
                    "band": pos["band"],
                    "phase": pos["phase"],
                    "bestmove": bestmove,
                    "legal": legal,
                    "chosen_match": bestmove == pos["human_move"],
                    "human_prob": policy["human_prob"],
                    "rank": policy["rank"],
                    "top1": policy["top1"],
                    "top3": policy["top3"],
                    "nll": policy["nll"],
                    "nll_finite": policy["nll_finite"],
                    "zero_prob": policy["zero_prob"],
                    "found": policy["found"],
                    "candidate_count": policy["candidate_count"],
                    "complexity": round(complexity, 4),
                    "latency_ms": raw["latency_ms"],
                    "depth": raw["depth"],
                    "seldepth": raw["seldepth"],
                    "nodes": raw["nodes"],
                    "nps": raw["nps"],
                    "loss_cp": engine_loss,
                }
            )
            if not args.quiet and index % 50 == 0:
                print(
                    "  %s: %d/%d positions" % (label, index, len(positions)),
                    flush=True,
                )

    # Human reference records for this level's complexity buckets.
    complexity_by_id = {r["id"]: r["complexity"] for r in engine_records}
    human_records = []
    for base in human_base_records:
        item = dict(base)
        item["complexity_bucket"] = complexity_bucket(
            complexity_by_id.get(base["id"], 0.0)
        )
        human_records.append(item)
    # Attach complexity buckets to engine records by position id.
    engine_bucket_records = []
    for record in engine_records:
        item = dict(record)
        item["complexity_bucket"] = complexity_bucket(
            complexity_by_id.get(record["id"], 0.0)
        )
        engine_bucket_records.append(item)

    n = len(positions)
    bands = sorted({pos["band"] for pos in positions})
    top1_count = sum(1 for r in engine_records if r["top1"])
    top3_count = sum(1 for r in engine_records if r["top3"])
    chosen_count = sum(1 for r in engine_records if r["chosen_match"])
    found_count = sum(1 for r in engine_records if r["found"])
    zero_count = sum(1 for r in engine_records if r["zero_prob"])
    nll_all = [r["nll"] for r in engine_records]
    nll_finite = [r["nll"] for r in engine_records if r["nll_finite"]]
    losses_engine = [r["loss_cp"] for r in engine_records if r["loss_cp"] is not None]
    engine_blunders = sum(1 for loss in losses_engine if loss >= BLUNDER_CP)
    human_losses = [
        r["loss_cp"] for r in human_records if r.get("loss_cp") is not None
    ]
    human_blunders = sum(1 for loss in human_losses if loss >= BLUNDER_CP)
    ranks = [r["rank"] for r in engine_records if r["rank"] is not None]
    rank_buckets = OrderedDict(
        [
            ("1", sum(1 for r in ranks if r == 1)),
            ("2", sum(1 for r in ranks if r == 2)),
            ("3", sum(1 for r in ranks if r == 3)),
            ("4-5", sum(1 for r in ranks if 4 <= r <= 5)),
            ("6-10", sum(1 for r in ranks if 6 <= r <= 10)),
            ("11+", sum(1 for r in ranks if r >= 11)),
        ]
    )
    agreement_by_band = OrderedDict()
    for band in bands:
        subset = [r for r in engine_records if r["band"] == band]
        agreement_by_band[band] = {
            "n": len(subset),
            "top1": rate_summary(sum(1 for r in subset if r["top1"]), len(subset)),
            "top3": rate_summary(sum(1 for r in subset if r["top3"]), len(subset)),
            "chosen_match": rate_summary(
                sum(1 for r in subset if r["chosen_match"]), len(subset)
            ),
            "mean_nll_floor": mean_ci([r["nll"] for r in subset]),
            "zero_prob_rate": rate_summary(
                sum(1 for r in subset if r["zero_prob"]), len(subset)
            ),
        }

    latencies = [r["latency_ms"] for r in engine_records]
    ordered_lat = sorted(latencies)
    latency_by_complexity = []
    for bucket in range(len(COMPLEXITY_LABELS)):
        subset = [r for r in engine_records if complexity_bucket(r["complexity"]) == bucket]
        human_subset = [r for r in human_records if r["complexity_bucket"] == bucket]
        lat_subset = sorted([r["latency_ms"] for r in subset])
        losses = [r["loss_cp"] for r in subset if r["loss_cp"] is not None]
        h_losses = [r["loss_cp"] for r in human_subset if r.get("loss_cp") is not None]
        latency_by_complexity.append(
            {
                "range": COMPLEXITY_LABELS[bucket],
                "n": len(subset),
                "mean_complexity": round(
                    sum(r["complexity"] for r in subset) / len(subset), 4
                )
                if subset
                else None,
                "mean_latency_ms": round(sum(lat_subset) / len(lat_subset), 1)
                if lat_subset
                else None,
                "median_latency_ms": h._median(lat_subset),
                "p90_latency_ms": percentile(lat_subset, 0.9),
                "engine_blunder_rate": rate_summary(
                    sum(1 for loss in losses if loss >= BLUNDER_CP), len(losses)
                ),
                "human_blunder_rate": rate_summary(
                    sum(1 for loss in h_losses if loss >= BLUNDER_CP), len(h_losses)
                ),
            }
        )

    depths = [r["depth"] for r in engine_records if r["depth"] > 0]
    nodes = [r["nodes"] for r in engine_records if r["nodes"] > 0]
    engine_profile = _blunder_profile(engine_bucket_records)
    human_profile = _blunder_profile(human_records)
    result = {
        "schema_version": 1,
        "label": label,
        "slug": slug,
        "config": config,
        "positions_signature": positions_sig,
        "n_positions": n,
        "elapsed_seconds": round(time.time() - started, 1),
        "agreement": {
            "top1": rate_summary(top1_count, n),
            "top3": rate_summary(top3_count, n),
            "chosen_match": rate_summary(chosen_count, n),
            "human_move_in_candidates": rate_summary(found_count, n),
            "by_band": agreement_by_band,
        },
        "decision_distribution": {
            "nll_floor": args.nll_floor,
            "mean_nll_floor": mean_ci(nll_all),
            "mean_nll_finite": mean_ci(nll_finite),
            "finite_nll_count": len(nll_finite),
            "zero_prob": rate_summary(zero_count, n),
            "mean_human_prob": round(
                sum(r["human_prob"] for r in engine_records) / n, 5
            )
            if n
            else None,
            "mean_rank": round(sum(ranks) / len(ranks), 2) if ranks else None,
            "median_rank": h._median(sorted(ranks)) if ranks else None,
            "rank_buckets": rank_buckets,
        },
        "blunder": {
            "threshold_cp": BLUNDER_CP,
            "loss_cap_cp": LOSS_CAP_CP,
            "engine": engine_profile,
            "human": human_profile,
            "paired": _paired_blunder(engine_records, human_records),
            "delta_blunder_rate": {
                "overall": (
                    round(
                        engine_profile["overall"]["blunder_rate"]["rate"]
                        - human_profile["overall"]["blunder_rate"]["rate"],
                        4,
                    )
                    if engine_profile["overall"]["blunder_rate"]["rate"] is not None
                    and human_profile["overall"]["blunder_rate"]["rate"] is not None
                    else None
                )
            },
        },
        "timing": {
            "movetime_ms": args.movetime_ms,
            "latency_ms": {
                "n": len(ordered_lat),
                "mean": round(sum(ordered_lat) / len(ordered_lat), 1)
                if ordered_lat
                else None,
                "median": h._median(ordered_lat),
                "p90": percentile(ordered_lat, 0.9),
                "max": ordered_lat[-1] if ordered_lat else None,
                "mean_ci95": mean_ci(latencies)["ci95"],
            },
            "by_complexity": latency_by_complexity,
        },
        "search": {
            "mean_depth": mean_ci(depths),
            "mean_nodes": mean_ci(nodes),
        },
        "anomalies": {"count": anomaly_count, "samples": anomalies},
        "decision_issue_count": decision_issue_count,
        "positions": engine_records,
    }
    h.write_json(result_path, result)
    sf.save_cache()
    print(
        "%s: top1 %.1f%%, top3 %.1f%%, chosen %.1f%%, blunder %.1f%% (human %.1f%%), NLL %.3f, anomalies %d (%.1fs)"
        % (
            label,
            100.0 * top1_count / n if n else 0.0,
            100.0 * top3_count / n if n else 0.0,
            100.0 * chosen_count / n if n else 0.0,
            100.0 * engine_blunders / len(losses_engine) if losses_engine else float("nan"),
            100.0 * human_blunders / len(human_losses) if human_losses else float("nan"),
            sum(nll_all) / len(nll_all) if nll_all else float("nan"),
            anomaly_count,
            time.time() - started,
        ),
        flush=True,
    )
    return result


def format_eval_summary(payload):
    lines = []
    meta = payload.get("benchmark", {})
    lines.append("Human-move benchmark evaluation")
    if meta:
        lines.append(
            "Positions: %d (%s; seed %s)"
            % (
                meta.get("sampled_total", payload.get("n_positions", 0)),
                ", ".join(
                    "%s: %d" % (b["label"], b["sampled"]) for b in meta.get("bands", [])
                ),
                meta.get("seed"),
            )
        )
        if meta.get("source_url"):
            lines.append("Source: %s (CC0)" % meta["source_url"])
    human = payload.get("human_baseline")
    if human:
        bl = human.get("blunder", {})
        overall = bl.get("overall", {})
        if overall.get("blunder_rate", {}).get("rate") is not None:
            rate = overall["blunder_rate"]
            lines.append(
                "Human blunder rate: %.1f%% (95%% CI %.1f-%.1f%%, n=%d); mean loss %.0f cp (cap %d)"
                % (
                    100.0 * rate["rate"],
                    100.0 * rate["ci95"][0],
                    100.0 * rate["ci95"][1],
                    rate["total"],
                    overall.get("mean_loss_cp") or 0.0,
                    LOSS_CAP_CP,
                )
            )
        sf_ref = human.get("sf_top1_reference")
        if sf_ref and sf_ref.get("rate") is not None:
            lines.append(
                "Stockfish top-1 human agreement: %.1f%% (95%% CI %.1f-%.1f%%)"
                % (
                    100.0 * sf_ref["rate"],
                    100.0 * sf_ref["ci95"][0],
                    100.0 * sf_ref["ci95"][1],
                )
            )
    for result in payload.get("levels", []):
        ag = result["agreement"]
        dd = result["decision_distribution"]
        bl = result["blunder"]
        timing = result["timing"]
        lines.append("")
        lines.append(
            "%s (Level %d, %s; movetime %d ms, Seed %d)"
            % (
                result["label"],
                result["config"]["level"],
                result["config"]["style"],
                result["config"]["movetime_ms"],
                result["config"]["seed"],
            )
        )
        lines.append(
            "  Agreement: top-1 %.1f%% (CI %.1f-%.1f), top-3 %.1f%% (CI %.1f-%.1f), chosen %.1f%%"
            % (
                100.0 * ag["top1"]["rate"] if ag["top1"]["rate"] is not None else float("nan"),
                100.0 * ag["top1"]["ci95"][0] if ag["top1"]["ci95"] else float("nan"),
                100.0 * ag["top1"]["ci95"][1] if ag["top1"]["ci95"] else float("nan"),
                100.0 * ag["top3"]["rate"] if ag["top3"]["rate"] is not None else float("nan"),
                100.0 * ag["top3"]["ci95"][0] if ag["top3"]["ci95"] else float("nan"),
                100.0 * ag["top3"]["ci95"][1] if ag["top3"]["ci95"] else float("nan"),
                100.0 * ag["chosen_match"]["rate"] if ag["chosen_match"]["rate"] is not None else float("nan"),
            )
        )
        mean_nll = dd["mean_nll_floor"]
        lines.append(
            "  Decision: mean NLL %.3f (CI %.3f-%.3f; floor %.0e), zero-prob %.1f%%, finite mean NLL %.3f, median rank %s"
            % (
                mean_nll["mean"] if mean_nll["mean"] is not None else float("nan"),
                mean_nll["ci95"][0] if mean_nll["ci95"] else float("nan"),
                mean_nll["ci95"][1] if mean_nll["ci95"] else float("nan"),
                result["config"]["nll_floor"],
                100.0 * dd["zero_prob"]["rate"] if dd["zero_prob"]["rate"] is not None else float("nan"),
                dd["mean_nll_finite"]["mean"] if dd["mean_nll_finite"]["mean"] is not None else float("nan"),
                dd["median_rank"],
            )
        )
        er = bl["engine"]["overall"]["blunder_rate"]
        hr = bl["human"]["overall"]["blunder_rate"]
        lines.append(
            "  Blunders (>=200cp): engine %.1f%% (CI %.1f-%.1f) vs human %.1f%% (CI %.1f-%.1f); delta %+.1f pp"
            % (
                100.0 * er["rate"] if er["rate"] is not None else float("nan"),
                100.0 * er["ci95"][0] if er["ci95"] else float("nan"),
                100.0 * er["ci95"][1] if er["ci95"] else float("nan"),
                100.0 * hr["rate"] if hr["rate"] is not None else float("nan"),
                100.0 * hr["ci95"][0] if hr["ci95"] else float("nan"),
                100.0 * hr["ci95"][1] if hr["ci95"] else float("nan"),
                100.0 * (bl["delta_blunder_rate"]["overall"] or 0.0),
            )
        )
        for band, group in bl["engine"]["by_band"].items():
            hg = bl["human"]["by_band"].get(band, {})
            er_b = group["blunder_rate"]
            hr_b = hg.get("blunder_rate", {})
            lines.append(
                "    band %s: engine %.1f%% vs human %.1f%% (n=%d)"
                % (
                    band,
                    100.0 * er_b["rate"] if er_b["rate"] is not None else float("nan"),
                    100.0 * hr_b["rate"] if hr_b.get("rate") is not None else float("nan"),
                    group["evaluated"],
                )
            )
        for phase, group in bl["engine"]["by_phase"].items():
            hg = bl["human"]["by_phase"].get(phase, {})
            er_p = group["blunder_rate"]
            hr_p = hg.get("blunder_rate", {})
            lines.append(
                "    phase %s: engine %.1f%% vs human %.1f%% (n=%d)"
                % (
                    phase,
                    100.0 * er_p["rate"] if er_p["rate"] is not None else float("nan"),
                    100.0 * hr_p["rate"] if hr_p.get("rate") is not None else float("nan"),
                    group["evaluated"],
                )
            )
        lat = timing["latency_ms"]
        lines.append(
            "  Timing: latency mean %.1f ms, median %s ms, p90 %s ms; mean depth %.1f, mean nodes %.0f"
            % (
                lat["mean"] if lat["mean"] is not None else float("nan"),
                lat["median"],
                lat["p90"],
                result["search"]["mean_depth"]["mean"] or 0.0,
                result["search"]["mean_nodes"]["mean"] or 0.0,
            )
        )
        for bucket in timing["by_complexity"]:
            if bucket["n"]:
                lines.append(
                    "    complexity %s: n=%d, mean latency %s ms, engine blunder %.1f%%, human %.1f%%"
                    % (
                        bucket["range"],
                        bucket["n"],
                        bucket["mean_latency_ms"],
                        100.0 * bucket["engine_blunder_rate"]["rate"]
                        if bucket["engine_blunder_rate"]["rate"] is not None
                        else float("nan"),
                        100.0 * bucket["human_blunder_rate"]["rate"]
                        if bucket["human_blunder_rate"]["rate"] is not None
                        else float("nan"),
                    )
                )
        lines.append(
            "  Anomalies: %d; decision issues: %d"
            % (result["anomalies"]["count"], result["decision_issue_count"])
        )
    return "\n".join(lines)


def evaluate_benchmark(args):
    if chess is None:
        raise h.HarnessError("evaluate requires python-chess")
    if not os.path.isfile(args.positions):
        raise h.HarnessError("positions file not found: %s" % args.positions)
    with open(args.positions, "r", encoding="utf-8") as handle:
        payload = json.load(handle)
    meta = payload.get("meta", {})
    positions = _limit_positions(payload["positions"], args.max_positions)
    if not positions:
        raise h.HarnessError("benchmark contains no positions")
    os.makedirs(args.out_dir, exist_ok=True)
    levels = []
    for token in args.levels.split(","):
        token = token.strip()
        if not token:
            continue
        try:
            value = int(token)
        except ValueError:
            raise h.HarnessError("invalid --levels value: %r" % token)
        if value < 1 or value > 8:
            raise h.HarnessError("level must be in 1..8, got %d" % value)
        levels.append(value)
    if not levels:
        raise h.HarnessError("at least one level is required")
    styles = []
    for token in args.styles.split(","):
        token = token.strip()
        if not token:
            continue
        match = [s for s in STYLES if s.lower() == token.lower()]
        if not match:
            raise h.HarnessError("invalid --styles value: %r" % token)
        styles.append(match[0])
    if not styles:
        raise h.HarnessError("at least one style is required")
    positions_sig = _positions_signature(positions)
    sf_enabled = not args.no_stockfish and bool(args.stockfish)
    if not sf_enabled and not args.no_stockfish:
        print(
            "evaluate: no --stockfish given; blunder metrics will be skipped",
            file=sys.stderr,
        )
    sf_cache = args.sf_cache or os.path.join(args.out_dir, "sf_cache.json")
    sf = StockfishEvaluator(
        args.stockfish,
        args.sf_depth,
        args.sf_threads,
        args.sf_hash_mb,
        cache_path=sf_cache,
        enabled=sf_enabled,
    )
    try:
        # Human baseline (shared Stockfish reference work).
        human_base_records = []
        for index, pos in enumerate(positions, start=1):
            loss = None
            before = None
            if sf.enabled:
                loss, before, _ = sf.move_loss(pos["fen"], pos["human_move"])
            human_base_records.append(
                {
                    "id": pos["id"],
                    "band": pos["band"],
                    "phase": pos["phase"],
                    "loss_cp": loss,
                    "blunder": loss is not None and loss >= BLUNDER_CP,
                    "sf_bestmove": before.get("bestmove") if before else None,
                    "sf_best_matches_human": bool(
                        before is not None and before.get("bestmove") == pos["human_move"]
                    ),
                }
            )
            if sf.enabled and index % 50 == 0:
                print("  Stockfish human references: %d/%d" % (index, len(positions)), flush=True)
            if sf.enabled and index % 50 == 0:
                sf.save_cache()
        if sf.enabled:
            sf.save_cache()
        sf_matches = sum(1 for r in human_base_records if r["sf_best_matches_human"])
        human_profile = _blunder_profile(human_base_records, include_complexity=False)
        human_blunders = sum(
            1 for r in human_base_records if r["loss_cp"] is not None and r["loss_cp"] >= BLUNDER_CP
        )
        human_evaluated = sum(1 for r in human_base_records if r["loss_cp"] is not None)
        human_baseline = {
            "n_positions": len(positions),
            "n_by_band": dict(Counter(pos["band"] for pos in positions)),
            "n_by_phase": dict(Counter(pos["phase"] for pos in positions)),
            "blunder": human_profile,
            "sf_top1_reference": rate_summary(sf_matches, len(positions))
            if sf.enabled
            else None,
            "human_blunder_ci": rate_summary(human_blunders, human_evaluated),
        }
        results = []
        for level in levels:
            for style in styles:
                result = evaluate_level_style(
                    args,
                    positions,
                    level,
                    style,
                    sf,
                    human_base_records,
                    positions_sig,
                    args.out_dir,
                )
                results.append(result)
        aggregate = {
            "schema_version": 1,
            "benchmark": meta,
            "positions_evaluated": len(positions),
            "stockfish_enabled": sf.enabled,
            "human_baseline": human_baseline,
            "levels": results,
        }
        h.write_json(os.path.join(args.out_dir, "summary_all.json"), aggregate)
        text = format_eval_summary(aggregate)
        with open(os.path.join(args.out_dir, "summary.txt"), "w", encoding="utf-8") as handle:
            handle.write(text + "\n")
        print("\n" + text, flush=True)
    finally:
        sf.close()
    return 0


# ---------------------------------------------------------------------------
# CLI
# ---------------------------------------------------------------------------


def build_parser():
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    sub = parser.add_subparsers(dest="command")

    ext = sub.add_parser("extract", help="extract held-out positions from a CC0 PGN")
    ext.add_argument("--source", required=True, help="local .pgn/.pgn.zst path or HTTP(S) URL")
    ext.add_argument("--out", required=True, help="output JSON path (keep outside the repo)")
    ext.add_argument("--seed", type=int, default=202412)
    ext.add_argument("--per-band", type=int, default=200)
    ext.add_argument("--bands", default="1400:1600,1600:1800")
    ext.add_argument("--min-ply", type=int, default=12)
    ext.add_argument("--max-ply", type=int, default=60)
    ext.add_argument("--max-games", type=int, default=0, help="debug: stop after N games")
    ext.add_argument("--cache", default=None, help="local cache path for URL downloads")
    ext.add_argument("--source-url", default=None, help="metadata URL when reading a local copy")
    ext.add_argument("--quiet", action="store_true")

    ev = sub.add_parser("evaluate", help="evaluate engine levels on a benchmark")
    ev.add_argument("--positions", required=True)
    ev.add_argument("--out-dir", default=os.path.join("results", "human_eval"))
    ev.add_argument("--engine", default=os.path.join("build", "nesolagus.exe"))
    ev.add_argument("--levels", default="6", help="comma-separated levels, e.g. 1,2,3,4,5,6,7,8")
    ev.add_argument("--styles", default="Balanced", help="comma-separated styles")
    ev.add_argument("--movetime-ms", type=int, default=200)
    ev.add_argument("--seed", type=int, default=12345)
    ev.add_argument("--hash-mb", type=int, default=8)
    ev.add_argument("--move-overhead-ms", type=int, default=30)
    ev.add_argument("--nll-floor", type=float, default=0.001)
    ev.add_argument("--stockfish", default=None, help="Stockfish executable for reference blunder metrics")
    ev.add_argument("--sf-depth", type=int, default=10)
    ev.add_argument("--sf-threads", type=int, default=1)
    ev.add_argument("--sf-hash-mb", type=int, default=16)
    ev.add_argument("--sf-cache", default=None)
    ev.add_argument("--no-stockfish", action="store_true", help="skip Stockfish blunder metrics")
    ev.add_argument("--max-positions", type=int, default=0)
    ev.add_argument("--resume", action="store_true", help="reuse per-level JSON if config matches")
    ev.add_argument("--quiet", action="store_true")
    return parser


def main(argv=None):
    parser = build_parser()
    args = parser.parse_args(argv)
    if args.command == "extract":
        try:
            return extract_positions(args)
        except h.HarnessError as exc:
            print("human_eval extract: error: %s" % exc, file=sys.stderr)
            return 2
    if args.command == "evaluate":
        try:
            if args.movetime_ms <= 0:
                raise h.HarnessError("--movetime-ms must be positive")
            if not (args.nll_floor > 0.0):
                raise h.HarnessError("--nll-floor must be positive")
            return evaluate_benchmark(args)
        except h.HarnessError as exc:
            print("human_eval evaluate: error: %s" % exc, file=sys.stderr)
            return 2
    parser.print_help()
    return 2


if __name__ == "__main__":
    sys.exit(main())
