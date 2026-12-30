#!/usr/bin/python3
# SPDX-License-Identifier: MIT
"""Qualify development or release GUI Silence Cut flows against one synthetic fixture."""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import os
import re
import stat
import struct
import subprocess
import wave
from pathlib import Path
from typing import Any

EXPECTED_DEVELOPMENT_TESTS = "Totals: 3 passed, 0 failed, 1 skipped"
EXPECTED_RELEASE_TESTS = "Totals: 4 passed, 0 failed, 0 skipped"
RELEASE_PROFILE_REVISION = "sha256:e55b87ad4bd136bbcf2d8161ef593e31c2a2a1ec8d13e2e662415e10b716c10e"
RELEASE_PROFILE_BLOB = "sha256:7d722ab0169a7cdf3520fa642f0eec1d586bd1419fe8559c2c356d31da68412a"
EXPECTED_RELEASE_LOSS = [
    {
        "feature_id": "media.audio.encoding-fidelity",
        "outcome": "approximated",
        "basis": "aac-lc-192000-software-v1",
    },
    {
        "feature_id": "media.video.encoding-fidelity",
        "outcome": "approximated",
        "basis": "h264-libx264-crf18-software-v1",
    },
]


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


def parse_overview_evidence(test_text: str) -> dict[str, str]:
    pattern = re.compile(
        r"SYNAPSE_OVERVIEW_(INITIAL|COMMITTED) "
        r"(sha256:[0-9a-f]{64}) (sha256:[0-9a-f]{64}) "
        r"(sha256:[0-9a-f]{64}) ([0-9]+) ([0-9]+) ([0-9]+)"
    )
    matches = pattern.findall(test_text)
    if len(matches) != 2 or {item[0] for item in matches} != {"INITIAL", "COMMITTED"}:
        raise RuntimeError("guided GUI test did not report exact overview evidence")
    values = {item[0]: item[1:] for item in matches}
    initial = values["INITIAL"]
    committed = values["COMMITTED"]
    if initial[3:] != ("512", "1", "0") or committed[3:] != ("512", "2", "0"):
        raise RuntimeError("guided GUI overview counts are outside the qualified fixture")
    if (initial[1] != committed[1] or initial[0] == committed[0]
            or initial[2] == committed[2]):
        raise RuntimeError("guided GUI overview identities do not bind the expected projections")
    return {
        "initial_overview_id": initial[0],
        "waveform_id": initial[1],
        "initial_timeline_projection_id": initial[2],
        "committed_overview_id": committed[0],
        "committed_timeline_projection_id": committed[2],
        "waveform_bins": initial[3],
        "initial_segments": initial[4],
        "committed_segments": committed[4],
    }


def regular_private(path: Path) -> os.stat_result:
    info = path.lstat()
    if not stat.S_ISREG(info.st_mode) or info.st_uid != os.geteuid() or info.st_nlink != 1:
        raise RuntimeError(f"unsafe artifact: {path}")
    if info.st_mode & 0o077:
        raise RuntimeError(f"artifact is not private: {path}")
    return info


def qualify_run(
    root: Path, *, facade: Path, gui_test: Path, media_profile: str,
) -> dict[str, Any]:
    root.mkdir(mode=0o700)
    release = media_profile == "release-v1"
    project = root / "project"
    output_root = root / "output"
    project.mkdir(mode=0o700)
    output_root.mkdir(mode=0o700)
    wav = root / "source.wav"
    source = root / ("source.mp4" if release else "source.mkv")
    lock = root / "provider-lock.json"
    output = output_root / ("result.mp4" if release else "result.mkv")
    write_audio(wav)
    encode = [
        "/usr/bin/ffmpeg", "-nostdin", "-hide_banner", "-loglevel", "error", "-n",
        "-f", "lavfi", "-i", "testsrc2=size=160x90:rate=25:duration=5",
        "-i", str(wav), "-map", "0:v:0", "-map", "1:a:0",
    ]
    if release:
        encode.extend([
            "-c:v", "libx264", "-preset", "medium", "-crf", "18",
            "-profile:v", "high", "-pix_fmt", "yuv420p", "-threads:v", "1",
            "-c:a", "aac", "-b:a", "192k", "-ar", "48000",
        ])
    else:
        encode.extend([
            "-c:v", "ffv1", "-level", "3", "-coder", "1", "-context", "1",
            "-g", "1", "-threads", "1", "-c:a", "pcm_s16le",
        ])
    encode.extend([
        "-fflags", "+bitexact", "-flags:v", "+bitexact", "-flags:a", "+bitexact",
        "-map_metadata", "-1", "-map_chapters", "-1",
    ])
    if release:
        encode.extend(["-movflags", "+faststart", "-f", "mp4"])
    else:
        encode.extend(["-f", "matroska"])
    encode.append(str(source))
    run_logged(
        encode, log=root / "fixture-generation.log", timeout=180,
    )
    refusal_source: Path | None = None
    refusal_project: Path | None = None
    if release:
        refusal_source = root / "refusal-source.mp4"
        refusal_project = root / "refusal-project"
        refusal_project.mkdir(mode=0o700)
        refusal_encode = [
            "testsrc2=size=160x90:rate=60:duration=5"
            if value == "testsrc2=size=160x90:rate=25:duration=5" else value
            for value in encode
        ]
        refusal_encode[-1] = str(refusal_source)
        run_logged(
            refusal_encode, log=root / "refusal-fixture-generation.log", timeout=180,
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
        "SYNAPSE_VIDEO_MEDIA_PROFILE": media_profile,
    }
    if release:
        assert refusal_source is not None and refusal_project is not None
        env.update({
            "SYNAPSE_VIDEO_REFUSAL_SOURCE": str(refusal_source),
            "SYNAPSE_VIDEO_REFUSAL_PROJECT": str(refusal_project),
            "SYNAPSE_VIDEO_REFUSAL_RULE": "input.frame-rate",
        })
    test_result = run_logged(
        [str(gui_test), "-v1"], log=root / "guided-e2e.log", env=env, timeout=900,
    )
    test_text = test_result.stdout.decode("utf-8", "replace")
    expected_tests = EXPECTED_RELEASE_TESTS if release else EXPECTED_DEVELOPMENT_TESTS
    if expected_tests not in test_text:
        raise RuntimeError("guided GUI test did not report its complete pass set")
    overview_evidence = parse_overview_evidence(test_text)
    if release and refusal_project is not None and any(refusal_project.iterdir()):
        raise RuntimeError("release refusal wrote into the project directory")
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
    feature_loss: list[dict[str, str]] = []
    if release:
        blobs = revision["content"].get("capability_blobs")
        if not isinstance(blobs, list) or len(blobs) != 1:
            raise RuntimeError("release GUI project does not retain one profile capability blob")
        blob = blobs[0]
        if not isinstance(blob, dict) or any((
            blob.get("schema") != "synapse.video.capability-blob/v1",
            blob.get("payload_schema") != "synapse.video.release-media-profile/v1",
            blob.get("content_sha256") != RELEASE_PROFILE_BLOB,
            blob.get("blob_id") != RELEASE_PROFILE_BLOB,
            blob.get("required_for_write") is not True,
        )):
            raise RuntimeError("release GUI project capability blob is not the frozen profile")
        receipts = list((output_root / ".synapse-video-receipts").glob("*.json"))
        if len(receipts) != 1:
            raise RuntimeError("release GUI flow does not have one durable delivery receipt")
        receipt = json.loads(receipts[0].read_text(encoding="utf-8"))
        feature_loss = receipt.get("actual_feature_loss")
        if feature_loss != EXPECTED_RELEASE_LOSS:
            raise RuntimeError("release GUI receipt does not preserve exact feature-loss outcomes")
        output_profile = receipt.get("verification", {}).get("output_profile", {})
        if output_profile.get("media_profile_revision_id") != RELEASE_PROFILE_REVISION:
            raise RuntimeError("release GUI receipt does not bind the frozen media profile")
    for path in root.rglob("*"):
        if path.is_symlink():
            raise RuntimeError(f"qualification contains a symlink: {path}")
    return {
        "media_profile": media_profile,
        "release_profile_revision_id": RELEASE_PROFILE_REVISION if release else None,
        "feature_loss": feature_loss,
        "release_refusal_rule": "input.frame-rate" if release else None,
        "release_refusal_no_write": "PASS" if release else None,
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
        "overview_evidence": overview_evidence,
        "gui_test_log_sha256": sha256(root / "guided-e2e.log"),
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--facade", required=True)
    parser.add_argument("--gui-test", required=True)
    parser.add_argument("--output", required=True)
    parser.add_argument(
        "--media-profile", choices=("development", "release-v1"),
        default="development",
    )
    args = parser.parse_args()
    facade = Path(args.facade).resolve(strict=True)
    gui_test = Path(args.gui_test).resolve(strict=True)
    output = Path(args.output).absolute()
    if output.exists() or output.is_symlink():
        raise SystemExit("output must not already exist")
    output.mkdir(mode=0o700, parents=False)
    os.umask(0o077)
    run_a = qualify_run(
        output / "run-a", facade=facade, gui_test=gui_test,
        media_profile=args.media_profile,
    )
    run_b = qualify_run(
        output / "run-b", facade=facade, gui_test=gui_test,
        media_profile=args.media_profile,
    )
    semantic_keys = (
        "source_sha256", "source_size", "output_sha256", "output_size",
        "output_mode", "project_content_id", "provider_lock_id",
        "media_profile", "release_profile_revision_id", "feature_loss",
        "release_refusal_rule", "release_refusal_no_write",
    )
    semantic_equal = all(run_a[key] == run_b[key] for key in semantic_keys)
    stable_overview_keys = (
        "waveform_id", "initial_timeline_projection_id",
        "committed_timeline_projection_id", "waveform_bins",
        "initial_segments", "committed_segments",
    )
    semantic_equal = semantic_equal and all(
        run_a["overview_evidence"][key] == run_b["overview_evidence"][key]
        for key in stable_overview_keys
    )
    if not semantic_equal:
        raise RuntimeError("independent guided runs are not semantically reproducible")
    result = {
        "schema": "synapse.video.guided-review-qualification/v1",
        "result": "PASS",
        "workflow": "guided-silence-review-replan-preview-apply-deliver",
        "media_profile": args.media_profile,
        "runs": [run_a, run_b],
        "semantic_reproducibility": "PASS",
        "keyboard_review_toggle": "PASS",
        "provider_derived_overview": "PASS",
        "source_immutability": "PASS",
        "release_refusal_no_write": "PASS" if args.media_profile == "release-v1" else "not-applicable",
        "publication_policy": "private-no-overwrite",
        "qualification_boundary": (
            "One synthetic CFR25 H.264/AAC release fixture or RGB/PCM development fixture "
            "with a 512-bin provider waveform and initial/committed timeline projections under "
            "the offscreen Qt platform; no audible-device, arbitrary-media, translation, "
            "package, target-hardware or general release claim"
        ),
    }
    path = output / "qualification.json"
    path.write_text(json.dumps(result, ensure_ascii=False, sort_keys=True, indent=2) + "\n", encoding="utf-8")
    os.chmod(path, 0o600)
    print(json.dumps(result, ensure_ascii=False, sort_keys=True, separators=(",", ":")))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
