#!/usr/bin/env python3
"""Unit tests for the dev-only Python harness and calibration helpers."""

import argparse
import json
import os
import sys
import tempfile
import unittest
from unittest import mock

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))

import human_eval  # noqa: E402
import match  # noqa: E402
import neso_harness as h  # noqa: E402
import package_release  # noqa: E402
import selfplay  # noqa: E402


DECISION_LINE = (
    "info string decision move=e2e4 best=e2e4 level=6 style=Balanced "
    "complexity=0.250 pressure=0.000 noise_sd=0.0 temp=0.0 mistake_p=0.000 "
    "severity=0.0 mistake=0 mate_lock=0 fallback=0 book=0 rng=1 shortlist=2 "
    "candidates=[e2e4:10,5,0,0,0,0.600,SC;d2d4:5,5,0,0,0,0.400,S]"
)


class ToolsTest(unittest.TestCase):
    def test_parse_decision_roundtrip_and_validation(self):
        decision = h.parse_decision(DECISION_LINE)
        self.assertEqual(decision["move"], "e2e4")
        self.assertEqual(decision["candidates"][0]["deep"], 10)
        self.assertEqual(decision["candidates"][1]["move"], "d2d4")
        self.assertEqual(h.validate_decision(decision), [])

    def test_analyze_match_counts_all_probability_issues(self):
        pgn = (
            '[Event "Test"]\n'
            '[White "EngineA"]\n'
            '[Black "EngineB"]\n'
            '[Result "1-0"]\n'
            "\n"
            "1. e4 1-0\n"
        )
        bad_decision = (
            "info string decision move=e2e4 best=e2e4 fallback=0 book=0 "
            "candidates=[e2e4:10,5,0,0,0,0.100,C]"
        )
        log = "\n".join(
            "0 < EngineA(0): %s" % bad_decision for _ in range(25)
        )
        summary = h.analyze_match(pgn, log, ["EngineA", "EngineB"])
        self.assertEqual(summary["engines"]["EngineA"]["issues"], 25)
        self.assertEqual(summary["decisions"]["probability_issues"], 25)
        self.assertEqual(len(summary["decisions"]["probability_issue_samples"]), 20)

    def test_policy_metrics_breaks_probability_ties_by_depth(self):
        decision = {
            "candidates": [
                {"move": "a2a3", "deep": 5, "probability": 0.5},
                {"move": "b2b3", "deep": 50, "probability": 0.5},
            ]
        }
        metrics = human_eval._policy_metrics(decision, "b2b3", 0.001)
        self.assertEqual(metrics["rank"], 1)
        self.assertTrue(metrics["top1"])

    def test_format_pgn_move_numbers_from_fen(self):
        fen = "4k3/8/8/8/8/8/8/4K2R b - - 0 42"
        pgn = selfplay._format_pgn(
            [("White", "EngineA"), ("Black", "EngineB")],
            ["Kf7", "Kg1", "Kg7"],
            "1/2-1/2",
            "Draw",
            fen,
        )
        self.assertIn("42... Kf7 43. Kg1 Kg7 1/2-1/2", pgn)

        standard = selfplay._format_pgn(
            [("White", "EngineA"), ("Black", "EngineB")],
            ["e4", "e5", "Nf3"],
            "*",
            "Ongoing",
        )
        self.assertIn("1. e4 e5 2. Nf3 *", standard)

    def test_paired_blunder_delta_and_counts(self):
        engine_records = [
            {"id": "p1", "loss_cp": 300},
            {"id": "p2", "loss_cp": 250},
            {"id": "p3", "loss_cp": 20},
            {"id": "p4", "loss_cp": 50},
            {"id": "p5", "loss_cp": None},
        ]
        human_records = [
            {"id": "p4", "loss_cp": 50},
            {"id": "p3", "loss_cp": 400},
            {"id": "p2", "loss_cp": 10},
            {"id": "p1", "loss_cp": 300},
            {"id": "p5", "loss_cp": 500},
        ]
        paired = human_eval._paired_blunder(engine_records, human_records)
        self.assertEqual(paired["n"], 4)
        self.assertEqual(paired["mean_delta_pp"], 0.0)
        self.assertIsNotNone(paired["ci95_pp"])
        self.assertEqual(
            paired["counts"],
            {"both": 1, "engine_only": 1, "human_only": 1, "neither": 1},
        )

    def test_complexity_bucket_shared_between_reports(self):
        self.assertEqual(human_eval.complexity_bucket(0.2), 1)
        self.assertEqual(human_eval.complexity_bucket(1.0), 4)
        self.assertEqual(human_eval.complexity_bucket(-1), 0)
        self.assertEqual(human_eval.complexity_bucket("bad"), 0)

    def test_match_resume_checks_spec_seed_and_binary_identity(self):
        with tempfile.TemporaryDirectory() as out_dir:
            prefix = "01_A_vs_B"
            pgn = os.path.join(out_dir, prefix + ".pgn")
            log = os.path.join(out_dir, prefix + ".log")
            json_path = os.path.join(out_dir, prefix + ".json")
            engine = os.path.join(out_dir, "engine.exe")
            with open(engine, "wb") as handle:
                handle.write(b"old binary")
            spec_a = h.EngineSpec(
                name="A", cmd=engine, options=[("Level", "8")], args=["--fast"]
            )
            spec_b = h.EngineSpec(name="B", cmd="other.exe")
            old_meta = match._pair_meta(
                spec_a, spec_b, "1+0", 4, 120, srand=7, concurrency=1
            )

            def seed_files():
                for path in (pgn, log):
                    with open(path, "w", encoding="utf-8") as handle:
                        handle.write("old run\n")
                with open(json_path, "w", encoding="utf-8") as handle:
                    json.dump(
                        {"meta": old_meta, "games": 4, "marker": "STALE"}, handle
                    )

            seed_files()
            resumed = match.run_pairing(
                "missing-cutechess",
                spec_a,
                spec_b,
                "1+0",
                4,
                120,
                1,
                out_dir,
                prefix,
                srand=7,
                resume=True,
            )
            self.assertTrue(resumed["resumed"])
            self.assertEqual(resumed["summary"]["marker"], "STALE")

            changed_option = h.EngineSpec(
                name="A", cmd=engine, options=[("Level", "1")], args=["--fast"]
            )
            changed_cmd = h.EngineSpec(
                name="A",
                cmd=os.path.join(out_dir, "other-engine.exe"),
                options=[("Level", "8")],
                args=["--other"],
            )
            for new_a, new_srand in (
                (changed_option, 7),
                (changed_cmd, 7),
                (spec_a, 8),
            ):
                seed_files()
                with mock.patch.object(
                    match.h, "run_cutechess", side_effect=AssertionError("rerun")
                ):
                    with self.assertRaises(AssertionError):
                        match.run_pairing(
                            "missing-cutechess",
                            new_a,
                            spec_b,
                            "1+0",
                            4,
                            120,
                            1,
                            out_dir,
                            prefix,
                            srand=new_srand,
                            resume=True,
                        )

            with open(engine, "wb") as handle:
                handle.write(b"new binary")
            seed_files()
            with mock.patch.object(
                match.h, "run_cutechess", side_effect=AssertionError("rerun")
            ):
                with self.assertRaises(AssertionError):
                    match.run_pairing(
                        "missing-cutechess",
                        spec_a,
                        spec_b,
                        "1+0",
                        4,
                        120,
                        1,
                        out_dir,
                        prefix,
                        srand=7,
                        resume=True,
                    )

    def test_level_resume_config_fingerprints_both_binaries(self):
        with tempfile.TemporaryDirectory() as tmp:
            engine = os.path.join(tmp, "engine.exe")
            stockfish = os.path.join(tmp, "stockfish.exe")
            with open(engine, "wb") as handle:
                handle.write(b"engine one")
            with open(stockfish, "wb") as handle:
                handle.write(b"stockfish one")
            args = argparse.Namespace(
                engine=engine,
                movetime_ms=200,
                seed=12345,
                hash_mb=8,
                move_overhead_ms=30,
                nll_floor=0.001,
                stockfish=stockfish,
                no_stockfish=False,
                sf_depth=10,
                sf_threads=1,
                sf_hash_mb=16,
            )
            engine_hash = h.file_sha256(engine)
            sf_hash = h.file_sha256(stockfish)
            first = human_eval._level_config(args, 6, "Balanced")
            self.assertEqual(first["engine_file"]["sha256"], engine_hash)
            self.assertEqual(first["stockfish"]["file"]["sha256"], sf_hash)
            with open(engine, "wb") as handle:
                handle.write(b"engine two")
            with open(stockfish, "wb") as handle:
                handle.write(b"stockfish two")
            second = human_eval._level_config(args, 6, "Balanced")
            self.assertNotEqual(first, second)

    def test_stockfish_cache_config_fingerprints_binary(self):
        with tempfile.TemporaryDirectory() as tmp:
            sf_path = os.path.join(tmp, "stockfish.exe")
            cache_path = os.path.join(tmp, "sf_cache.json")
            with open(sf_path, "wb") as handle:
                handle.write(b"stockfish one")
            first_hash = h.file_sha256(sf_path)
            first = human_eval.StockfishEvaluator(
                sf_path, 10, 1, 16, cache_path=cache_path, enabled=False
            )
            with open(sf_path, "wb") as handle:
                handle.write(b"stockfish two")
            second = human_eval.StockfishEvaluator(
                sf_path, 10, 1, 16, cache_path=cache_path, enabled=False
            )
            self.assertEqual(first.config["path"], os.path.abspath(sf_path))
            self.assertEqual(first.config["file"]["sha256"], first_hash)
            self.assertNotEqual(first.config, second.config)

            with open(cache_path, "w", encoding="utf-8") as handle:
                json.dump(
                    {"schema": 1, "config": second.config, "evaluations": {"x": 1}},
                    handle,
                )
            second._load_cache()
            self.assertEqual(second.cache, {})

    def test_engine_spec_fingerprint_resolves_dir_and_args(self):
        with tempfile.TemporaryDirectory() as tmp:
            engine = os.path.join(tmp, "engine.exe")
            script = os.path.join(tmp, "anchor.py")
            with open(engine, "wb") as handle:
                handle.write(b"engine one")
            with open(script, "wb") as handle:
                handle.write(b"script one")
            spec = h.EngineSpec(
                name="A",
                cmd="engine.exe",
                options=[("dir", tmp), ("Level", "6")],
                args=["anchor.py", "--mode", "random"],
            )
            first = h.engine_spec_fingerprint(spec)
            self.assertEqual(
                set(first["files"]),
                {os.path.abspath(engine), os.path.abspath(script)},
            )
            with open(engine, "wb") as handle:
                handle.write(b"engine two")
            second = h.engine_spec_fingerprint(spec)
            self.assertNotEqual(first, second)

    def test_pair_elo_requires_both_engines_to_have_games(self):
        summary_a = {
            "games": 4,
            "score": 2.0,
            "wins": 1,
            "draws": 2,
            "losses": 1,
        }
        self.assertIsNone(
            h.pair_elo(["A", "B"], {"A": summary_a, "B": {"games": 0}})
        )
        self.assertIsNone(h.pair_elo(["A", "B"], {"A": summary_a}))
        self.assertIsNotNone(
            h.pair_elo(["A", "B"], {"A": summary_a, "B": {"games": 4}})
        )

    def test_package_version_source_and_binary_checks(self):
        version = package_release.read_source_version(ROOT)
        self.assertRegex(version, r"^[0-9]+\.[0-9]+\.[0-9]+$")
        expected = "Nesolagus " + version
        self.assertEqual(package_release.expected_version_line(version), expected)
        self.assertEqual(
            package_release.check_version_output(
                expected + "\n", version, "--version"
            ),
            expected,
        )
        with self.assertRaises(package_release.PackageError):
            package_release.check_version_output(
                "Nesolagus 0.0.0\n", version, "--version"
            )
        handshake = "id name %s\nid author Nesolagus developers\nuciok\n" % expected
        self.assertEqual(
            package_release.check_version_output(
                handshake, version, "UCI handshake"
            ),
            "id name " + expected,
        )
        with self.assertRaises(package_release.PackageError):
            package_release.check_version_output(
                "id name Nesolagus 0.0.0\nuciok\n", version, "UCI handshake"
            )
        with self.assertRaises(package_release.PackageError):
            package_release.check_version_output(
                "uciok\n", version, "UCI handshake"
            )

    def test_clocked_selfplay_rejects_fixed_only_flags(self):
        parser = selfplay.build_parser()
        fixed_args = (
            ["--fen", "4k3/8/8/8/8/8/8/4K3 w - - 0 1"],
            ["--limit-kind", "nodes"],
            ["--limit", "12"],
            ["--max-plies", "100"],
            ["--no-swap"],
            ["--no-claim-draw"],
            ["--move-timeout", "5"],
        )
        for extra in fixed_args:
            args = parser.parse_args(["--mode", "clocked", "--tc", "1+0"] + extra)
            with self.assertRaises(h.HarnessError):
                selfplay.run_clocked(args)


if __name__ == "__main__":
    unittest.main()
