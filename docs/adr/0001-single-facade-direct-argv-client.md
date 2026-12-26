<!-- SPDX-License-Identifier: MIT -->
# ADR-0001: Single-Façade Direct-Argv `QProcess` Client with Zero Media-Engine Dependency

- **Status:** Accepted
- **Date:** 2026-08-31
- **Baseline:** `develop@8d12736` (`c91d878`, `394ea88`)

## Context

`synapse-video-gui` projects the Silence Cut workflow implemented by the `synapse-video` CLI and its pinned providers. Allowing the GUI to invoke shells, search `PATH`, call media engines directly (`ffmpeg` / `ffprobe`), or read/mutate canonical project structures on its own would split security, determinism, and authorization authority across two codebases and bypass provider-lock verification.

## Decision

1. Require one administrator-selected absolute path via `--facade <path>` at startup (`gui/main.cpp` exits with code `2` if non-absolute).
2. Execute `synapse-video` solely through `QProcess` with direct `argv` arrays (`ContractClient` and `PreviewSessionClient`), verifying at launch that the target is an absolute, regular, non-symlink executable.
3. Strip and pin the child process environment (`HOME=/nonexistent`, `LANG=C.UTF-8`, `LC_ALL=C.UTF-8`, `PATH=/usr/bin`, `TZ=UTC`), set working directory to `/`, and apply `QProcess::UnixProcessFlag::ResetSignalHandlers | QProcess::UnixProcessFlag::DisableCoreDumps`.
4. Prohibit all shell execution (`std::system`, `system`, `popen`, `shell=true`) and direct media-engine references (`ffmpeg`, `ffprobe`) inside `gui/*.cpp`, enforced continuously by `tools/check-source.py` during `make check`.

## Consequences

- **Positive:** Single point of media, timeline, authorization, and sandbox enforcement in `synapse-video`; translated UI labels can never leak into commands or `argv`; static CI check prevents regressions.
- **Negative:** Every visual feature (overview waveform, review proposals, preview playback) requires an explicit versioned `synapse-video` contract rather than an in-process library call.
- **Boundary:** The GUI remains a thin presentation and ephemeral workflow projection; all authoritative state transitions occur inside the façade and its providers.
