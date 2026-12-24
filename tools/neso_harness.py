#!/usr/bin/env python3
"""Shared dev-only helpers for the Nesolagus match and self-play harnesses.

Requires Python 3.7+ and the standard library only. `cutechess-cli` is an
external development dependency; nothing here is shipped in the engine binary.
"""

import hashlib
import math
import os
import queue
import re
import shlex
import shutil
import subprocess
import sys
import threading
import time
from collections import Counter, OrderedDict
from dataclasses import dataclass, field


class HarnessError(Exception):
    """User-facing harness configuration or runtime error."""


@dataclass
class EngineSpec:
    name: str
    cmd: str
    options: list = field(default_factory=list)
    args: list = field(default_factory=list)
    # `options` is a list of (UCI option name, value) pairs; `args` is the
    # command-line argument list for the executable (dev anchors need it).


@dataclass
class PgnGame:
    headers: dict
    moves: list
    first_move: object
    termination: str


def file_sha256(path):
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        while True:
            chunk = handle.read(1024 * 1024)
            if not chunk:
                break
            digest.update(chunk)
    return digest.hexdigest()


def file_fingerprint(path):
    """Return a JSON-safe identity for an existing file, or None."""
    if not path or not os.path.isfile(path):
        return None
    absolute = os.path.abspath(path)
    return {
        "path": absolute,
        "size": os.path.getsize(absolute),
        "sha256": file_sha256(absolute),
    }


def _engine_spec_dir(spec):
    for key, value in spec.options:
        if key.lower() == "dir" and value:
            return value
    return None


def _resolve_spec_file(value, base_dir, search_path=False):
    """Resolve an EngineSpec cmd/arg that names an existing file."""
    if not value:
        return None
    candidates = []
    if os.path.isabs(value):
        candidates.append(value)
    else:
        if base_dir:
            candidates.append(os.path.join(base_dir, value))
        candidates.append(os.path.join(os.getcwd(), value))
    for candidate in candidates:
        if os.path.isfile(candidate):
            return candidate
    if search_path and not os.path.dirname(value):
        return shutil.which(value)
    return None


def engine_spec_fingerprint(spec):
    """Serialize an EngineSpec plus the identity of files it references."""
    files = {}
    base_dir = _engine_spec_dir(spec)
    references = [(spec.cmd, True)] + [(arg, False) for arg in spec.args]
    for value, search_path in references:
        resolved = _resolve_spec_file(value, base_dir, search_path)
        fingerprint = file_fingerprint(resolved)
        if fingerprint is not None:
            files[fingerprint["path"]] = {
                "size": fingerprint["size"],
                "sha256": fingerprint["sha256"],
            }
    return {
        "name": spec.name,
        "cmd": spec.cmd,
        "options": [list(option) for option in spec.options],
        "args": list(spec.args),
        "files": files,
    }


ENGINE_NAME_RE = re.compile(r"^[^\s;(),]+$")
LOG_LINE_RE = re.compile(r"^\s*(\d+)\s+([<>])\s*(.*?)\((\d+)\):\s?(.*)$")
ANOMALY_RE = re.compile(
    r"illegal move|loses on time|time forfeit|disconnected|disconnect|"
    r"no response|stalled|terminated|crash|error:|warning:",
    re.I,
)
EVAL_COMMENT_RE = re.compile(r"^[+-]?(?:\d+(?:\.\d+)?|M\d+)/\d+\s+\d+(?:\.\d+)?s$")


# ---------------------------------------------------------------------------
# Engine specs and cutechess-cli invocation
# ---------------------------------------------------------------------------


def parse_engine_spec(text):
    """Parse NAME;CMD[;OPT=VAL,...] into an EngineSpec.

    The special option key `args` supplies command-line arguments for the
    executable instead of a UCI option, e.g. ``Anchor;python;args=anchor.py
    --mode random``. Use shell-style quoting inside `args` for paths with
    spaces.
    """
    parts = [part.strip() for part in text.split(";")]
    if len(parts) not in (2, 3) or not parts[0] or not parts[1]:
        raise HarnessError(
            "engine spec must be NAME;CMD[;OPT=VAL,OPT=VAL], got: %r" % text
        )
    name, cmd = parts[0], parts[1]
    if not ENGINE_NAME_RE.match(name):
        raise HarnessError(
            "engine name %r cannot contain whitespace, ';', '(', ')' or ','" % name
        )
    options = []
    args = []
    if len(parts) == 3 and parts[2]:
        for pair in parts[2].split(","):
            pair = pair.strip()
            if not pair:
                continue
            if "=" not in pair:
                raise HarnessError("engine option must be KEY=VALUE, got: %r" % pair)
            key, value = pair.split("=", 1)
            key = key.strip()
            value = value.strip()
            if key.lower() == "args":
                args = shlex.split(value)
                continue
            if key.lower().startswith("option."):
                key = key[len("option."):]
            if not key:
                raise HarnessError("empty engine option name in: %r" % pair)
            options.append((key, value))
    return EngineSpec(name=name, cmd=cmd, options=options, args=args)


def find_cutechess(explicit=None):
    """Resolve cutechess-cli from an explicit path, CUTECHESS_CLI, or PATH."""
    candidates = []
    if explicit:
        candidates.append(explicit)
    env = os.environ.get("CUTECHESS_CLI")
    if env:
        candidates.append(env)
    which = shutil.which("cutechess-cli")
    if which:
        candidates.append(which)
    for candidate in candidates:
        if candidate and os.path.isfile(candidate):
            return os.path.abspath(candidate)
    raise HarnessError(
        "cutechess-cli not found; pass --cutechess PATH or set CUTECHESS_CLI"
    )


def _cutechess_value(text):
    """Quote a cutechess-cli option value that contains whitespace."""
    if re.search(r"\s", text):
        return '"%s"' % text
    return text


def build_cutechess_command(
    cutechess,
    engines,
    tc,
    games,
    pgn_path,
    maxmoves=120,
    concurrency=1,
    tournament=None,
    seeds=None,
    srand=None,
    extra_args=None,
    repeat=False,
):
    cmd = [cutechess]
    for spec in engines:
        cmd += [
            "-engine",
            "name=%s" % spec.name,
            "cmd=%s" % _cutechess_value(spec.cmd),
            "proto=uci",
        ]
        for arg in spec.args:
            cmd.append("arg=%s" % _cutechess_value(arg))
        for key, value in spec.options:
            if key.lower() == "dir":
                cmd.append("dir=%s" % _cutechess_value(value))
            else:
                cmd.append("option.%s=%s" % (key, _cutechess_value(value)))
    cmd += ["-each", tc if tc.startswith("tc=") else "tc=%s" % tc]
    if tournament:
        cmd += ["-tournament", tournament]
        if seeds is not None:
            cmd += ["-seeds", str(seeds)]
    cmd += [
        "-games",
        str(games),
        "-maxmoves",
        str(maxmoves),
        "-concurrency",
        str(concurrency),
        "-recover",
        "-debug",
        "all",
    ]
    if repeat:
        cmd.append("-repeat")
    if srand is not None:
        cmd += ["-srand", str(srand)]
    cmd += ["-pgnout", pgn_path]
    if extra_args:
        cmd += list(extra_args)
    return cmd


def run_cutechess(command, log_path, verbose=True):
    """Run cutechess-cli, stream its output to log_path and return exit code."""
    with open(log_path, "w", encoding="utf-8") as log:
        proc = subprocess.Popen(
            command,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            universal_newlines=True,
            encoding="utf-8",
            errors="replace",
        )
        assert proc.stdout is not None
        for line in proc.stdout:
            log.write(line)
            if verbose and line.startswith(
                ("Finished game", "Score of", "Finished match")
            ):
                print(line.rstrip(), flush=True)
        return proc.wait()


# ---------------------------------------------------------------------------
# Direct UCI process driver (used for deterministic fixed-limit self-play and
# per-position human-benchmark evaluation)
# ---------------------------------------------------------------------------

class UciProcess:
    """A persistent UCI engine process with timeouts and transcript capture."""

    def __init__(self, spec, debug=True, handshake_timeout=20.0):
        self.spec = spec
        self.transcript = []
        self._closed = False
        cmd = [spec.cmd] + list(spec.args)
        try:
            self.proc = subprocess.Popen(
                cmd,
                stdin=subprocess.PIPE,
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                universal_newlines=True,
                encoding="utf-8",
                errors="replace",
                bufsize=1,
            )
        except OSError as exc:
            raise HarnessError(
                "could not start engine %s (%s): %s" % (spec.name, spec.cmd, exc)
            )
        self._queue = queue.Queue()
        self._reader = threading.Thread(target=self._read_stdout, daemon=True)
        self._reader.start()
        try:
            self.send("uci")
            self.read_until(
                lambda line: line.strip() == "uciok",
                handshake_timeout,
                "uciok from %s" % spec.name,
            )
            if debug:
                self.send("debug on")
            for key, value in spec.options:
                self.send("setoption name %s value %s" % (key, value))
            self.send("isready")
            self.read_until(
                lambda line: line.strip() == "readyok",
                handshake_timeout,
                "readyok from %s" % spec.name,
            )
        except Exception:
            self.quit()
            raise

    def _read_stdout(self):
        try:
            for line in self.proc.stdout:
                self._queue.put(line.rstrip("\r\n"))
        except Exception as exc:  # pragma: no cover - defensive reader path
            self._queue.put("Exception reading engine stdout: %s" % exc)
        finally:
            self._queue.put(None)

    def send(self, line):
        if self._closed or self.proc.poll() is not None:
            raise HarnessError("engine %s is not running" % self.spec.name)
        self.transcript.append("> " + line)
        try:
            self.proc.stdin.write(line + "\n")
            self.proc.stdin.flush()
        except OSError as exc:
            raise HarnessError(
                "failed writing to engine %s: %s" % (self.spec.name, exc)
            )

    def read_until(self, predicate, timeout, description):
        """Read lines until predicate(line) is true; return all lines read."""
        deadline = time.monotonic() + timeout
        collected = []
        while True:
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise HarnessError(
                    "timeout after %.1fs waiting for %s" % (timeout, description)
                )
            try:
                item = self._queue.get(timeout=remaining)
            except queue.Empty:
                raise HarnessError(
                    "timeout after %.1fs waiting for %s" % (timeout, description)
                )
            if item is None:
                code = self.proc.poll()
                raise HarnessError(
                    "engine %s exited while waiting for %s (exit %s)"
                    % (self.spec.name, description, code)
                )
            self.transcript.append("< " + item)
            collected.append(item)
            if predicate(item):
                return collected

    def command(self, line, expect=None, timeout=20.0):
        """Send one command and optionally collect until `expect` matches."""
        self.send(line)
        if expect is None:
            return []
        return self.read_until(expect, timeout, "%s from %s" % (line.split()[0], self.spec.name))

    def quit(self):
        if self._closed:
            return
        try:
            if self.proc.poll() is None:
                self.transcript.append("> quit")
                self.proc.stdin.write("quit\n")
                self.proc.stdin.flush()
        except OSError:
            pass
        try:
            self.proc.wait(timeout=5.0)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            try:
                self.proc.wait(timeout=5.0)
            except subprocess.TimeoutExpired:
                pass
        self._closed = True

    def __enter__(self):
        return self

    def __exit__(self, exc_type, exc, tb):
        self.quit()
        return False


# ---------------------------------------------------------------------------
# PGN parsing
# ---------------------------------------------------------------------------


def read_text_auto(path):
    """Read UTF-8/UTF-16 text, normalizing newlines."""
    with open(path, "rb") as handle:
        raw = handle.read()
    if raw.startswith(b"\xff\xfe") or raw.startswith(b"\xfe\xff"):
        text = raw.decode("utf-16", errors="replace")
    elif raw.startswith(b"\xef\xbb\xbf"):
        text = raw.decode("utf-8-sig", errors="replace")
    else:
        text = raw.decode("utf-8", errors="replace")
    return text.replace("\r\n", "\n").replace("\r", "\n")


def _termination_reason(headers, comments):
    for comment in reversed(comments):
        comment = comment.strip()
        if not comment:
            continue
        if "," in comment:
            tail = comment.rsplit(",", 1)[1].strip()
            if tail:
                return tail
        if EVAL_COMMENT_RE.match(comment):
            continue
        return comment
    return headers.get("Termination", "")


def parse_pgn(text):
    """Parse cutechess-cli PGN text into PgnGame records."""
    text = text.replace("\r\n", "\n").replace("\r", "\n").strip()
    if not text:
        return []
    blocks = re.split(r'\n\s*\n(?=\[Event\s+"[^"]*"\])', text)
    games = []
    for block in blocks:
        if not block.strip():
            continue
        headers = OrderedDict()
        body_lines = []
        for line in block.splitlines():
            stripped = line.strip()
            if not stripped:
                continue
            if not body_lines and stripped.startswith("["):
                match = re.match(r'^\[(\w+)\s+"(.*)"\]$', stripped)
                if match:
                    headers[match.group(1)] = match.group(2)
                    continue
            body_lines.append(line)
        body = "\n".join(body_lines)
        comments = re.findall(r"\{([^{}]*)\}", body)
        clean = re.sub(r"\{[^{}]*\}", " ", body)
        moves = []
        for token in clean.split():
            if token in ("1-0", "0-1", "1/2-1/2", "*"):
                continue
            token = re.sub(r"^\d+\.(?:\.\.)?", "", token)
            if not token or token in ("1-0", "0-1", "1/2-1/2", "*"):
                continue
            moves.append(token)
        games.append(
            PgnGame(
                headers=dict(headers),
                moves=moves,
                first_move=moves[0] if moves else None,
                termination=_termination_reason(headers, comments),
            )
        )
    return games


# ---------------------------------------------------------------------------
# Decision-log parsing
# ---------------------------------------------------------------------------


def parse_decision(text):
    """Parse one `info string decision ...` payload (including candidates)."""
    marker = "decision "
    pos = text.find(marker)
    if pos >= 0:
        text = text[pos + len(marker):]
    cand_marker = " candidates=["
    if cand_marker not in text:
        raise ValueError("missing candidates=[...]")
    head, tail = text.split(cand_marker, 1)
    if "]" not in tail:
        raise ValueError("unterminated candidate list")
    cand_text = tail.split("]", 1)[0]
    decision = {}
    string_fields = {"move", "best", "style"}
    for token in head.split():
        if "=" not in token:
            raise ValueError("malformed decision field %r" % token)
        key, value = token.split("=", 1)
        if key in string_fields:
            decision[key] = value
        else:
            try:
                decision[key] = int(value)
            except ValueError:
                try:
                    decision[key] = float(value)
                except ValueError:
                    decision[key] = value
    candidates = []
    for item in cand_text.split(";"):
        item = item.strip()
        if not item:
            continue
        if ":" not in item:
            raise ValueError("malformed candidate %r" % item)
        move, rest = item.split(":", 1)
        parts = rest.split(",")
        if len(parts) != 7:
            raise ValueError("candidate needs 7 fields: %r" % item)
        try:
            candidates.append(
                {
                    "move": move,
                    "deep": int(parts[0]),
                    "shallow": int(parts[1]),
                    "style_bias": int(parts[2]),
                    "noise": int(parts[3]),
                    "perceived": int(parts[4]),
                    "probability": float(parts[5]),
                    "flags": parts[6],
                }
            )
        except ValueError:
            raise ValueError("non-numeric candidate field in %r" % item)
    if not candidates:
        raise ValueError("empty candidate list")
    decision["candidates"] = candidates
    return decision


def validate_decision(decision):
    """Return a list of probability/flag consistency issues."""
    issues = []
    candidates = decision.get("candidates", [])
    chosen = [cand for cand in candidates if "C" in cand["flags"]]
    if len(chosen) != 1:
        issues.append("expected exactly one chosen candidate, got %d" % len(chosen))
    elif chosen[0]["move"] != decision.get("move"):
        issues.append("chosen candidate does not match move field")
    book = decision.get("book") == 1
    fallback = decision.get("fallback") == 1
    total = sum(cand["probability"] for cand in candidates)
    if book or fallback:
        if len(candidates) != 1:
            issues.append("single-candidate decision has %d candidates" % len(candidates))
        elif abs(candidates[0]["probability"] - 1.0) > 1e-9:
            issues.append("single-candidate probability is not 1.0")
    else:
        tolerance = 0.0005 * len(candidates) + 0.005
        if abs(total - 1.0) > tolerance:
            issues.append("candidate probabilities sum to %.3f" % total)
        if chosen and chosen[0]["probability"] <= 0.0:
            issues.append("chosen candidate has non-positive probability")
    return issues


def _side_from_position(msg):
    tokens = msg.split()
    if len(tokens) >= 2 and tokens[1] == "startpos":
        if "moves" in tokens:
            plies = len(tokens) - tokens.index("moves") - 1
        else:
            plies = 0
        return "w" if plies % 2 == 0 else "b"
    if len(tokens) >= 4 and tokens[1] == "fen":
        side = tokens[3].lower()
        if side in ("w", "b"):
            return side
    return None


def _percentile(sorted_values, quantile):
    if not sorted_values:
        return None
    index = int(round((len(sorted_values) - 1) * quantile))
    return sorted_values[index]


def _median(sorted_values):
    if not sorted_values:
        return None
    size = len(sorted_values)
    mid = size // 2
    if size % 2:
        return float(sorted_values[mid])
    return (sorted_values[mid - 1] + sorted_values[mid]) / 2.0


def complexity_bucket(value):
    """Map a complexity score to one of five buckets (clamped to [0, 1])."""
    try:
        v = float(value)
    except (TypeError, ValueError):
        v = 0.0
    if not (v > 0.0):
        v = 0.0
    if v > 1.0:
        v = 1.0
    return min(4, int(v * 5.0))


def timing_buckets(events):
    """Bucket (complexity, latency_ms) pairs into five complexity bands."""
    bins = [[] for _ in range(5)]
    for complexity, latency in events:
        bins[complexity_bucket(complexity)].append(float(latency))
    labels = [
        "[0.0,0.2)",
        "[0.2,0.4)",
        "[0.4,0.6)",
        "[0.6,0.8)",
        "[0.8,1.0]",
    ]
    out = []
    for label, values in zip(labels, bins):
        ordered = sorted(values)
        out.append(
            {
                "range": label,
                "count": len(ordered),
                "mean_latency_ms": (
                    round(sum(ordered) / len(ordered), 1) if ordered else None
                ),
                "median_latency_ms": _median(ordered),
                "p90_latency_ms": _percentile(ordered, 0.9),
            }
        )
    return out


def _solve_linear(matrix, rhs):
    """Solve matrix * x = rhs by Gaussian elimination with partial pivoting."""
    n = len(rhs)
    aug = [list(matrix[row]) + [rhs[row]] for row in range(n)]
    for col in range(n):
        pivot = max(range(col, n), key=lambda row: abs(aug[row][col]))
        if abs(aug[pivot][col]) < 1e-15:
            return None
        if pivot != col:
            aug[col], aug[pivot] = aug[pivot], aug[col]
        scale = aug[col][col]
        for row in range(col + 1, n):
            factor = aug[row][col] / scale
            if factor == 0.0:
                continue
            for k in range(col, n + 1):
                aug[row][k] -= factor * aug[col][k]
    result = [0.0] * n
    for row in range(n - 1, -1, -1):
        value = aug[row][n]
        for col in range(row + 1, n):
            value -= aug[row][col] * result[col]
        result[row] = value / aug[row][row]
    return result


def fit_ratings(names, pair_points):
    """Fit mean-zero logistic Elo ratings from pair game counts and scores.

    pair_points maps canonical (a, b) with a < b to (games, score_of_a).
    Draws count as half a point. Returns (ratings, converged).
    """
    n = len(names)
    if n < 2:
        return {}, True
    index = {name: i for i, name in enumerate(names)}
    counts = [[0] * n for _ in range(n)]
    scores = [[0.0] * n for _ in range(n)]
    for (a, b), (games, score_a) in pair_points.items():
        if a not in index or b not in index:
            continue
        i, j = index[a], index[b]
        counts[i][j] += games
        counts[j][i] += games
        scores[i][j] += score_a
        scores[j][i] += games - score_a
    if not any(counts[i][j] for i in range(n) for j in range(n)):
        return {name: 0.0 for name in names}, True
    ratings = [0.0] * n
    k = math.log(10.0) / 400.0
    ridge = 1e-9
    converged = False
    for _ in range(200):
        grad = [0.0] * n
        hessian = [[0.0] * n for _ in range(n)]
        for i in range(n):
            for j in range(i + 1, n):
                games = counts[i][j]
                if not games:
                    continue
                x = k * (ratings[i] - ratings[j])
                if x >= 0:
                    p = 1.0 / (1.0 + math.exp(-x))
                else:
                    exp_x = math.exp(x)
                    p = exp_x / (1.0 + exp_x)
                diff = scores[i][j] - games * p
                grad[i] += diff * k
                grad[j] -= diff * k
                weight = games * p * (1.0 - p) * k * k
                hessian[i][i] += weight
                hessian[j][j] += weight
                hessian[i][j] -= weight
                hessian[j][i] -= weight
        m = n - 1
        sub_matrix = [
            [hessian[i][j] + (ridge if i == j else 0.0) for j in range(m)]
            for i in range(m)
        ]
        delta = _solve_linear(sub_matrix, grad[:m])
        if delta is None:
            break
        for i in range(m):
            ratings[i] += delta[i]
        ratings[n - 1] = 0.0
        shift = sum(ratings) / n
        ratings = [value - shift for value in ratings]
        if max(abs(value) for value in delta) < 1e-8:
            converged = True
            break
    return {names[i]: round(ratings[i], 1) for i in range(n)}, converged


def pair_elo(order, engines):
    """Elo difference + 95% Wald CI for a two-engine score summary."""
    if len(order) != 2:
        return None
    a, b = order
    if a not in engines or b not in engines:
        return None
    st = engines[a]
    if st["games"] <= 0 or engines[b]["games"] <= 0:
        return None
    n = st["games"]
    score = st["score"]
    p = score / n
    elo_value = None
    if 0.0 < p < 1.0:
        elo_value = -400.0 * math.log10(1.0 / p - 1.0)
    ci = None
    if n > 1:
        w, d, l = st["wins"], st["draws"], st["losses"]
        variance = (w * 1.0 + d * 0.25 + l * 0.0) / n - p * p
        variance *= n / (n - 1.0)
        se_mean = math.sqrt(max(variance, 0.0) / n)
        if 0.0 < p < 1.0 and se_mean > 0.0:
            slope = 400.0 / (math.log(10.0) * p * (1.0 - p))
            ci = 1.96 * slope * se_mean
    return {
        "engine_a": a,
        "engine_b": b,
        "score_a": round(score, 2),
        "games": n,
        "score_pct": round(100.0 * p, 1),
        "elo_diff": round(elo_value, 1) if elo_value is not None else None,
        "elo_ci95": round(ci, 1) if ci is not None else None,
    }


def analyze_match(pgn_text, log_text, engine_order=None):
    """Analyze PGN and debug-log text into a JSON-serializable summary."""
    games = parse_pgn(pgn_text)
    results = Counter()
    reasons = Counter()
    first_moves = Counter()
    openings = Counter()
    ecos = Counter()
    engine_table = OrderedDict()
    pair_points = {}

    def ensure_engine(name):
        if name not in engine_table:
            engine_table[name] = {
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
        return engine_table[name]

    def add_result(engine, outcome):
        st = ensure_engine(engine)
        st["games"] += 1
        if outcome == 1.0:
            st["wins"] += 1
        elif outcome == 0.5:
            st["draws"] += 1
        else:
            st["losses"] += 1
        st["score"] += outcome

    for game in games:
        headers = game.headers
        white = headers.get("White", "?")
        black = headers.get("Black", "?")
        result = headers.get("Result", "*")
        results[result] += 1
        reasons[game.termination or "unknown"] += 1
        if game.first_move:
            first_moves[game.first_move] += 1
        openings[headers.get("Opening", "(none)")] += 1
        ecos[headers.get("ECO", "(none)")] += 1
        ensure_engine(white)
        ensure_engine(black)
        if result == "1-0":
            white_score, black_score = 1.0, 0.0
        elif result == "0-1":
            white_score, black_score = 0.0, 1.0
        elif result == "1/2-1/2":
            white_score = black_score = 0.5
        else:
            continue
        add_result(white, white_score)
        add_result(black, black_score)
        if white != black:
            first, second = sorted((white, black))
            score_first = white_score if white == first else black_score
            entry = pair_points.setdefault((first, second), [0, 0.0])
            entry[0] += 1
            entry[1] += score_first

    decisions_total = 0
    book_total = 0
    mistakes_total = 0
    locks_total = 0
    fallbacks_total = 0
    issues = []
    issue_count = 0
    anomalies = []
    latencies = []
    margins = []
    worst_margin = None
    pending = {}
    pending_decision = {}
    seat_side = {}
    complexity_latency = []

    def record_anomaly(line):
        if len(anomalies) < 12:
            anomalies.append(line.strip())

    anomaly_count = 0
    for raw in log_text.splitlines():
        line = raw.rstrip()
        if ANOMALY_RE.search(line):
            anomaly_count += 1
            record_anomaly(line)
        match = LOG_LINE_RE.match(line)
        if not match:
            continue
        timestamp = int(match.group(1))
        direction = match.group(2)
        name = match.group(3).strip()
        seat = int(match.group(4))
        msg = match.group(5).strip()
        key = (name, seat)
        if direction == ">":
            if msg.startswith("position "):
                side = _side_from_position(msg)
                if side:
                    seat_side[key] = side
            elif msg == "go" or msg.startswith("go "):
                own_clock = None
                side = seat_side.get(key)
                if side == "w":
                    clock_match = re.search(r"\bwtime (-?\d+)", msg)
                elif side == "b":
                    clock_match = re.search(r"\bbtime (-?\d+)", msg)
                else:
                    clock_match = None
                if clock_match:
                    own_clock = int(clock_match.group(1))
                pending[key] = (timestamp, own_clock)
                pending_decision.pop(key, None)
        else:
            if msg.startswith("bestmove"):
                decision_info = pending_decision.pop(key, None)
                if key in pending:
                    start_ts, own_clock = pending.pop(key)
                    latency = timestamp - start_ts
                    latencies.append(latency)
                    if decision_info is not None and not decision_info.get("book"):
                        complexity_latency.append(
                            (decision_info.get("complexity", 0.0), latency)
                        )
                    if own_clock is not None:
                        margin = own_clock - latency
                        margins.append(margin)
                        if worst_margin is None or margin < worst_margin[0]:
                            worst_margin = (margin, own_clock, latency)
            elif "info string decision " in msg:
                ensure_engine(name)
                decisions_total += 1
                st = engine_table[name]
                st["decisions"] += 1
                try:
                    decision = parse_decision(msg)
                    decision_issues = validate_decision(decision)
                except ValueError as exc:
                    decision = None
                    decision_issues = ["parse error: %s" % exc]
                if decision is not None:
                    pending_decision[key] = {
                        "complexity": decision.get("complexity", 0.0),
                        "book": decision.get("book") == 1,
                    }
                    if decision.get("book") == 1:
                        book_total += 1
                        st["book"] += 1
                    if decision.get("mistake") == 1:
                        mistakes_total += 1
                        st["mistakes"] += 1
                    if decision.get("mate_lock") == 1:
                        locks_total += 1
                        st["mate_locks"] += 1
                    if decision.get("fallback") == 1:
                        fallbacks_total += 1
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
                for issue in decision_issues:
                    st["issues"] += 1
                    issue_count += 1
                    if len(issues) < 20:
                        issues.append("%s: %s" % (name, issue))

    for reason in reasons:
        if re.search(r"time forfeit|illegal move|disconnect", reason, re.I):
            anomaly_count += 1
            if len(anomalies) < 12:
                anomalies.append("PGN termination: %s" % reason)

    # Order engines predictably, adding decision-only names at the end.
    order = []
    if engine_order:
        for name in engine_order:
            if name in engine_table and name not in order:
                order.append(name)
    for name in engine_table:
        if name not in order:
            order.append(name)
    for name in order:
        ensure_engine(name)

    for name, st in engine_table.items():
        count = st["decisions"]
        st["complexity_mean"] = (
            round(st["complexity_sum"] / count, 3) if count else 0.0
        )
        st["pressure_mean"] = (
            round(st["pressure_sum"] / count, 3) if count else 0.0
        )
        candidate_count = st["candidate_count"]
        st["style_bias_abs_mean"] = (
            round(st["style_bias_abs_sum"] / candidate_count, 2)
            if candidate_count
            else 0.0
        )
        st["noise_abs_mean"] = (
            round(st["noise_abs_sum"] / candidate_count, 2)
            if candidate_count
            else 0.0
        )
        for key in (
            "complexity_sum",
            "pressure_sum",
            "style_bias_abs_sum",
            "noise_abs_sum",
        ):
            del st[key]
        st["score"] = round(st["score"], 2)

    sorted_latencies = sorted(latencies)
    sorted_margins = sorted(margins)
    latency_stats = {
        "count": len(latencies),
        "min": sorted_latencies[0] if sorted_latencies else None,
        "median": _median(sorted_latencies),
        "p90": _percentile(sorted_latencies, 0.9),
        "max": sorted_latencies[-1] if sorted_latencies else None,
    }
    margin_stats = {
        "count": len(margins),
        "min": sorted_margins[0] if sorted_margins else None,
        "median": _median(sorted_margins),
        "worst": (
            {
                "margin_ms": worst_margin[0],
                "available_ms": worst_margin[1],
                "latency_ms": worst_margin[2],
            }
            if worst_margin
            else None
        ),
    }

    ratings, ratings_converged = fit_ratings(order, pair_points)
    elo = pair_elo(order, engine_table)

    return {
        "games": len(games),
        "results": dict(results),
        "reasons": dict(reasons),
        "engines": {name: engine_table[name] for name in order},
        "engine_order": order,
        "elo": elo,
        "ratings": ratings,
        "ratings_converged": ratings_converged,
        "pair_points": [
            {
                "a": a,
                "b": b,
                "games": games_count,
                "score_a": round(score_a, 2),
            }
            for (a, b), (games_count, score_a) in sorted(pair_points.items())
        ],
        "decisions": {
            "total": decisions_total,
            "book": book_total,
            "mistakes": mistakes_total,
            "mate_locks": locks_total,
            "fallbacks": fallbacks_total,
            "probability_issues": issue_count,
            "probability_issue_samples": issues,
        },
        "latency_ms": latency_stats,
        "margin_ms": margin_stats,
        "latency_samples_ms": latencies,
        "margin_samples_ms": margins,
        "timing_by_complexity": timing_buckets(complexity_latency),
        "first_moves": dict(first_moves),
        "openings": dict(openings),
        "ecos": dict(ecos),
        "anomalies": {"count": anomaly_count, "samples": anomalies},
    }


def _format_counter(counter, limit=8):
    items = sorted(counter.items(), key=lambda item: (-item[1], str(item[0])))
    shown = ["%s x%d" % (key, value) for key, value in items[:limit]]
    if len(items) > limit:
        shown.append("... (%d more)" % (len(items) - limit))
    return ", ".join(shown) if shown else "(none)"


def format_summary(summary, title=None):
    """Render a compact human-readable match summary."""
    lines = []
    if title:
        lines.append(title)
    lines.append("Games: %d  Results: %s" % (summary["games"], summary["results"]))
    lines.append("Terminations: %s" % _format_counter(summary["reasons"], 10))
    engines = summary["engine_order"]
    max_name = max([len(name) for name in engines] + [4])
    header = "  %-*s %5s %3s %3s %3s %7s %9s %5s %5s %6s %9s" % (
        max_name,
        "Engine",
        "Games",
        "W",
        "D",
        "L",
        "Score%",
        "Decisions",
        "Book",
        "Mist",
        "Locks",
        "Fallbacks",
    )
    lines.append(header)
    for name in engines:
        st = summary["engines"][name]
        pct = 100.0 * st["score"] / st["games"] if st["games"] else 0.0
        lines.append(
            "  %-*s %5d %3d %3d %3d %7.1f %9d %5d %5d %6d %9d"
            % (
                max_name,
                name,
                st["games"],
                st["wins"],
                st["draws"],
                st["losses"],
                pct,
                st["decisions"],
                st["book"],
                st["mistakes"],
                st["mate_locks"],
                st["fallbacks"],
            )
        )
    elo = summary.get("elo")
    if elo:
        if elo["elo_diff"] is not None:
            ci = (
                " +/- %.1f" % elo["elo_ci95"]
                if elo["elo_ci95"] is not None
                else ""
            )
            lines.append(
                "Score: %s %.2f-%.2f %s (%.1f%%)  Elo: %+.1f%s"
                % (
                    elo["engine_a"],
                    elo["score_a"],
                    elo["games"] - elo["score_a"],
                    elo["engine_b"],
                    elo["score_pct"],
                    elo["elo_diff"],
                    ci,
                )
            )
        else:
            lines.append(
                "Score: %s %.2f-%.2f %s (%.1f%%)  Elo: undetermined (extreme score)"
                % (
                    elo["engine_a"],
                    elo["score_a"],
                    elo["games"] - elo["score_a"],
                    elo["engine_b"],
                    elo["score_pct"],
                )
            )
    if len(engines) > 2 or not elo:
        ratings = summary.get("ratings", {})
        if len(ratings) > 1:
            lines.append(
                "Ratings (logistic MLE, mean 0%s): %s"
                % (
                    "" if summary.get("ratings_converged", True) else ", not converged",
                    ", ".join(
                        "%s %+.1f" % (name, ratings[name]) for name in engines
                    ),
                )
            )
    dec = summary["decisions"]
    lines.append(
        "Decisions: %d total; book %d, mistakes %d, mate locks %d, fallbacks %d; probability issues %d"
        % (
            dec["total"],
            dec["book"],
            dec["mistakes"],
            dec["mate_locks"],
            dec["fallbacks"],
            dec["probability_issues"],
        )
    )
    style_parts = []
    for name in engines:
        st = summary["engines"][name]
        if st.get("style_bias_abs_mean", 0.0) or st.get("noise_abs_mean", 0.0):
            style_parts.append(
                "%s: |bias| %.1f cp, |noise| %.1f cp"
                % (name, st["style_bias_abs_mean"], st["noise_abs_mean"])
            )
    if style_parts:
        lines.append("Mean candidate style/noise: " + "; ".join(style_parts))
    lat = summary["latency_ms"]
    if lat["count"]:
        lines.append(
            "Move latency: median %s ms, p90 %s ms, max %s ms (n=%d)"
            % (lat["median"], lat["p90"], lat["max"], lat["count"])
        )
    worst = summary["margin_ms"]["worst"]
    if worst:
        lines.append(
            "Worst own-clock margin: %d ms (available %d, latency %d)"
            % (
                worst["margin_ms"],
                worst["available_ms"],
                worst["latency_ms"],
            )
        )
    lines.append("First moves: %s" % _format_counter(summary["first_moves"], 10))
    if summary["ecos"]:
        lines.append(
            "Opening variety: %d names / %d ECO codes"
            % (len(summary["openings"]), len(summary["ecos"]))
        )
    else:
        lines.append(
            "Opening variety: %d distinct lines" % len(summary["openings"])
        )
    anomalies = summary["anomalies"]
    lines.append("Anomalies: %d" % anomalies["count"])
    if anomalies["samples"]:
        for sample in anomalies["samples"][:4]:
            lines.append("  ! %s" % sample)
    if dec["probability_issue_samples"]:
        for sample in dec["probability_issue_samples"][:4]:
            lines.append("  ! %s" % sample)
    return "\n".join(lines)


def write_json(path, data):
    import json

    with open(path, "w", encoding="utf-8") as handle:
        json.dump(data, handle, indent=2, sort_keys=True)
        handle.write("\n")
