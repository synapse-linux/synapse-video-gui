# Architecture

`MainWindow` is presentation and ephemeral workflow state. `CutReviewModel` validates and projects the provider-authored review summary. `ContractClient` owns one-shot façade calls; `PreviewSessionClient` owns the long-lived playback call. Both execute the same preselected absolute `synapse-video` façade path through `QProcess` with a fixed environment and explicit argv; neither invokes a shell, provider or media engine directly.

Every one-shot transition is driven by one terminal JSON object with the exact expected schema. A separate inherited event descriptor carries monotonic `progress/v1` and `cancel-ack/v1`; a control descriptor carries at most one bounded `cancel/v1`. The GUI stores plan/revision/apply IDs only for display, consent and later reconciliation. It never infers success from process exit alone or repeats an ambiguous apply.

Plans, analysis and review intents live in a private `QTemporaryDir`; review intents are created mode `0600` without overwrite. The GUI may decide only `include` or `exclude` for every exact observation ID. The façade canonicalizes that user intent, and the timeline provider alone derives normalized ranges, operations, affected sets and the new plan ID. Authoritative project revisions and delivery receipts remain provider-owned. Source/project/output paths are invocation bindings, not project semantics.

For playback, the GUI creates four ephemeral pipes. The façade/provider receives write-only event/video/audio and read-only control endpoints; no descriptor number enters JSON. `PreviewSessionClient` rejects duplicate keys, unknown/wrong schemas, identity mismatch, non-monotonic events, terminal mismatch, partial frames and endpoint overflow. It turns negotiated RGB24 frames into `QImage` and writes signed-16 PCM to `QAudioSink` when a compatible device exists. Presentation does not grant inspection, mapping, timeline, engine or write authority.

The proposal table exposes keyboard-checkable Remove/Keep decisions, provider-authored source/preview ranges and accessible names/descriptions. Locale installation also selects Qt layout direction, so pinned right-to-left locales reverse presentation without changing IDs, argv or project authority.

The GUI exposes only the bounded task workflow; future expert layouts must call the same canonical operations rather than introduce another timeline model.
