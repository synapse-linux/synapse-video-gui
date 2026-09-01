#!/usr/bin/python3
"""Qualify the bounded guided Silence Cut review flow against one synthetic fixture."""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import os
import stat
import struct
import subprocess
import wave
from pathlib import Path
from typing import Any

EXPECTED_TESTS = "Totals: 3 passed, 0 failed, 0 skipped"


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        while chunk := stream.read(1024 * 1024):
            digest.update(chunk)
    return "sha256:" + digest.hexdigest()


def write_audio(path: Path) -> None:
    rate = 48_000
    with wave.open(str(path), "wb") as stream:
        stream.setnchannels(1)
        stream.setsampwidth(2)
        stream.setframerate(rate)
        data = bytearray()
        for index in range(rate * 5):
            time = index / rate
            active = time < 1 or 2 <= time < 3 or 4 <= time < 5
            sample = int(10_000 * math.sin(2 * math.pi * 440 * time)) if active else 0
            data.extend(struct.pack("<h", sample))
        stream.writeframes(data)


def run_logged(arguments: list[str], *, log: Path, env: dict[str, str] | None = None,
               timeout: int = 900) -> subprocess.CompletedProcess[bytes]:
    result = subprocess.run(
        arguments,
        stdin=subprocess.DEVNULL,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        env=env,
        timeout=timeout,
        check=False,
    )
    log.write_bytes(result.stdout)
    os.chmod(log, 0o600)
    if result.returncode != 0:
        raise RuntimeError(f"command failed ({result.returncode}): {arguments[0]}")
    return result


def regular_private(path: Path) -> os.stat_result:
    info = path.lstat()
    if not stat.S_ISREG(info.st_mode) or info.st_uid != os.geteuid() or info.st_nlink != 1:
        raise RuntimeError(f"unsafe artifact: {path}")
    if info.st_mode & 0o077:
        raise RuntimeError(f"artifact is not private: {path}")
    return info


def qualify_run(root: Path, *, facade: Path, gui_test: Path) -> dict[str, Any]:
    root.mkdir(mode=0o700)
    project = root / "project"
    output_root = root / "output"
    project.mkdir(mode=0o700)
    output_root.mkdir(mode=0o700)
    wav = root / "source.wav"
    source = root / "source.mkv"
    lock = root / "provider-lock.json"
    output = output_root / "result.mkv"
    write_audio(wav)
    run_logged(
        [
            "/usr/bin/ffmpeg", "-nostdin", "-hide_banner", "-loglevel", "error",
            "-f", "lavfi", "-i", "testsrc2=size=160x90:rate=25:duration=5",
            "-i", str(wav), "-map", "0:v:0", "-map", "1:a:0",
            "-c:v", "ffv1", "-level", "3", "-coder", "1", "-context", "1",
            "-g", "1", "-threads", "1", "-c:a", "pcm_s16le",
            "-fflags", "+bitexact", "-flags:v", "+bitexact", "-flags:a", "+bitexact",
            "-map_metadata", "-1", "-f", "matroska", str(source),
        ],
        log=root / "fixture-generation.log",
        timeout=180,
    )
    source_preimage = sha256(source)
    lock_result = run_logged(
        [str(facade), "provider-lock", "create", "--output", str(lock)],
        log=root / "provider-lock-create.log",
        env={"LANG": "C.UTF-8", "LC_ALL": "C.UTF-8", "PATH": "/usr/bin", "TZ": "UTC"},
        timeout=300,
    )
    lock_terminal = json.loads(lock_result.stdout)
    env = {
        "HOME": "/nonexistent",
        "LANG": "C.UTF-8",
        "LC_ALL": "C.UTF-8",
        "PATH": "/usr/bin",
        "TZ": "UTC",
        "QT_QPA_PLATFORM": "offscreen",
        "QT_LOGGING_RULES": "qt.multimedia.*=false",
        "SYNAPSE_VIDEO_FACADE": str(facade),
        "SYNAPSE_VIDEO_GUIDED_SOURCE": str(source),
        "SYNAPSE_VIDEO_GUIDED_PROJECT": str(project),
        "SYNAPSE_VIDEO_PROVIDER_LOCK": str(lock),
        "SYNAPSE_VIDEO_GUIDED_OUTPUT": str(output),
    }
    test_result = run_logged(
        [str(gui_test), "-v1"], log=root / "guided-e2e.log", env=env, timeout=900,
    )
    test_text = test_result.stdout.decode("utf-8", "replace")
    if EXPECTED_TESTS not in test_text:
        raise RuntimeError("guided GUI test did not report its complete pass set")
    if sha256(source) != source_preimage:
        raise RuntimeError("source preimage changed during the guided flow")
    output_info = regular_private(output)
    if stat.S_IMODE(output_info.st_mode) != 0o600:
        raise RuntimeError("published output mode is not exactly 0600")
    head = (project / "HEAD").read_text(encoding="utf-8").strip()
    if not head.startswith("sha256:") or len(head) != 71:
        raise RuntimeError("project HEAD is malformed")
    revision_path = project / "revisions" / "sha256" / f"{head[7:]}.json"
    revision = json.loads(revision_path.read_text(encoding="utf-8"))
    canonical_revision = json.dumps(
        revision, ensure_ascii=False, sort_keys=True, separators=(",", ":"),
    ).encode("utf-8")
    revision_id = "sha256:" + hashlib.sha256(canonical_revision).hexdigest()
    if revision_id != head:
        raise RuntimeError("project revision identity does not match HEAD")
    for path in root.rglob("*"):
        if path.is_symlink():
            raise RuntimeError(f"qualification contains a symlink: {path}")
    return {
        "source_sha256": source_preimage,
        "source_size": str(source.stat().st_size),
        "output_sha256": sha256(output),
        "output_size": str(output_info.st_size),
        "output_mode": format(stat.S_IMODE(output_info.st_mode), "04o"),
        "project_head": head,
        "project_content_id": revision["content_id"],
        "project_revision_count": str(len(list((project / "revisions" / "sha256").glob("*.json")))),
        "project_receipt_count": str(len(list((project / "receipts" / "sha256").glob("*.json")))),
        "provider_lock_id": lock_terminal["lock_id"],
        "gui_test_log_sha256": sha256(root / "guided-e2e.log"),
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--facade", required=True)
    parser.add_argument("--gui-test", required=True)
    parser.add_argument("--output", required=True)
    args = parser.parse_args()
    facade = Path(args.facade).resolve(strict=True)
    gui_test = Path(args.gui_test).resolve(strict=True)
    output = Path(args.output).absolute()
    if output.exists() or output.is_symlink():
        raise SystemExit("output must not already exist")
    output.mkdir(mode=0o700, parents=False)
    os.umask(0o077)
    run_a = qualify_run(output / "run-a", facade=facade, gui_test=gui_test)
    run_b = qualify_run(output / "run-b", facade=facade, gui_test=gui_test)
    semantic_keys = (
        "source_sha256", "source_size", "output_sha256", "output_size",
        "output_mode", "project_content_id", "provider_lock_id",
    )
    semantic_equal = all(run_a[key] == run_b[key] for key in semantic_keys)
    if not semantic_equal:
        raise RuntimeError("independent guided runs are not semantically reproducible")
    result = {
        "schema": "synapse.video.guided-review-qualification/v1",
        "result": "PASS",
        "workflow": "guided-silence-review-replan-preview-apply-deliver",
        "runs": [run_a, run_b],
        "semantic_reproducibility": "PASS",
        "keyboard_review_toggle": "PASS",
        "source_immutability": "PASS",
        "publication_policy": "private-no-overwrite",
        "qualification_boundary": (
            "One synthetic CFR25 RGB/PCM fixture under the offscreen Qt platform; "
            "no audible-device, arbitrary-media, translation, package, target-hardware or release claim"
        ),
    }
    path = output / "qualification.json"
    path.write_text(json.dumps(result, ensure_ascii=False, sort_keys=True, indent=2) + "\n", encoding="utf-8")
    os.chmod(path, 0o600)
    print(json.dumps(result, ensure_ascii=False, sort_keys=True, separators=(",", ":")))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
