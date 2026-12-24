#!/usr/bin/env python3
"""Scripted end-to-end UCI test (stdlib only).

Starts the engine as a subprocess and verifies:
  - `uci` emits id name/author, the declared options, and `uciok`
  - `isready` emits `readyok`
  - unknown/blank commands and a `position ... moves ...` command are handled
    without spurious output
  - `go depth`, `go infinite` + `isready` + `stop`, forced moves, and mate
    score formatting behave correctly
  - Phase 3: debug decision log fields/determinism/seed variation, instant
    weighted opening-book replies, OwnBook/out-of-book behavior, level depth
    caps, plain-`go` default depth, tiny clocks and node fallback
  - `quit` exits cleanly with status 0
  - `--version` prints the engine name and exits 0
"""

import queue
import os
import re
import subprocess
import sys
import threading
import time


def read_source_version():
    version_path = os.path.join(
        os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
        "src",
        "version.hpp",
    )
    with open(version_path, "r", encoding="utf-8") as handle:
        match = re.search(r'kEngineVersion\s*=\s*"([^"]+)"', handle.read())
    assert match, "could not parse kEngineVersion from %s" % version_path
    return match.group(1)


class EngineProcess(object):
    def __init__(self, path):
        self.proc = subprocess.Popen(
            [path],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            universal_newlines=True,
            bufsize=1,
        )
        self.lines = queue.Queue()
        self.errors = []
        self.stdout_thread = threading.Thread(target=self._read_stdout, daemon=True)
        self.stderr_thread = threading.Thread(target=self._read_stderr, daemon=True)
        self.stdout_thread.start()
        self.stderr_thread.start()

    def _read_stdout(self):
        for line in self.proc.stdout:
            self.lines.put(line.rstrip("\r\n"))
        self.lines.put(None)

    def _read_stderr(self):
        for line in self.proc.stderr:
            self.errors.append(line.rstrip("\r\n"))

    def send(self, text):
        self.proc.stdin.write(text + "\n")
        self.proc.stdin.flush()

    def read_until(self, predicate, timeout=10.0):
        deadline = time.time() + timeout
        collected = []
        while True:
            remaining = deadline - time.time()
            if remaining <= 0:
                raise AssertionError("timeout waiting for output; got %r" % (collected,))
            try:
                line = self.lines.get(timeout=remaining)
            except queue.Empty:
                raise AssertionError("timeout waiting for output; got %r" % (collected,))
            if line is None:
                raise AssertionError("engine closed stdout; got %r" % (collected,))
            collected.append(line)
            if predicate(line):
                return collected

    def quit(self):
        try:
            self.send("quit")
        except Exception:
            pass
        try:
            code = self.proc.wait(timeout=10.0)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            raise AssertionError("engine did not exit after quit")
        if code != 0:
            raise AssertionError("engine exited with code %d after quit" % code)

    def kill(self):
        try:
            self.proc.kill()
        except Exception:
            pass


def check_handshake(path):
    expected_identity = "id name Nesolagus " + read_source_version()
    engine = EngineProcess(path)
    try:
        engine.send("uci")
        lines = engine.read_until(lambda line: line == "uciok")
        assert expected_identity in lines, (
            "missing %r in %r" % (expected_identity, lines)
        )
        assert any(l.startswith("id author ") for l in lines), (
            "missing id author line in %r" % (lines,)
        )
        for option in ("Level", "Style", "Hash", "MoveOverhead", "OwnBook", "Seed"):
            assert any(l.startswith("option name %s " % option) for l in lines), (
                "missing option %s in %r" % (option, lines)
            )

        engine.send("isready")
        lines = engine.read_until(lambda line: line == "readyok")
        assert lines == ["readyok"], "unexpected output around isready: %r" % (lines,)

        # Unknown commands and blank lines must be ignored silently.
        engine.send("this is not a uci command")
        engine.send("   ")
        engine.send("stop")
        engine.send("position startpos moves e2e4 e7e5 g1f3")
        engine.send("isready")
        lines = engine.read_until(lambda line: line == "readyok")
        assert lines == ["readyok"], "unexpected output after noise: %r" % (lines,)

        engine.send("setoption name Level value 3")
        engine.send("isready")
        lines = engine.read_until(lambda line: line == "readyok")
        assert lines == ["readyok"], "unexpected output after setoption: %r" % (lines,)

        _check_go(engine)
        engine.quit()
    except Exception:
        engine.kill()
        raise


START_POS_MOVES = {
    "a2a3", "a2a4", "b2b3", "b2b4", "c2c3", "c2c4", "d2d3", "d2d4",
    "e2e3", "e2e4", "f2f3", "f2f4", "g2g3", "g2g4", "h2h3", "h2h4",
    "b1a3", "b1c3", "g1f3", "g1h3",
}


def _bestmove(lines):
    assert lines and lines[-1].startswith("bestmove "), (
        "expected bestmove, got %r" % (lines,)
    )
    return lines[-1].split()[1]


def _check_go(engine):
    engine.send("position startpos")
    engine.send("go depth 2")
    lines = engine.read_until(lambda line: line.startswith("bestmove "))
    assert any(line.startswith("info depth ") for line in lines), (
        "missing info line in %r" % (lines,)
    )
    move = _bestmove(lines)
    assert move in START_POS_MOVES, "illegal startpos bestmove %r" % (move,)

    # A forced move is answered immediately with no info lines.
    engine.send("position fen 4k3/8/8/8/8/8/P7/K1r5 w - - 0 1")
    engine.send("go depth 4")
    lines = engine.read_until(lambda line: line.startswith("bestmove "))
    assert lines == ["bestmove a1b2"], "unexpected forced-move output %r" % (lines,)

    # Mate scores use UCI `score mate N` formatting.
    engine.send("position fen 6k1/5ppp/8/8/8/8/5PPP/R5K1 w - - 0 1")
    engine.send("go depth 2")
    lines = engine.read_until(lambda line: line.startswith("bestmove "))
    assert any("score mate 1 " in line for line in lines), (
        "missing mate score in %r" % (lines,)
    )
    assert _bestmove(lines) == "a1a8", "unexpected mate move %r" % (lines,)

    # `go infinite` keeps searching while `isready` is answered; `stop` ends it
    # with exactly one legal bestmove.
    engine.send("position startpos")
    engine.send("go infinite")
    engine.read_until(lambda line: line.startswith("info depth "))
    engine.send("isready")
    lines = engine.read_until(lambda line: line == "readyok")
    assert not any(line.startswith("bestmove ") for line in lines), (
        "search ended before stop: %r" % (lines,)
    )
    engine.send("stop")
    lines = engine.read_until(lambda line: line.startswith("bestmove "))
    move = _bestmove(lines)
    assert move in START_POS_MOVES, "illegal infinite bestmove %r" % (move,)

    # `infinite` dominates depth/nodes/time limits on the same `go` line: the
    # engine must keep searching until `stop`.
    for go_line in (
        "go infinite depth 2",
        "go infinite nodes 200",
        "go infinite movetime 10",
    ):
        engine.send("position startpos")
        engine.send(go_line)
        engine.read_until(lambda line: line.startswith("info depth "))
        engine.send("isready")
        lines = engine.read_until(lambda line: line == "readyok")
        assert not any(line.startswith("bestmove ") for line in lines), (
            "%r ended before stop: %r" % (go_line, lines)
        )
        engine.send("stop")
        lines = engine.read_until(lambda line: line.startswith("bestmove "))
        assert _bestmove(lines) in START_POS_MOVES

    # Sending the next `go` immediately after reading `bestmove` must always
    # start a new search (no stale worker-active window).
    engine.send("position startpos")
    for _ in range(12):
        engine.send("go depth 1")
        lines = engine.read_until(lambda line: line.startswith("bestmove "))
        assert _bestmove(lines) in START_POS_MOVES


BOOK_START_MOVES = {
    "e2e4", "d2d4", "g1f3", "c2c4", "g2g3", "b1c3", "b2b3", "f2f4",
}


def _field(line, key):
    needle = key + "="
    pos = line.find(needle)
    if pos < 0:
        return None
    rest = line[pos + len(needle):]
    end = 0
    while end < len(rest) and not rest[end].isspace() and rest[end] != "]":
        end += 1
    return rest[:end]


def _decision_line(lines):
    for line in lines:
        if line.startswith("info string decision "):
            return line
    raise AssertionError("missing decision line in %r" % (lines,))


def _candidates(decision):
    body = decision.split("candidates=[", 1)[1].split("]", 1)[0]
    result = []
    for item in body.split(";"):
        move, _, fields = item.partition(":")
        parts = fields.split(",")
        if len(parts) >= 7:
            result.append((move, parts, float(parts[5]), parts[6]))
    return result


def _max_info_depth(lines):
    depths = []
    for line in lines:
        if line.startswith("info depth "):
            depths.append(int(line.split()[2]))
    return max(depths) if depths else 0


def _run_isolated(path, commands, go_command, timeout=30.0):
    engine = EngineProcess(path)
    try:
        engine.send("uci")
        engine.read_until(lambda line: line == "uciok")
        for command in commands:
            engine.send(command)
        engine.send(go_command)
        lines = engine.read_until(
            lambda line: line.startswith("bestmove "), timeout=timeout
        )
        engine.quit()
        return lines
    except Exception:
        engine.kill()
        raise


def _check_phase3_debug_and_seed(path):
    base_commands = ["debug on", "position startpos", "setoption name Seed value 42"]
    first = _run_isolated(path, base_commands, "go depth 3")
    second = _run_isolated(path, base_commands, "go depth 3")
    decision = _decision_line(first)
    assert decision == _decision_line(second), "same seed is not deterministic"
    best_index = next(
        index for index, line in enumerate(first) if line.startswith("bestmove ")
    )
    assert first.index(decision) < best_index, "decision line must precede bestmove"
    best = _bestmove(first)
    assert _field(decision, "move") == best
    assert _field(decision, "level") == "6"
    assert _field(decision, "style") == "Balanced"
    assert _field(decision, "pressure") == "0.000"
    assert _field(decision, "mate_lock") == "0"
    assert _field(decision, "fallback") == "0"
    assert _field(decision, "book") == "0"
    assert "candidates=[" in decision and "shortlist=" in decision
    body = decision.split("candidates=[", 1)[1].split("]", 1)[0]
    first_candidate = body.split(";", 1)[0].split(":", 1)[0]
    assert _field(decision, "best") == first_candidate
    candidates = _candidates(decision)
    chosen = [item for item in candidates if "C" in item[3]]
    assert len(chosen) == 1 and chosen[0][0] == best, (
        "unexpected chosen candidate in %r" % decision
    )
    assert chosen[0][2] > 0.0, "chosen probability must be positive"
    assert abs(sum(item[2] for item in candidates) - 1.0) < 0.02, (
        "candidate probabilities do not sum to 1 in %r" % decision
    )

    other = _run_isolated(
        path,
        ["debug on", "position startpos", "setoption name Seed value 43"],
        "go depth 3",
    )
    other_decision = _decision_line(other)
    assert other_decision != decision, "different seeds produced identical decisions"
    assert _field(other_decision, "rng") != _field(decision, "rng")

    off = _run_isolated(path, ["position startpos"], "go depth 2")
    assert not any("decision" in line for line in off), "debug off leaked decision line"
    assert _bestmove(off) in START_POS_MOVES

    engine = EngineProcess(path)
    try:
        engine.send("uci")
        engine.read_until(lambda line: line == "uciok")
        engine.send("debug on")
        engine.send("debug maybe")
        engine.send("position startpos")
        engine.send("go depth 2")
        lines = engine.read_until(lambda line: line.startswith("bestmove "))
        assert any("decision" in line for line in lines), (
            "unknown debug mode changed debug state"
        )
        engine.send("debug off")
        engine.send("go depth 2")
        lines = engine.read_until(lambda line: line.startswith("bestmove "))
        assert not any("decision" in line for line in lines), (
            "debug off kept logging"
        )
        engine.quit()
    except Exception:
        engine.kill()
        raise


def _check_phase3_book(path):
    go_book = "go wtime 60000 btime 60000 winc 1000 binc 1000"
    moves = set()
    for seed in range(1, 17):
        lines = _run_isolated(
            path,
            ["debug on", "position startpos", "setoption name Seed value %d" % seed],
            go_book,
        )
        assert not any(line.startswith("info depth ") for line in lines), (
            "book reply searched for seed %d: %r" % (seed, lines)
        )
        best = _bestmove(lines)
        assert best in BOOK_START_MOVES, "non-book startpos move %r" % best
        decision = _decision_line(lines)
        assert _field(decision, "book") == "1"
        assert _field(decision, "move") == best and _field(decision, "best") == best
        assert "shortlist=0" in decision
        book_candidates = _candidates(decision)
        assert len(book_candidates) == 1 and "C" in book_candidates[0][3], (
            "book decision should have one chosen candidate: %r" % decision
        )
        assert abs(book_candidates[0][2] - 1.0) < 1e-9, (
            "book candidate probability should be 1.0: %r" % decision
        )
        moves.add(best)
    assert len(moves) >= 2, "book produced no variety across seeds: %r" % (moves,)

    repeat_commands = ["debug on", "position startpos", "setoption name Seed value 7"]
    assert _run_isolated(path, repeat_commands, go_book) == _run_isolated(
        path, repeat_commands, go_book
    ), "seeded book reply is not deterministic"

    lines = _run_isolated(
        path,
        ["debug on", "position startpos moves e2e4", "setoption name Seed value 5"],
        "go wtime 60000 btime 60000",
    )
    assert not any(line.startswith("info depth ") for line in lines)
    assert _field(_decision_line(lines), "book") == "1"
    assert _bestmove(lines) != "0000"

    lines = _run_isolated(
        path,
        [
            "debug on",
            "setoption name OwnBook value false",
            "position startpos",
            "setoption name Seed value 5",
        ],
        "go wtime 60000 btime 60000",
    )
    assert any(line.startswith("info depth ") for line in lines), (
        "OwnBook false still used the book"
    )
    assert _field(_decision_line(lines), "book") == "0"
    assert _bestmove(lines) in START_POS_MOVES

    lines = _run_isolated(
        path,
        ["debug on", "position startpos moves a2a3", "setoption name Seed value 5"],
        "go wtime 6000 btime 6000",
    )
    assert any(line.startswith("info depth ") for line in lines), (
        "out-of-book position did not search"
    )
    assert _field(_decision_line(lines), "book") == "0"
    assert _bestmove(lines) != "0000"

    lines = _run_isolated(
        path,
        ["debug on", "position startpos", "setoption name Seed value 5"],
        "go btime 60000",
    )
    assert _max_info_depth(lines) == 6, "opponent-only clock should use default depth 6"
    assert _field(_decision_line(lines), "book") == "0"


def _check_phase3_levels_and_time(path):
    lines = _run_isolated(
        path,
        ["setoption name Level value 1", "position startpos"],
        "go depth 5",
    )
    assert _max_info_depth(lines) == 2, "level 1 depth cap not applied: %r" % (lines,)
    assert _bestmove(lines) in START_POS_MOVES

    lines = _run_isolated(
        path,
        ["setoption name Level value 1", "position startpos"],
        "go",
    )
    assert _max_info_depth(lines) == 6, "plain go should keep default depth 6 at level 1"
    assert _bestmove(lines) in START_POS_MOVES

    lines = _run_isolated(
        path,
        ["setoption name Level value 1", "position startpos"],
        "go nodes 5000",
    )
    assert _max_info_depth(lines) == 2, "level 1 node-limited go should stop at depth 2"
    assert _bestmove(lines) in START_POS_MOVES

    lines = _run_isolated(
        path,
        ["debug on", "setoption name Level value 1", "position startpos moves a2a3"],
        "go wtime 5000 btime 5000",
    )
    decision = _decision_line(lines)
    assert _max_info_depth(lines) == 2
    assert _field(decision, "level") == "1"
    assert _field(decision, "book") == "0"
    assert _field(decision, "fallback") == "0"
    assert _bestmove(lines) != "0000"

    engine = EngineProcess(path)
    try:
        engine.send("uci")
        engine.read_until(lambda line: line == "uciok")
        engine.send("debug on")
        engine.send("setoption name OwnBook value false")
        engine.send("position startpos")
        started = time.time()
        engine.send("go wtime 10 btime 10")
        lines = engine.read_until(
            lambda line: line.startswith("bestmove "), timeout=10.0
        )
        elapsed = time.time() - started
        assert elapsed < 1.0, "tiny-clock search took %.3fs" % elapsed
        assert _bestmove(lines) in START_POS_MOVES
        assert _field(_decision_line(lines), "move") == _bestmove(lines)
        assert _max_info_depth(lines) == 1

        engine.send("go nodes 1")
        lines = engine.read_until(
            lambda line: line.startswith("bestmove "), timeout=10.0
        )
        decision = _decision_line(lines)
        assert _field(decision, "fallback") == "1", "nodes 1 should log the legal fallback"
        assert _bestmove(lines) in START_POS_MOVES
        assert _field(decision, "move") == _bestmove(lines)
        fallback_candidates = _candidates(decision)
        assert len(fallback_candidates) == 1 and "C" in fallback_candidates[0][3]
        assert abs(fallback_candidates[0][2] - 1.0) < 1e-9, (
            "fallback candidate probability should be 1.0: %r" % decision
        )
        engine.quit()
    except Exception:
        engine.kill()
        raise


def check_phase3(path):
    _check_phase3_debug_and_seed(path)
    _check_phase3_book(path)
    _check_phase3_levels_and_time(path)


def check_version(path):
    proc = subprocess.run(
        [path, "--version"],
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        universal_newlines=True,
    )
    assert proc.returncode == 0, "--version exited with %d" % proc.returncode
    expected = "Nesolagus " + read_source_version()
    assert proc.stdout.strip() == expected, "--version output: %r (expected %r)" % (
        proc.stdout, expected
    )


def main():
    if len(sys.argv) != 2:
        print("usage: uci_client.py <path-to-engine>", file=sys.stderr)
        return 2
    path = sys.argv[1]
    try:
        check_version(path)
        check_handshake(path)
        check_phase3(path)
    except Exception as exc:
        print("uci handshake FAILED: %s" % exc, file=sys.stderr)
        return 1
    print("uci handshake: OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
