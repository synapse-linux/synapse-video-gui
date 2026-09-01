# Synapse Video GUI

Synapse Video GUI is a deliberately minimal Qt 6 projection of the `synapse-video` Silence Cut CLI workflow. It owns no media inspection, silence analysis, timeline mutation, authorization, render or publication semantics.

## Development slice

The GUI accepts one administrator-selected absolute façade path and invokes it with direct `QProcess` argv. It lets the user provide a local source, private project root, provider lock and bounded Silence Cut parameters, then projects these exact CLI stages:

1. explicitly choose the frozen release profile or the separate development profile;
2. in release mode, qualify the source and materialize its exact profile revision, combination and content preimage before project creation;
3. initialize the canonical project with the same selected profile;
4. load a provider-derived 512-bin waveform and canonical segment/transition overview for the exact current revision;
5. analyze and produce immutable timeline plan;
6. overlay every provider-authored removal proposal and display the exact plan identity;
7. capture a complete Remove/Keep decision set and request a provider-side re-plan without repeating analysis;
8. preview an aligned proposal range before mutation;
9. obtain explicit consent for the exact reviewed timeline plan and retire the stale overview when apply starts;
10. load the new revision's provider-derived timeline overview;
11. open a provider-owned read-only playback session over the committed full result;
12. display negotiated RGB24 frames, route PCM to Qt audio, and project play/pause/seek/close/cancel controls;
13. plan a new no-overwrite delivery using the profile-compatible output;
14. for consumer MP4, display the exact audio/video `approximated` outcomes and require consent bound to that plan ID;
15. validate the publication receipt and reconcile a possibly ambiguous write without retrying it.

The GUI never invokes FFmpeg, decodes the source, maps timeline ranges or constructs filter graphs. `TimelineOverviewWidget` strictly validates and paints provider-authored peak, placement, transition and identity data; its proposal overlays come only from the existing review contract. `CutReviewModel` validates and projects provider-authored observation/removal/preview ranges, while the façade owns canonical review-decision and operation construction. One-shot operations use separate progress/control descriptors; playback uses provider-negotiated raw RGB24/PCM pipes. Before playback, the client reads a private regular provider lock and requires the exact sandbox profile, two pinned sandbox tools, the provider's `runtime.sandbox` capability and two canonical qualification record IDs. The façade remains the authority that verifies lock/registry hashes and executes the sandbox. Every event is duplicate-key-scanned, exact-major/correlation/sequence validated and bounded before UI state advances.

## Maturity

This is an **unqualified prototype**. It has no package, installation, deployment or general release claim. Two-run offscreen development and frozen-profile release flows pass, including deterministic provider-waveform/timeline identities and one exact 60 fps refusal with no project write. The release result applies only to the named synthetic CFR25 H.264 High/AAC LC fixture and the already frozen profile. Accessible metadata, keyboard proposal/feature-loss controls and Arabic offscreen RTL layout are covered, but hands-on assistive technology, physical keyboard/RTL review, audible-device behavior, arbitrary media/ranges and complete translations remain future work.

The build creates all 64 pinned locale catalogs. Only `en_US` is authoritative source copy; other catalogs intentionally contain English fallback text and are development fallbacks, not completed translations.

## Build and test

```text
make test FACADE=/absolute/path/to/synapse-video
```

The gate runs strict C++17 compilation, localization/source checks, fifteen Qt behavior tests, a real façade capabilities invocation, fake exact-major control/media sessions, release preflight coverage, guided re-plan coverage, Arabic RTL construction and invalid-locale fallback smoke.

A separately prepared source/project fixture can execute the real pinned preview provider through the GUI client:

```text
make build/test-preview-e2e
QT_QPA_PLATFORM=offscreen \
SYNAPSE_VIDEO_FACADE=/absolute/path/to/synapse-video \
SYNAPSE_VIDEO_PROVIDER_LOCK=/absolute/path/to/provider-lock.json \
SYNAPSE_VIDEO_PREVIEW_SOURCE=/absolute/path/to/source.mkv \
SYNAPSE_VIDEO_PREVIEW_PROJECT=/absolute/path/to/private-project \
SYNAPSE_VIDEO_PREVIEW_REVISION=sha256:<revision> \
build/test-preview-e2e
```

The offscreen E2E intentionally discards PCM and therefore is not an audible-device qualification.

Build and execute the complete guided review fixture through the real façade:

```text
make build/test-guided-e2e
python3 tools/qualify_guided_review.py \
  --facade /absolute/path/to/synapse-video \
  --gui-test /absolute/path/to/build/test-guided-e2e \
  --media-profile release-v1 \
  --output /absolute/new/private/audit-directory
```

The qualifier performs two independent source → provider overview → review → re-plan → proposal preview → apply → refreshed overview → full preview → delivery flows and compares waveform, timeline, project and output identities. In `release-v1` mode it also executes one exact-profile refusal, proves the project directory remains empty, checks the capability blob and validates the durable feature-loss receipt. Omitting `--media-profile` retains the development archive regression. Both modes remain synthetic offscreen qualifications.

## License

First-party source is MIT licensed.
