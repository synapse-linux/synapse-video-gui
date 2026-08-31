# Synapse Video GUI

Synapse Video GUI is a deliberately minimal Qt 6 projection of the `synapse-video` Silence Cut CLI workflow. It owns no media inspection, silence analysis, timeline mutation, authorization, render or publication semantics.

## Development slice

The GUI accepts one administrator-selected absolute façade path and invokes it with direct `QProcess` argv. It lets the user provide a local source, private project root, provider lock and bounded Silence Cut parameters, then projects these exact CLI stages:

1. initialize canonical project;
2. analyze and produce immutable timeline plan;
3. display the exact plan and identities;
4. obtain explicit consent for timeline apply;
5. open a provider-owned read-only playback session over the committed revision or exact range;
6. display negotiated RGB24 frames, route PCM to Qt audio, and project play/pause/seek/close/cancel controls;
7. plan a new no-overwrite delivery;
8. obtain independent export consent;
9. reconcile a possibly ambiguous write without retrying it.

The GUI never invokes FFmpeg, decodes the source, maps timeline ranges or constructs filter graphs. It only consumes provider-negotiated raw RGB24/PCM pipes for presentation. Every session event is duplicate-key-scanned, exact-major/correlation/sequence validated and byte-bounded before UI state advances; one correlated close receipt terminates the session.

## Maturity

This is an **unqualified prototype**. It has no package, installation, deployment or release claim. One synthetic provider/GUI playback fixture passes, but audible-device behavior, arbitrary media/ranges, accessibility review, keyboard-only/RTL hands-on UX qualification and complete translations remain future work.

The build creates all 64 pinned locale catalogs. Only `en_US` is authoritative source copy; other catalogs intentionally contain English fallback text and are development fallbacks, not completed translations.

## Build and test

```text
make test FACADE=/absolute/path/to/synapse-video
```

The gate runs strict C++17 compilation, localization/source checks, ten Qt tests, a real façade capabilities invocation, a fake exact-major raw-endpoint session, Arabic/offscreen construction and invalid-locale fallback smoke.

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

## License

First-party source is MIT licensed.
