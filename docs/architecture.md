# Architecture

`MainWindow` is presentation and ephemeral workflow state. `ContractClient` is the only process boundary. It executes one preselected absolute `synapse-video` façade path through `QProcess` with a fixed environment and explicit argv; it never invokes a shell, provider or media engine directly.

Every transition is driven by one terminal JSON object with the exact expected schema. The GUI stores plan/revision/apply IDs only for display, consent and later reconciliation. It never edits a plan, infers success from process exit alone or repeats an ambiguous apply.

Plans live in a private `QTemporaryDir`; authoritative project revisions and delivery receipts remain owned by the CLI providers. Source/project/output paths are invocation bindings, not project semantics.

Offline preview artifacts are evidence only and do not claim `preview.playback`. The GUI exposes only the bounded task workflow; future expert layouts must call the same canonical operations rather than introduce another timeline model.
