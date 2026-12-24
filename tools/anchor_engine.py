#!/usr/bin/env python3
"""Dev-only UCI anchor engines used for Phase 4 calibration.

Modes:
  random    uniform random legal mover
  material  depth-limited material-only alpha-beta (default depth 2)

These are measurement anchors, not shipped code. Requires `python-chess`.
Launch with e.g.:
    python tools/anchor_engine.py --mode material --depth 2 --seed 1234
"""

import argparse
import random
import sys

try:
    import chess
except ImportError:
    print("anchor_engine: python-chess is required", file=sys.stderr)
    sys.exit(1)


PIECE_VALUES = {
    chess.PAWN: 100,
    chess.KNIGHT: 320,
    chess.BISHOP: 330,
    chess.ROOK: 500,
    chess.QUEEN: 900,
    chess.KING: 0,
}
MATE_SCORE = 30000
INF = 10 ** 9


def white_material(board):
    total = 0
    for piece in board.piece_map().values():
        sign = 1 if piece.color == chess.WHITE else -1
        total += sign * PIECE_VALUES[piece.piece_type]
    return total


def material_for_side_to_move(board):
    value = white_material(board)
    return value if board.turn == chess.WHITE else -value


class AnchorEngine:
    def __init__(self, mode, depth, seed, name):
        self.mode = mode
        self.depth = depth
        self.seed = seed
        self.name = name
        self.board = chess.Board()
        self.game_index = 0
        self.rng = self._new_rng()

    def _new_rng(self):
        if self.seed is None:
            return random.Random()
        return random.Random((self.seed * 1000003 + self.game_index * 7919) & 0xFFFFFFFF)

    def new_game(self):
        self.board = chess.Board()
        self.game_index += 1
        self.rng = self._new_rng()

    def set_position(self, tokens):
        if len(tokens) < 2:
            return
        kind = tokens[1].lower()
        index = 2
        if kind == "startpos":
            board = chess.Board()
        elif kind == "fen":
            end = 2
            while end < len(tokens) and tokens[end].lower() != "moves":
                end += 1
            try:
                board = chess.Board(" ".join(tokens[2:end]))
            except ValueError:
                return
            index = end
        else:
            return
        if index < len(tokens) and tokens[index].lower() == "moves":
            for text in tokens[index + 1:]:
                try:
                    move = chess.Move.from_uci(text)
                except ValueError:
                    break
                if move not in board.legal_moves:
                    break
                board.push(move)
        self.board = board

    def _negamax(self, board, depth, alpha, beta, ply):
        moves = list(board.legal_moves)
        if not moves:
            if board.is_check():
                return -MATE_SCORE + ply
            return 0
        if depth <= 0:
            return material_for_side_to_move(board)
        best = -INF
        for move in moves:
            board.push(move)
            score = -self._negamax(board, depth - 1, -beta, -alpha, ply + 1)
            board.pop()
            if score > best:
                best = score
            if score > alpha:
                alpha = score
            if alpha >= beta:
                break
        return best

    def choose_move(self, own_clock_ms=None):
        legal = list(self.board.legal_moves)
        if not legal:
            return None
        if self.mode == "random":
            return self.rng.choice(legal)
        depth = max(1, self.depth)
        # Depth-2 Python search cannot safely fit 1+0 clocks. Drop to the
        # depth-1 material-only policy under severe clock pressure so the
        # calibration anchor itself never becomes a time-loss outlier.
        if own_clock_ms is not None and own_clock_ms < 2000:
            depth = 1
        root_sign = 1 if self.board.turn == chess.WHITE else -1
        scored = []
        for move in legal:
            self.board.push(move)
            if depth == 1:
                score = root_sign * white_material(self.board)
            else:
                score = -self._negamax(self.board, depth - 1, -INF, INF, 1)
            self.board.pop()
            scored.append((score, move))
        best_score = max(score for score, _ in scored)
        best_moves = [move for score, move in scored if score == best_score]
        return self.rng.choice(best_moves)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--mode", choices=("random", "material"), default="random")
    parser.add_argument("--depth", type=int, default=2)
    parser.add_argument("--seed", type=int, default=None)
    parser.add_argument("--name", default=None)
    args = parser.parse_args(argv)

    if args.name:
        name = args.name
    elif args.mode == "random":
        name = "Anchor Random"
    else:
        name = "Anchor Material d%d" % max(1, args.depth)
    engine = AnchorEngine(args.mode, args.depth, args.seed, name)

    for raw in sys.stdin:
        line = raw.strip()
        if not line:
            continue
        tokens = line.split()
        command = tokens[0].lower()
        if command == "uci":
            print("id name %s" % name)
            print("id author Nesolagus developers (dev anchor)")
            print("uciok")
            sys.stdout.flush()
        elif command == "isready":
            print("readyok")
            sys.stdout.flush()
        elif command == "ucinewgame":
            engine.new_game()
        elif command == "position":
            engine.set_position(tokens)
        elif command == "go":
            own_clock = None
            for i in range(1, len(tokens) - 1):
                key = tokens[i].lower()
                if key == ("wtime" if engine.board.turn == chess.WHITE else "btime"):
                    try:
                        own_clock = int(tokens[i + 1])
                    except ValueError:
                        own_clock = None
            move = engine.choose_move(own_clock)
            print("bestmove %s" % (move.uci() if move is not None else "0000"))
            sys.stdout.flush()
        elif command == "stop":
            # Move generation is synchronous and fast enough for anchor use.
            pass
        elif command == "quit":
            break
        # debug/setoption/unknown commands are ignored.


if __name__ == "__main__":
    main()
