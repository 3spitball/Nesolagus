#!/usr/bin/env python3
"""Differential legality and perft check against python-chess (dev-only).

Requires the optional `python-chess` package. If it is not installed the
script exits with code 77 so CTest reports the test as skipped.

Usage:
    python tools/differential.py <path-to-nesolagus_dump> [--quick]

Checks:
  1. Exact legal move lists (sorted UCI) on seed positions, positions from
     random playouts, and positions biased toward captures/castling/ep/promotions.
  2. Perft node counts on representative positions.
"""

import os
import random
import subprocess
import sys

try:
    import chess
except ImportError:
    print("differential: python-chess is not installed; skipping", file=sys.stderr)
    sys.exit(77)


SEED_FENS = [
    chess.STARTING_FEN,
    "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
    "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
    "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1",
    "r2q1rk1/pP1p2pp/Q4n2/bbp1p3/Np6/1B3NBn/pPPP1PPP/R3K2R b KQ - 0 1",
    "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8",
    "r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10",
    "8/8/8/K2pP2r/8/8/8/7k w - d6 0 1",
    "rnbqkbnr/ppp1p1pp/8/3pP3/8/8/PPPP1PPP/RNBQKBNR w KQkq d6 0 3",
    "4k3/P7/8/8/8/8/8/4K3 w - - 0 1",
    "1n2k3/P7/8/8/8/8/8/4K3 w - - 0 1",
    "r4r1k/8/8/8/8/8/8/R3K2R w KQ - 0 1",
    "4k3/8/8/8/8/8/8/4K2R w K - 0 1",
    "8/8/8/4k3/8/8/8/4K3 w - - 0 1",
    "8/5k2/8/8/8/8/5K2/8 w - - 0 1",
    "r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1",
    "r3k2r/8/8/8/8/8/8/R3K2R b KQkq - 12 34",
    "4k3/8/8/8/8/8/8/2B1K3 w - - 0 1",
    "4k3/8/8/8/8/8/8/N3K3 w - - 0 1",
    "8/8/8/8/8/8/6k1/4K2R w K - 0 1",
]


def run_dump(tool, args, fens):
    proc = subprocess.run(
        [os.path.abspath(tool)] + args,
        input="\n".join(fens) + "\n",
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        universal_newlines=True,
    )
    if proc.returncode != 0:
        raise RuntimeError(
            "dump tool exited with %d: %s" % (proc.returncode, proc.stderr.strip())
        )
    lines = proc.stdout.splitlines()
    if len(lines) != len(fens):
        raise RuntimeError(
            "expected %d output lines, got %d" % (len(fens), len(lines))
        )
    return lines


def py_perft(board, depth):
    if depth == 0:
        return 1
    if depth == 1:
        return board.legal_moves.count()
    total = 0
    for move in list(board.legal_moves):
        board.push(move)
        total += py_perft(board, depth - 1)
        board.pop()
    return total


def choose_move(board, moves, rng):
    specials = []
    for move in moves:
        if (
            move.promotion is not None
            or board.is_castling(move)
            or board.is_en_passant(move)
            or board.gives_check(move)
        ):
            specials.append(move)
    if specials and rng.random() < 0.4:
        return rng.choice(specials)
    return rng.choice(moves)


def main():
    positional = [a for a in sys.argv[1:] if not a.startswith("--")]
    quick = "--quick" in sys.argv[1:]
    if len(positional) != 1:
        print("usage: differential.py <path-to-nesolagus_dump> [--quick]", file=sys.stderr)
        return 2
    tool = positional[0]
    if not os.path.isfile(tool):
        print("differential: dump tool not found: %s" % tool, file=sys.stderr)
        return 2

    rng = random.Random(0x4E45534F4C41)  # deterministic
    entries = []  # (fen, expected sorted moves, label)
    seen = set()

    def add_board(board, label):
        fen = board.fen()
        if fen in seen:
            return
        seen.add(fen)
        expected = sorted(move.uci() for move in board.legal_moves)
        entries.append((fen, expected, label))

    # Seed positions (only those accepted by python-chess).
    valid_seeds = []
    for index, fen in enumerate(SEED_FENS):
        try:
            board = chess.Board(fen)
        except ValueError:
            continue
        valid_seeds.append(fen)
        add_board(board, "seed%d" % index)

    # Short random playouts from each seed, biased toward interesting moves.
    games_per_seed = 1 if quick else 2
    seed_plies = 18 if quick else 36
    for index, fen in enumerate(valid_seeds):
        for game in range(games_per_seed):
            board = chess.Board(fen)
            for ply in range(seed_plies):
                moves = list(board.legal_moves)
                if not moves:
                    break
                add_board(board, "seed%d/g%d/p%d" % (index, game, ply))
                board.push(choose_move(board, moves, rng))
            add_board(board, "seed%d/g%d/final" % (index, game))

    # Random games from the starting position.
    start_games = 30 if quick else 150
    max_plies = 26 if quick else 56
    for game in range(start_games):
        board = chess.Board()
        target = rng.randint(6, max_plies)
        for ply in range(target):
            moves = list(board.legal_moves)
            if not moves:
                break
            if ply >= 2:
                add_board(board, "random%d/p%d" % (game, ply))
            board.push(choose_move(board, moves, rng))

    fens = [entry[0] for entry in entries]
    try:
        lines = run_dump(tool, ["moves"], fens)
    except RuntimeError as exc:
        print("differential: %s" % exc, file=sys.stderr)
        return 1

    mismatches = 0
    for (fen, expected, label), line in zip(entries, lines):
        got = None if line == "ERROR" else (line.split() if line else [])
        if got != expected:
            mismatches += 1
            if mismatches <= 8:
                got_set = set(got or [])
                expected_set = set(expected)
                print("MISMATCH [%s] %s" % (label, fen))
                print("  missing: %s" % sorted(expected_set - got_set))
                print("  extra:   %s" % sorted(got_set - expected_set))
    if mismatches:
        print(
            "differential: legal move comparison FAILED (%d / %d positions)"
            % (mismatches, len(entries))
        )
        return 1

    # Perft comparison grouped by depth (python-chess is pure Python, so keep
    # depths modest).
    if quick:
        perft_cases = [
            (valid_seeds[0], 3),
            (valid_seeds[1], 2),
            (valid_seeds[2], 3),
            (valid_seeds[3], 2),
            (valid_seeds[4], 2),
            (valid_seeds[5], 2),
            (valid_seeds[7], 3),
            (valid_seeds[9], 2),
        ]
    else:
        perft_cases = [(fen, 3) for fen in valid_seeds[:14]]

    by_depth = {}
    for fen, depth in perft_cases:
        board = chess.Board(fen)
        by_depth.setdefault(depth, []).append((fen, board))

    perft_checked = 0
    for depth, cases in sorted(by_depth.items()):
        case_fens = [fen for fen, _ in cases]
        try:
            outputs = run_dump(tool, ["perft", str(depth)], case_fens)
        except RuntimeError as exc:
            print("differential: %s" % exc, file=sys.stderr)
            return 1
        for (fen, board), output in zip(cases, outputs):
            expected = py_perft(board, depth)
            if output == "ERROR" or int(output) != expected:
                print("PERFT MISMATCH depth %d %s: expected %s, got %s" % (depth, fen, expected, output))
                return 1
            perft_checked += 1

    print(
        "differential: %d positions (legal moves) and %d perft cases match python-chess"
        % (len(entries), perft_checked)
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
