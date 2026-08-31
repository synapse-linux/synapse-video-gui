# Architecture

`MainWindow` is presentation and ephemeral workflow state. `ContractClient` owns one-shot façade calls; `PreviewSessionClient` owns the long-lived playback call. Both execute the same preselected absolute `synapse-video` façade path through `QProcess` with a fixed environment and explicit argv; neither invokes a shell, provider or media engine directly.

Every one-shot transition is driven by one terminal JSON object with the exact expected schema. The GUI stores plan/revision/apply IDs only for display, consent and later reconciliation. It never edits a plan, infers success from process exit alone or repeats an ambiguous apply.

Plans live in a private `QTemporaryDir`; authoritative project revisions and delivery receipts remain owned by the CLI providers. Source/project/output paths are invocation bindings, not project semantics.

For playback, the GUI creates four ephemeral pipes. The façade/provider receives write-only event/video/audio and read-only control endpoints; no descriptor number enters JSON. `PreviewSessionClient` rejects duplicate keys, unknown/wrong schemas, identity mismatch, non-monotonic events, terminal mismatch, partial frames and endpoint overflow. It turns negotiated RGB24 frames into `QImage` and writes signed-16 PCM to `QAudioSink` when a compatible device exists. Presentation does not grant inspection, mapping, timeline, engine or write authority.

The GUI exposes only the bounded task workflow; future expert layouts must call the same canonical operations rather than introduce another timeline model.
