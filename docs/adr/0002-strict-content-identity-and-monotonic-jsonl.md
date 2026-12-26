<!-- SPDX-License-Identifier: MIT -->
# ADR-0002: Strict SHA-256 Content-Identity Verification and Monotonic JSONL State Machine

- **Status:** Accepted
- **Date:** 2026-09-01
- **Baseline:** `develop@8d12736` (`394ea88`, `9b94524`, `5dd2fb9`)

## Context

Qt's default `QJsonDocument::fromJson()` silently overwrites duplicate object members (including escaped duplicates such as `"\u0073chema"`), and process exit status alone cannot prove that a terminal JSON payload matches the exact expected major schema, request correlation, or content-addressed SHA-256 identities of a source, project revision, waveform, or timeline projection.

## Decision

1. Scan every incoming terminal JSON document and JSONL event line with `StrictJsonScanner` (`gui/contract_client.cpp`) to reject malformed syntax and duplicate object keys before `QJsonDocument` parsing.
2. Require every one-shot transition to match its exact major `synapse.video.*/v1` schema (or `synapse.video.error/v1`), exact exit-code agreement (`0` on terminal success), and bounded stream sizes (`64 MiB` stdout, `1 MiB` stderr, `4 MiB` event buffer, `65,536 B` per JSONL line).
3. Separate one-shot progress/cancellation onto inherited POSIX pipes (`--events-fd`, `--control-fd`) with strict monotonic sequence validation (`sequence == last + 1`), exact `request_id` / `cancel_id` correlation, and at most one bounded `synapse.video.cancel/v1` record per request.
4. In `TimelineOverviewWidget` (`gui/timeline_overview_widget.cpp`), recompute canonical sorted-key UTF-8 SHA-256 digests for `overview_id`, `waveform_id`, and `timeline_projection_id`, validate exact key sets, canonical integer/reduced-rational strings, provider/profile binding, source/project preimages, 512-bin signed-16 peak bounds, segment/transition invariants, and read-only `expected_effects`; clear overview state when project apply begins.
5. In `CutReviewModel` (`gui/cut_review_model.cpp`), validate `synapse.video.silence-review-summary/v1` (`explicit-all-observations`, at most `16,384` proposals) and serialize sorted `synapse.video.silence-review-intent/v1` files (`<= 4 MiB`) using `open(..., O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600)` plus `fsync`.

## Consequences

- **Positive:** Eliminates silent key-shadowing attacks, version drift, stale preimage presentation, and out-of-order/spoofed progress events; deterministic SHA-256 identities are verified independently in the client before painting or advancing state.
- **Negative:** Strict key-set checks require synchronized updates between `synapse-video` and `synapse-video-gui` whenever a `/v1` schema evolves (which must bump major version by contract).
