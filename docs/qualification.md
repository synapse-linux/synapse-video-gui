# Qualification status

Passed development gates:

- GCC 16 strict C++17 build with warnings as errors and hardening flags;
- 64/64 pinned locale inventory and 86 complete `en_US` source messages;
- shell/media-engine source boundary check;
- ten Qt tests for duplicate-key/exact-major terminals, reconcile-only ambiguity, real façade invocation, fake bounded raw A/V session and window construction;
- separately invoked real pinned-provider E2E: one-second range, 25 RGB24 frames, PCM endpoint consumed/discarded offscreen, correlated close receipt;
- offscreen Arabic catalog/layout smoke;
- offscreen unknown-locale fallback smoke.

Still unqualified:

- full end-to-end user interaction with real file dialogs and consent dialogs;
- assistive technology, keyboard-only and RTL visual review;
- completed non-English translations;
- audible-device playback and physical A/V perception;
- arbitrary media/range/replay behavior beyond the named fixture;
- one-shot progress/cancellation presentation outside the preview session;
- package, installation, target hardware and release reproducibility.
