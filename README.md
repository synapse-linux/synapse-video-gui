# Synapse Video GUI

Synapse Video GUI is a deliberately minimal Qt 6 projection of the `synapse-video` Silence Cut CLI workflow. It owns no media inspection, silence analysis, timeline mutation, authorization, render or publication semantics.

## Development slice

The GUI accepts one administrator-selected absolute façade path and invokes it with direct `QProcess` argv. It lets the user provide a local source, private project root, provider lock and bounded Silence Cut parameters, then projects these exact CLI stages:

1. initialize canonical project;
2. analyze and produce immutable timeline plan;
3. display the exact plan and identities;
4. obtain explicit consent for timeline apply;
5. render offline preview evidence over the committed revision;
6. plan a new no-overwrite delivery;
7. obtain independent export consent;
8. reconcile a possibly ambiguous write without retrying it.

The GUI never invokes FFmpeg, interprets media bytes or constructs filter graphs. A provider terminal document must name the expected exact `/v1` schema before UI state advances.

## Maturity

This is an **unqualified prototype**. It has no package, installation, deployment or release claim. Full preview playback, cancellation control channels, accessibility review, hands-on UX qualification and complete translations remain future work.

The build creates all 64 pinned locale catalogs. Only `en_US` is authoritative source copy; other catalogs intentionally contain English fallback text and are development fallbacks, not completed translations.

## Build and test

```text
make test FACADE=/absolute/path/to/synapse-video
```

The gate runs strict C++17 compilation, localization/source checks, seven Qt tests, a real façade capabilities invocation, Arabic/offscreen construction and invalid-locale fallback smoke.

## License

First-party source is MIT licensed.
