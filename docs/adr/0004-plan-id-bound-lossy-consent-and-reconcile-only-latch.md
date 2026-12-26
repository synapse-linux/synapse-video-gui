<!-- SPDX-License-Identifier: MIT -->
# ADR-0004: Plan-ID-Bound Keyboard Lossy Consent and Reconcile-Only Ambiguity Latch

- **Status:** Accepted
- **Date:** 2026-09-01
- **Baseline:** `develop@8d12736` (`394ea88`, `9dd6b84`)

## Context

In `release-v1` mode, exporting to the consumer MP4 output (`consumer-mp4-h264-aac-v1`) is intentionally lossy (`approximated` H.264 CRF 18 and AAC-LC 192 kbps software re-encoding), whereas `development` mode exports lossless Matroska/FFV1/PCM with zero declared feature loss. Separately, any mutating `timeline apply` or `delivery apply` call can terminate ambiguously (protocol failure, crash, or `synapse.video.error/v1` with `retry: "reconcile-only"` / `commit_state: "ambiguous"`), where blindly retrying could duplicate mutations or violate no-overwrite guarantees.

## Decision

1. Separate media profiles explicitly (`release-v1` default vs `development`) and lock source/project/profile fields once a project revision exists. Never allow development projects to silently fall through to consumer MP4 output.
2. On `synapse.video.delivery-plan/v1`, validate exact `output_profile`, `publication_policy.collision == "fail"`, and `feature_loss`. In `release-v1` mode, require both exact outcomes:
   - `media.audio.encoding-fidelity = approximated` (`aac-lc-192000-software-v1`)
   - `media.video.encoding-fidelity = approximated` (`h264-libx264-crf18-software-v1`)
3. Display both outcomes in `featureLossSummary` and require the keyboard-accessible checkbox (`lossConsent`) to record consent specifically against the current `m_deliveryPlanId`, plus a final `QMessageBox::question` confirmation listing the exact `plan_id`, output filename, and approximations. Any new delivery plan or profile change clears consent.
4. Retire apply authorization immediately when apply starts (`m_timelineApplyRetired = true`) or when delivery apply succeeds/fails (`m_deliveryPlanAccepted = false`, `m_lossConsentPlanId.clear()`), and validate the release `synapse.video.delivery-receipt/v1` (verified status, `published`, `collision_policy == "fail"`, exact `actual_feature_loss`, frozen `media_profile_revision_id`).
5. When a write fails ambiguously (`reconcileOnly == true`), latch `m_reconcileAvailable` and expose only read-only `project reconcile` or `delivery reconcile` (never an apply retry).

## Consequences

- **Positive:** Prevents accidental lossy delivery, stale checkbox carry-over across plans, and double-apply hazards after transport or process failures.
- **Negative:** After an ambiguous write, the operator must explicitly run read-only reconciliation before deciding next steps; there is no automatic retry button.
