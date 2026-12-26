<!-- SPDX-License-Identifier: MIT -->
# ADR-0003: Pre-Validated Sandbox Provider Lock and 4-Pipe Live RGB24/PCM Preview

- **Status:** Accepted
- **Date:** 2026-09-01
- **Baseline:** `develop@8d12736` (`ca9524f`, `212fe5c`, `de9e34a`)

## Context

Live Silence Cut review requires decoding proposal ranges and full committed timelines into visible video frames and playable audio without embedding a media decoder in Qt, leaking writable host paths to preview providers, or opening raw media pipes to an unsandboxed or unrecognized provider configuration.

## Decision

1. Before creating media pipes or launching `synapse-video preview playback`, `PreviewSessionClient::loadExpectedProvider()` (`gui/preview_session_client.cpp`) opens `--provider-lock` with `O_RDONLY | O_CLOEXEC | O_NOFOLLOW` and requires:
   - Regular, single-link, uid-owned, mode-`0600`-compatible (`(st_mode & 0077) == 0`), non-symlink file `<= 4 MiB` conforming to `synapse.video.provider-lock/v1`.
   - Exact sandbox profile `org.synapse.video.sandbox.provider-bounded-v1` (major `1`, revision `sha256:1568b2638d15ee08988f12d2acec5ae81b9ebf07996b17a4b9ff6685859e1f5d`) with pinned resource/isolation bounds (`1073741824` B RAM, `0` swap, `64` tasks, `800%` CPU, `private-namespace` network, `host-read-only` root, `inherited-descriptors-only` writes, `private-tmpfs` for `/tmp` and `/run`, 7 namespaces, `drop-all` capabilities, `no_new_privileges`, `parent_death=kill`, `scope_kill_mode=control-group`).
   - Exactly two pinned sandbox tools: `org.containers.bubblewrap` and `org.freedesktop.systemd-run`.
   - One `provider.preview` (`org.synapse.video.preview`) entry declaring capability `runtime.sandbox`, two adapter profiles (`*.preview.decode-v1`, `*.timeline-waveform.s16-peak-512-v1`), and the exact two canonical SHA-256 qualification record IDs.
2. Create three non-blocking `O_CLOEXEC` pipes (cleared to inheritable in the child modifier) plus child `stdin` control — four channels total: `--events-fd` (JSONL), `--control-stdin` (`preview-control/v1` / `cancel/v1`), `--video-fd` (raw `rgb24`), and `--audio-fd` (raw `s16le`). No file descriptor numbers appear in JSON payloads.
3. Validate `preview-open-result/v1`, monotonic `preview-event/v1`, negotiated byte ceilings (`<= 1 GiB` video, `<= 256 MiB` audio, `8 MiB` audio buffer), exact frame boundaries (`width * height * 3`), and correlated `preview-close-receipt/v1` on exit; render frames via `QImage::Format_RGB888` and stream PCM to `QAudioSink` (`QAudioFormat::Int16`, `256 KiB` buffer) when a compatible audio device exists.

## Consequences

- **Positive:** Fail-closed client refusal before launching playback against an unqualified lock; zero media-decoder dependency in Qt; bounded memory and clean process teardown on protocol violation or cancellation.
- **Negative:** Client-side lock validation is an additional refusal gate only — `synapse-video` remains the authoritative lock/registry hash verifier and sandbox executor. Offscreen CI tests discard PCM, so audible-device behavior remains separately unqualified.
