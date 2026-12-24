#!/usr/bin/env python3
"""Deterministic release packager for Nesolagus (dev-only, stdlib only).

Builds a reproducible archive from a compiled engine binary plus LICENSE,
README.md, docs/DESIGN.md, and docs/HUMANLIKENESS.md; writes a SHA-256 checksum
file; and by default verifies the archive by extracting it into a temporary
directory, checking the file set and packaged docs, and running --version plus
a short UCI smoke test on the extracted binary. Not shipped inside the package.

The release version is read from src/version.hpp (`kEngineVersion`) unless
`--version` is given; the packaged binary's `--version` and UCI `id name` must
both report that same version. `--source-version` prints the source version.

Examples:
  python tools/package_release.py --binary build/nesolagus \\
      --platform linux-x64 --out-dir dist
  python tools/package_release.py --binary build/Release/nesolagus.exe \\
      --platform win64 --out-dir dist
"""

import argparse
import calendar
import gzip
import hashlib
import io
import os
import re
import shutil
import stat
import subprocess
import sys
import tarfile
import tempfile
import zipfile

PLATFORMS = {
    "linux-x64": {"binary": "nesolagus", "ext": ".tar.gz"},
    "win64": {"binary": "nesolagus.exe", "ext": ".zip"},
}
DOC_PATHS = (
    "LICENSE",
    "README.md",
    os.path.join("docs", "DESIGN.md"),
    os.path.join("docs", "HUMANLIKENESS.md"),
)
# Fixed archive timestamps keep archive bytes reproducible for identical inputs.
RELEASE_DATE_TIME = (2026, 12, 24, 0, 0, 0)
RELEASE_EPOCH = calendar.timegm(RELEASE_DATE_TIME + (0, 0, 0))

VERSION_LABEL_RE = re.compile(r"^[0-9A-Za-z][0-9A-Za-z._+-]*$")
SOURCE_VERSION_RE = re.compile(r'kEngineVersion\s*=\s*"([^"]+)"')
ENGINE_NAME = "Nesolagus"
BESTMOVE_RE = re.compile(r"^bestmove ([a-h][1-8][a-h][1-8][qrbn]?|0000)$")


class PackageError(Exception):
    pass


def read_source_version(root):
    """Reads kEngineVersion from <root>/src/version.hpp, the only version
    definition in the repository."""
    version_path = os.path.join(root, "src", "version.hpp")
    _require_file(version_path, "version source")
    with open(version_path, "r", encoding="utf-8") as handle:
        match = SOURCE_VERSION_RE.search(handle.read())
    if not match or not VERSION_LABEL_RE.match(match.group(1)):
        raise PackageError(
            "could not parse kEngineVersion from {}".format(version_path)
        )
    return match.group(1)


def expected_version_line(version):
    return "{} {}".format(ENGINE_NAME, version)


def check_version_output(text, version, label):
    """Validates --version or UCI handshake output against `version`."""
    expected = expected_version_line(version)
    lines = [line.strip() for line in text.splitlines() if line.strip()]
    if label == "--version":
        if not lines or lines[0] != expected:
            raise PackageError(
                "binary --version {!r} does not match package version {!r}".format(
                    lines[0] if lines else "", expected
                )
            )
        if len(lines) != 1:
            raise PackageError(
                "unexpected --version output: {!r}".format(text.strip())
            )
        return lines[0]
    id_lines = [line for line in lines if line.startswith("id name ")]
    if id_lines != ["id name " + expected]:
        raise PackageError(
            "binary UCI id name {!r} does not match package version {!r}".format(
                id_lines, expected
            )
        )
    return id_lines[0]


def sha256_file(path):
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        for chunk in iter(lambda: handle.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def _require_file(path, label):
    if not os.path.isfile(path):
        raise PackageError("missing {}: {}".format(label, path))


def _read_bytes(path):
    with open(path, "rb") as handle:
        return handle.read()


def write_zip(archive_path, entries):
    tmp_path = archive_path + ".tmp"
    with open(tmp_path, "wb") as raw:
        with zipfile.ZipFile(raw, "w", compression=zipfile.ZIP_DEFLATED,
                             compresslevel=9) as zf:
            for arcname, source, executable in entries:
                info = zipfile.ZipInfo(arcname, date_time=RELEASE_DATE_TIME)
                info.compress_type = zipfile.ZIP_DEFLATED
                info.create_system = 3  # Unix permissions in external_attr
                mode = 0o755 if executable else 0o644
                info.external_attr = (stat.S_IFREG | mode) << 16
                zf.writestr(info, _read_bytes(source))
    os.replace(tmp_path, archive_path)


def write_tar_gz(archive_path, entries):
    tmp_path = archive_path + ".tmp"
    with open(tmp_path, "wb") as raw:
        with gzip.GzipFile(filename="", mode="wb", fileobj=raw,
                           mtime=RELEASE_EPOCH, compresslevel=9) as gz:
            with tarfile.open(fileobj=gz, mode="w",
                              format=tarfile.USTAR_FORMAT) as tf:
                for arcname, source, executable in entries:
                    data = _read_bytes(source)
                    info = tarfile.TarInfo(arcname)
                    info.size = len(data)
                    info.mtime = RELEASE_EPOCH
                    info.mode = 0o755 if executable else 0o644
                    info.uid = 0
                    info.gid = 0
                    info.uname = ""
                    info.gname = ""
                    tf.addfile(info, io.BytesIO(data))
    os.replace(tmp_path, archive_path)


def _safe_member_path(dest, arcname):
    normalized = arcname.replace("\\", "/")
    parts = normalized.split("/")
    if normalized.startswith("/") or any(p in ("", ".", "..") for p in parts):
        raise PackageError("unsafe archive path: {!r}".format(arcname))
    return os.path.join(dest, *parts)


def extract_archive(archive_path, platform, dest):
    if platform == "win64":
        with zipfile.ZipFile(archive_path, "r") as zf:
            for info in zf.infolist():
                if info.is_dir():
                    continue
                path = _safe_member_path(dest, info.filename)
                parent = os.path.dirname(path)
                if parent:
                    os.makedirs(parent, exist_ok=True)
                with open(path, "wb") as handle:
                    handle.write(zf.read(info))
                mode = (info.external_attr >> 16) & 0o777
                if mode and os.name != "nt":
                    os.chmod(path, mode)
    else:
        with tarfile.open(archive_path, "r:gz") as tf:
            for member in tf.getmembers():
                if not member.isfile():
                    continue
                path = _safe_member_path(dest, member.name)
                parent = os.path.dirname(path)
                if parent:
                    os.makedirs(parent, exist_ok=True)
                source = tf.extractfile(member)
                if source is None:
                    raise PackageError("cannot extract {}".format(member.name))
                with open(path, "wb") as handle:
                    shutil.copyfileobj(source, handle)
                if os.name != "nt":
                    os.chmod(path, member.mode & 0o777)


def _run(exe, args, input_bytes, timeout):
    try:
        proc = subprocess.run(
            [exe] + args,
            input=input_bytes,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            timeout=timeout,
        )
    except (OSError, subprocess.TimeoutExpired) as exc:
        raise PackageError("failed to run packaged binary: {}".format(exc))
    return proc.returncode, proc.stdout.decode("utf-8", "replace")


def verify_archive(archive_path, platform, root_name, binary_name, entries,
                   version, timeout):
    temp_dir = tempfile.mkdtemp(prefix="nesolagus_verify_")
    try:
        extract_archive(archive_path, platform, temp_dir)
        expected = dict((arcname, source) for arcname, source, _ in entries)
        actual = set()
        for dirpath, _dirnames, filenames in os.walk(temp_dir):
            for filename in filenames:
                full = os.path.join(dirpath, filename)
                actual.add(os.path.relpath(full, temp_dir).replace(os.sep, "/"))
        if actual != set(expected):
            raise PackageError(
                "archive file set mismatch: missing={} unexpected={}".format(
                    sorted(set(expected) - actual), sorted(actual - set(expected))
                )
            )
        for arcname in sorted(expected):
            packaged = os.path.join(temp_dir, *arcname.split("/"))
            if _read_bytes(packaged) != _read_bytes(expected[arcname]):
                raise PackageError(
                    "packaged file differs from source: {}".format(arcname)
                )
        exe = os.path.join(temp_dir, *root_name.split("/"), binary_name)
        code, out = _run(exe, ["--version"], None, timeout)
        if code != 0:
            raise PackageError(
                "unexpected --version exit {}: {!r}".format(code, out.strip())
            )
        version_line = check_version_output(out, version, "--version")
        smoke = b"uci\nisready\nposition startpos\ngo depth 2\nquit\n"
        code, out = _run(exe, [], smoke, timeout)
        check_version_output(out, version, "UCI handshake")
        lines = [line.strip() for line in out.splitlines()]
        if code != 0:
            raise PackageError("UCI smoke exited {}: {!r}".format(code, out[-200:]))
        if "uciok" not in lines:
            raise PackageError("UCI smoke output missing uciok")
        if "readyok" not in lines:
            raise PackageError("UCI smoke output missing readyok")
        bestmoves = [line for line in lines if line.startswith("bestmove ")]
        if not bestmoves or not BESTMOVE_RE.match(bestmoves[-1]):
            raise PackageError(
                "UCI smoke missing legal-format bestmove: {!r}".format(
                    bestmoves[-1] if bestmoves else None
                )
            )
        return version_line, bestmoves[-1]
    finally:
        shutil.rmtree(temp_dir, ignore_errors=True)


def parse_args(argv):
    parser = argparse.ArgumentParser(
        description="Build and optionally verify a deterministic Nesolagus "
                    "release archive (zip for win64, tar.gz for linux-x64)."
    )
    parser.add_argument("--binary",
                        help="path to the compiled engine binary")
    parser.add_argument("--platform", choices=sorted(PLATFORMS),
                        help="target platform and archive format")
    parser.add_argument("--version", default=None,
                        help="release label (default: read kEngineVersion from "
                             "src/version.hpp)")
    parser.add_argument("--source-version", action="store_true",
                        help="print the version from src/version.hpp and exit")
    parser.add_argument("--out-dir", default="dist",
                        help="output directory (default: dist)")
    parser.add_argument("--root", default=None,
                        help="repository root (default: parent of tools/)")
    parser.add_argument("--no-verify", action="store_true",
                        help="skip extracting and smoke-testing the archive")
    parser.add_argument("--timeout", type=float, default=60.0,
                        help="seconds allowed for packaged binary checks "
                             "(default: 60)")
    return parser.parse_args(argv)


def main(argv):
    args = parse_args(argv)
    try:
        root = (os.path.abspath(args.root) if args.root else
                os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
        source_version = read_source_version(root)
        if args.source_version:
            print(source_version)
            return 0
        if not args.binary or not args.platform:
            raise PackageError("--binary and --platform are required")
        if args.version is None:
            args.version = source_version
        if not VERSION_LABEL_RE.match(args.version):
            raise PackageError("invalid --version label: {!r}".format(args.version))
        if args.version != source_version:
            raise PackageError(
                "--version {} does not match src/version.hpp {}".format(
                    args.version, source_version
                )
            )
        platform = PLATFORMS[args.platform]
        root_name = "nesolagus-v{}-{}".format(args.version, args.platform)
        archive_name = root_name + platform["ext"]
        out_dir = os.path.abspath(args.out_dir)
        os.makedirs(out_dir, exist_ok=True)

        binary_path = os.path.abspath(args.binary)
        _require_file(binary_path, "engine binary")
        entries = [
            ("{}/{}".format(root_name, platform["binary"]), binary_path, True)
        ]
        for doc in DOC_PATHS:
            doc_path = os.path.join(root, doc)
            _require_file(doc_path, "repository file")
            arc_doc = doc.replace(os.sep, "/")
            entries.append(("{}/{}".format(root_name, arc_doc), doc_path, False))

        archive_path = os.path.join(out_dir, archive_name)
        if platform["ext"] == ".zip":
            write_zip(archive_path, entries)
        else:
            write_tar_gz(archive_path, entries)

        archive_hash = sha256_file(archive_path)
        binary_hash = sha256_file(binary_path)
        checksum_path = archive_path + ".sha256"
        with open(checksum_path, "w", encoding="ascii", newline="\n") as handle:
            handle.write("{}  {}\n".format(archive_hash, archive_name))

        print("archive: {} ({} bytes)".format(archive_path,
                                               os.path.getsize(archive_path)))
        print("sha256: {}".format(archive_hash))
        print("binary_sha256: {}".format(binary_hash))
        print("checksum: {}".format(checksum_path))
        if not args.no_verify:
            version_line, bestmove = verify_archive(
                archive_path, args.platform, root_name, platform["binary"],
                entries, args.version, args.timeout,
            )
            print("verified: packaged files match repository; --version {!r}; "
                  "UCI smoke {}".format(version_line, bestmove))
        else:
            print("verification skipped (--no-verify)")
        return 0
    except (PackageError, OSError) as exc:
        print("error: {}".format(exc), file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
