<!-- SPDX-License-Identifier: MIT -->
# Synapse Video GUI

[![License: MIT](https://img.shields.io/badge/license-MIT-blue)](LICENSE)

`synapse-video-gui` (`0.1.0-dev6`) is a minimal C++17 Qt 6 Widgets + Multimedia desktop projection of the `synapse-video` Silence Cut CLI workflow. It owns no media inspection, silence analysis, timeline mutation, authorization, render, or publication semantics; all media and project authority remains in the administrator-selected `synapse-video` façade and its sandboxed providers.

> **Maturity:** **Unqualified prototype.** This repository carries no package, installation, deployment, or general release claim. Automated qualification covers offscreen synthetic fixtures only (`QT_QPA_PLATFORM=offscreen`, discarded PCM); native display rendering, audible-device playback, physical assistive-technology/RTL review, arbitrary media, and human translations remain unqualified.

## Key Features

- **15-Stage Silence Cut Projection** — Guides explicit `release-v1` (consumer MP4/H.264/AAC) or `development` (Matroska/FFV1/PCM) profile selection, source qualification, project initialization, overview, analysis, proposal review, re-plan, preview, apply, and no-overwrite delivery.
- **Zero Shell or Media-Engine Invocation** — Invokes one administrator-selected absolute `synapse-video` path via direct `QProcess` argv with a sanitized environment (`tools/check-source.py` enforces zero `ffmpeg`, `ffprobe`, `system()`, or `popen()` calls).
- **SHA-256 Verified Overview & Review** — `TimelineOverviewWidget` recomputes canonical SHA-256 identities for the provider-authored 512-bin waveform and timeline projection; `CutReviewModel` projects keyboard-checkable `Remove`/`Keep` decisions into private mode-`0600` no-overwrite review intents.
- **Pre-Validated Sandboxed Live Preview** — Before opening 4 ephemeral pipes (events, control, RGB24 video to `QImage`, s16le PCM to `QAudioSink`), `PreviewSessionClient` validates the private provider lock (`org.synapse.video.sandbox.provider-bounded-v1`, two pinned sandbox tools, `runtime.sandbox`, and two qualification record IDs).
- **Plan-ID-Bound Lossy Consent & Reconcile-Only Latch** — Requires explicit keyboard consent bound to the current delivery `plan_id` for both `approximated` consumer MP4 fidelity outcomes, retires apply authorization on completion or failure, and exposes read-only reconciliation without retrying ambiguous writes.
- **64 Pinned Locale Catalogs** — Embeds all 64 pinned Synapse locale `.qm` catalogs with deterministic `en_US` source/fallback (214 complete `en_US` messages; 63 generated development fallback catalogs) and locale-driven RTL layout direction (`--locale ar` tested offscreen).

## Quick Start

### Prerequisites

- Linux host with a C++17 compiler, `pkg-config`, `python3`, `qmake6`, `lrelease6`, and Qt 6 development libraries (`Qt6Core`, `Qt6Gui`, `Qt6Widgets`, `Qt6Multimedia`, `Qt6Test`).
- A built `synapse-video` façade binary at an administrator-selected absolute path.

### Build and Verify

```sh
# Static localization (64 locales / 214 en_US messages) and source-boundary checks
make check

# Build synapse-video-gui and run offscreen contract, RTL, and invalid-locale tests
make test FACADE=/absolute/path/to/synapse-video

# Optional offscreen E2E targets against prepared fixtures and a real façade
make test-preview-e2e
make test-guided-e2e
```

To run the prototype interactively against a pinned façade and optional locale:

```sh
./build/synapse-video-gui --facade /absolute/path/to/synapse-video --locale en_US
```

## Documentation

- **[User Manual](docs/usermanual/index.adoc)** — End-user guide for façade/lock setup, the 15-stage Silence Cut workflow, `--locale`/RTL usage, and troubleshooting.
- **[Architecture (arc42)](docs/arc42/arc42-template.adoc)** — System context, C4 views, runtime flows, quality requirements, technical risks, ADRs, and appendices indexing [architecture.md](docs/architecture.md), [localization.md](docs/localization.md), [qualification.md](docs/qualification.md), [CHANGELOG.md](CHANGELOG.md), and [AGENTS.md](AGENTS.md).

## Contributing

Development follows Git Flow (`feature/*` branches from and into `develop`). Review [AGENTS.md](AGENTS.md) before modifying contracts, localization catalogs, or workflow boundaries, and run `make check` and `make test` prior to review.

## License

First-party source and documentation are licensed under the MIT License; see [LICENSE](LICENSE).
