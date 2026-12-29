#!/usr/bin/env python3
"""Selftest QGit via QGIT_CTRL_SOCK against immutable qgit.git history."""

import argparse
import json
import os
import socket
import subprocess
import sys
import tempfile
import time


MASTER_SHA = "7d54e41"
PR182_SHA = "4dc347f"
RENAME_MERGE_SHA = "237934f"
PR177_SHA = "04ebbf0"
RANGE_SPEC = f"qgit-2.13..{MASTER_SHA}"
EXPECTED_ROWS = 21  # qgit-2.13..7d54e41 (20) + boundary (clean QSettings)
EXPECTED_RENAME_ROWS = 3


def send(sock_path, cmd):
    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as s:
        s.settimeout(5.0)
        s.connect(sock_path)
        s.sendall((cmd + "\n").encode("utf-8"))
        data = b""
        while b"\n" not in data:
            chunk = s.recv(4096)
            if not chunk:
                break
            data += chunk
        return data.decode("utf-8").strip()


def wait_ready(sock_path, timeout=15.0):
    deadline = time.time() + timeout
    while time.time() < deadline:
        if os.path.exists(sock_path):
            try:
                if send(sock_path, "ping") == "ok pong":
                    raw = send(sock_path, "state")
                    st = json.loads(raw)
                    if st["rows"] > 0:
                        return st
            except (OSError, json.JSONDecodeError):
                pass
        time.sleep(0.1)
    raise RuntimeError("qgit control socket did not become ready")


def wait_for(sock_path, pred, timeout=5.0):
    deadline = time.time() + timeout
    last = None
    while time.time() < deadline:
        last = json.loads(send(sock_path, "state"))
        if pred(last):
            return last
        time.sleep(0.05)
    return last


def step(msg, delay=0.0):
    print(f"doing: {msg}", file=sys.stderr, flush=True)
    if delay > 0:
        time.sleep(delay)


def main():
    ap = argparse.ArgumentParser(
        description="Selftest QGit against immutable upstream qgit.git history."
    )
    ap.add_argument("qgit_bin", nargs="?", default="./build/qgit")
    ap.add_argument("repo_dir", nargs="?", default=".")
    ap.add_argument(
        "--delay",
        type=float,
        default=0.0,
        help="seconds to pause between actions so a reviewer can watch",
    )
    args = ap.parse_args()

    # Preflight immutable refs exist in repo_dir
    for ref in ("qgit-2.13", MASTER_SHA):
        rc = subprocess.call(
            ["git", "-C", args.repo_dir, "cat-file", "-e", ref],
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )
        if rc != 0:
            raise SystemExit(f"missing required ref '{ref}' in {args.repo_dir}")

    with tempfile.TemporaryDirectory(prefix="qgit-selftest-") as td:
        sock_path = os.path.join(td, "ctrl.sock")
        assert len(sock_path.encode("utf-8")) < 108, "socket path too long"
        err_path = os.path.join(td, "qgit.stderr")
        cfg_dir = os.path.join(td, "config")
        os.makedirs(cfg_dir, exist_ok=True)
        env = os.environ.copy()
        env["QGIT_CTRL_SOCK"] = sock_path
        env["XDG_CONFIG_HOME"] = cfg_dir
        step(f"launching {args.qgit_bin} {RANGE_SPEC} in {args.repo_dir}")
        with open(err_path, "w+b") as err_f:
            proc = subprocess.Popen(
                [os.path.abspath(args.qgit_bin), RANGE_SPEC],
                cwd=args.repo_dir,
                env=env,
                stdout=subprocess.DEVNULL,
                stderr=err_f,
            )
            failed = False
            try:
                st = wait_ready(sock_path)
                st = wait_for(sock_path, lambda s: s["rows"] == EXPECTED_ROWS)
                assert st["rows"] == EXPECTED_ROWS, (
                    f"expected {EXPECTED_ROWS} rows, got {st}"
                )
                print(f"PASS: initial rows == {st['rows']}")

                # Known immutable SHAs
                for short in (MASTER_SHA, PR182_SHA, RENAME_MERGE_SHA, PR177_SHA):
                    step(f"selecting known commit {short}", args.delay)
                    res = send(sock_path, f"select {short}")
                    assert res.startswith("ok "), f"select {short} failed: {res}"
                    s = json.loads(send(sock_path, "state"))
                    assert s["curSha"].startswith(short), (
                        f"expected {short}, got {s}"
                    )
                print("PASS: known SHAs selectable (master, PR#182, 237934f, PR#177)")

                # Scroll by row index
                step("scrolling to row 5", args.delay)
                assert send(sock_path, "scroll 5").startswith("ok ")
                sr = json.loads(send(sock_path, "state"))
                assert sr["curRow"] == 5, f"expected row 5, got {sr}"
                print(f"PASS: scroll row 5 -> {sr['curSha'][:7]}")

                # Async filter: 'rename' -> re-filter 'antialias' -> clear
                step("filtering for 'rename'", args.delay)
                assert send(sock_path, "filter rename") == "ok"
                flt = wait_for(
                    sock_path,
                    lambda s: s["filtered"] and s["rows"] == EXPECTED_RENAME_ROWS,
                )
                assert flt["filtered"] and flt["rows"] == EXPECTED_RENAME_ROWS, (
                    f"expected {EXPECTED_RENAME_ROWS} rows for 'rename': {flt}"
                )
                step("re-filtering directly for 'antialias'", args.delay)
                assert send(sock_path, "filter antialias") == "ok"
                flt2 = wait_for(
                    sock_path,
                    lambda s: s["filtered"] and s["rows"] == 2,
                )
                assert flt2["filtered"] and flt2["rows"] == 2, (
                    f"expected 2 rows for 'antialias': {flt2}"
                )
                step("clearing filter", args.delay)
                assert send(sock_path, "filter ") == "ok"
                unflt = wait_for(
                    sock_path,
                    lambda s: not s["filtered"] and s["rows"] == EXPECTED_ROWS,
                )
                assert not unflt["filtered"] and unflt["rows"] == EXPECTED_ROWS, (
                    f"unfilter did not restore {EXPECTED_ROWS} rows: {unflt}"
                )
                print(
                    f"PASS: filter ({EXPECTED_ROWS} -> {flt['rows']} "
                    f"-> {flt2['rows']} -> {unflt['rows']})"
                )

                # PNG snapshot over control socket
                png = os.path.join(td, "selftest.png")
                step(f"capturing snapshot to {png}", args.delay)
                res = send(sock_path, f"snap {png}")
                assert res == f"ok {png}" and os.path.getsize(png) > 0, (
                    f"snap failed: {res}"
                )
                print(f"PASS: snap ({os.path.getsize(png)} bytes)")

                step("quitting qgit cleanly", args.delay)
                assert send(sock_path, "quit") == "ok"
                proc.wait(timeout=5)
                print("ALL SELFTEST CHECKS PASSED")
            except Exception:
                failed = True
                raise
            finally:
                if proc.poll() is None:
                    proc.terminate()
                    try:
                        proc.wait(timeout=3)
                    except subprocess.TimeoutExpired:
                        proc.kill()
                        proc.wait(timeout=2)
                if failed:
                    err_f.seek(0)
                    txt = err_f.read().decode("utf-8", errors="replace")
                    if txt:
                        print("--- qgit stderr ---\n" + txt, file=sys.stderr)


if __name__ == "__main__":
    main()
