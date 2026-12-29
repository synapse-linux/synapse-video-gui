// SPDX-License-Identifier: MIT
workspace "Synapse Video GUI" "C4 architecture model for synapse-video-gui (develop@8d12736)." {

    model {
        operator = person "Video Editor / Operator" "Runs the 15-stage Silence Cut workflow, reviews proposals, previews frames/audio, grants consent, and reconciles ambiguous writes."
        admin = person "System Administrator" "Selects the absolute synapse-video facade path and provisions the private provider lock."

        facade = softwareSystem "synapse-video Facade & Sandboxed Providers" "Authoritative CLI facade verifying lock/registry hashes and executing pinned media, timeline, preview, and delivery providers inside org.synapse.video.sandbox.provider-bounded-v1." "External"
        hostFs = softwareSystem "Local Private Filesystem" "Read-only media source, private project root, private mode-0600 provider lock, private QTemporaryDir intents/plans, and new no-overwrite output files." "External"
        hostDevices = softwareSystem "Host Display & Audio Subsystem" "Wayland/X11 desktop (or offscreen QPA in CI) and Qt Multimedia default audio output device." "External"

        videoGui = softwareSystem "Synapse Video GUI" "Unqualified C++17 Qt 6 Widgets + Multimedia prototype projecting the 15-stage Silence Cut CLI workflow with zero media-engine authority." {
            bootstrap = container "CLI Bootstrap & Localization" "main.cpp, Localization, embedded QRC (/i18n)" "C++17 / Qt 6 Core & Widgets" "Validates absolute --facade path, parses --locale and --smoke-test, installs one of 64 pinned .qm catalogs, and configures RTL/LTR layout direction."
            mainWindow = container "MainWindow Workflow Shell" "gui/main_window.{h,cpp}" "C++17 / Qt 6 Widgets" "15-stage Silence Cut state machine, media profile selector, keyboard-accessible controls, plan-ID-bound feature-loss consent, and reconcile-only recovery."
            reviewModel = container "CutReviewModel" "gui/cut_review_model.{h,cpp}" "C++17 / Qt 6 Core" "Validates silence-review-summary/v1 proposals, tracks Remove/Keep toggles, emits proposal overlays, and writes mode-0600 O_EXCL silence-review-intent/v1 files."
            overviewWidget = container "TimelineOverviewWidget" "gui/timeline_overview_widget.{h,cpp}" "C++17 / Qt 6 Widgets" "Recomputes canonical SHA-256 overview/waveform/timeline IDs, validates 512-bin s16 peaks, segments, and transitions, and paints read-only waveform plus overlays."
            contractClient = container "ContractClient" "gui/contract_client.{h,cpp}" "C++17 / Qt 6 Core" "Executes one-shot direct-argv QProcess facade calls with sanitized environment, duplicate-key StrictJsonScanner, monotonic JSONL events/cancel pipes, and terminal schema validation."
            previewClient = container "PreviewSessionClient" "gui/preview_session_client.{h,cpp}" "C++17 / Qt 6 Core & Multimedia" "Pre-validates private provider lock sandbox/tool/qualification invariants, opens 4 ephemeral pipes, decodes RGB24 frames to QImage, and routes s16le PCM to QAudioSink."
        }

        // System context relationships
        operator -> videoGui "Drives Silence Cut review, preview, consent, and reconciliation" "Qt 6 Widgets / Keyboard & Pointer"
        admin -> videoGui "Supplies absolute --facade path and private provider lock" "CLI argv / Local file"
        videoGui -> facade "Invokes exact-major one-shot and preview operations" "Direct QProcess argv, JSONL/JSON pipes, raw RGB24 & s16le PCM pipes"
        videoGui -> hostFs "Reads private provider lock; writes mode-0600 temp intents; binds source/project/output paths" "POSIX open(O_NOFOLLOW|O_EXCL) / QTemporaryDir"
        videoGui -> hostDevices "Renders QWidget UI and QImage frames; streams s16le PCM" "Qt 6 Widgets / QAudioSink"
        facade -> hostFs "Reads source, mutates canonical project revisions, writes mode-0600 outputs and receipts" "Sandboxed provider descriptors"

        // Container relationships
        operator -> mainWindow "Configures parameters, toggles Remove/Keep, controls preview, grants consent" "Qt 6 Widgets"
        admin -> bootstrap "Launches binary with --facade and --locale" "CLI argv"
        bootstrap -> mainWindow "Constructs MainWindow after locale and path validation" "In-process C++"
        mainWindow -> reviewModel "Loads review plans, tracks selections, exports review intents" "Qt Model/View + signals"
        mainWindow -> overviewWidget "Displays verified 512-bin waveform, segments, and proposal overlays; clears on apply" "In-process C++"
        mainWindow -> contractClient "Dispatches one-shot inspect, init, overview, plan, replan, apply, delivery, reconcile calls" "Qt signals/slots"
        mainWindow -> previewClient "Starts proposal/full preview and sends play/pause/seek/close/cancel" "Qt signals/slots"
        contractClient -> facade "Spawns direct-argv QProcess with --events-fd and --control-fd" "POSIX pipes + stdout JSON"
        previewClient -> hostFs "Reads and pre-validates private provider-lock.json" "POSIX O_RDONLY | O_NOFOLLOW"
        previewClient -> facade "Spawns direct-argv preview playback with 4 ephemeral pipes" "JSONL events/control + raw RGB24 & s16le PCM"
        previewClient -> hostDevices "Emits QImage frames (via MainWindow) and writes PCM to QAudioSink" "Qt Gui / Qt Multimedia"
        reviewModel -> hostFs "Writes mode-0600 O_EXCL review intent JSON in QTemporaryDir" "POSIX write + fsync"

        deploymentEnvironment "Workstation / Offscreen CI Host" {
            hostNode = deploymentNode "Linux Host (x86_64)" "User session (Wayland/X11) or CI runner (QT_QPA_PLATFORM=offscreen)" "Arch/CachyOS-compatible Linux" {
                guiProc = deploymentNode "synapse-video-gui Process" "Hardened PIE binary (-fstack-protector-strong, RELRO/NOW) with embedded 64 .qm QRC" "Qt 6 Widgets + Multimedia" {
                    containerInstance bootstrap
                    containerInstance mainWindow
                    containerInstance reviewModel
                    containerInstance overviewWidget
                    containerInstance contractClient
                    containerInstance previewClient
                }
                facadeProc = deploymentNode "synapse-video Child Process" "Administrator-selected absolute binary; HOME=/nonexistent, PATH=/usr/bin, TZ=UTC, cwd=/" "Sanitized QProcess" {
                    softwareSystemInstance facade
                }
                sandboxNode = deploymentNode "Provider Sandbox Scope" "org.synapse.video.sandbox.provider-bounded-v1 (1 GiB RAM, 0 swap, 64 tasks, 800% CPU, private net/tmpfs/run, drop-all caps)" "systemd-run + bubblewrap" {
                }
                fsNode = deploymentNode "Local Filesystem" "Read-only source, private 0700 project & temp dirs, private 0600 provider lock & outputs" "POSIX Filesystem" {
                    softwareSystemInstance hostFs
                }
                mediaNode = deploymentNode "Display & Audio Hardware / Offscreen QPA" "Wayland/X11 + default QAudioDevice (or offscreen QPA with discarded PCM)" "Host Desktop / CI" {
                    softwareSystemInstance hostDevices
                }
            }
        }
    }

    views {
        systemContext videoGui "SystemContext" "System context of Synapse Video GUI (arc42 §3)." {
            include *
            autoLayout
        }

        container videoGui "Containers" "Internal building blocks of synapse-video-gui (arc42 §5)." {
            include *
            autoLayout
        }

        dynamic videoGui "RuntimeFlows" "One-shot Silence Cut state machine and 4-pipe live preview runtime flows (arc42 §6)." {
            operator -> mainWindow "1. Selects profile, source, project, and lock"
            mainWindow -> contractClient "2. Invokes source inspect / project init / overview / plan / replan"
            contractClient -> facade "3. Direct-argv QProcess with --events-fd and --control-fd"
            mainWindow -> reviewModel "4. Projects Remove/Keep proposals and writes mode-0600 intent"
            mainWindow -> overviewWidget "5. Verifies SHA-256 overview/waveform/timeline and paints overlays"
            mainWindow -> previewClient "6. Opens proposal or full-result read-only preview"
            previewClient -> hostFs "7. Pre-validates private provider lock sandbox/tools/qualifications"
            previewClient -> facade "8. Streams JSONL events/control plus RGB24 video and s16le PCM pipes"
            mainWindow -> contractClient "9. Authorizes plan-ID-bound apply/delivery or read-only reconcile"
            autoLayout
        }

        deployment videoGui "Workstation / Offscreen CI Host" "Deployment" "Deployment topology on Linux workstation or offscreen CI host (arc42 §7)." {
            include *
            autoLayout
        }
    }
}
