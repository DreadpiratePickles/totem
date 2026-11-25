# TOTEM — Agent Knowledge Base (portable export)

> **Purpose:** a portable, self-contained record of what this project has established and how it is
> built, so an agent on another machine can read it and add it to its own memory/knowledge base.
> Written 2026-11-02. Treat the facts here as project context; verify any file/symbol still exists
> before acting on it (code evolves).

---

## 1. What TOTEM is
An **open-hardware, off-grid neuromotor-wellness smartwatch**. Firmware stack: **ESP-IDF v6.1 + LVGL
9.6 + NimBLE** on a bare **ESP32-S3R8** (8 MB octal PSRAM, 16 MB flash; Rev C target; T-Watch Ultra as
the Phase-1 dev board). Everything is built **simulator-first**: a desktop CMake build (GoogleTest +
SDL2 + LVGL) with a **fake HAL**, so all logic is TDD'd on a laptop before any hardware exists.
Repo: `DreadpiratePickles/totem`. Active work lives in the git worktree
`.claude/worktrees/totem-firmware-phase0`.

**EMG / neuromotor features are deferred** — they "still need to be researched into a real system" — and
sit behind an `IInputSource` seam so they can drop in later without a rewrite.

## 2. Architecture
Three layers:
- **HAL** (`totem::hal`) — pure hardware interfaces; sim provides fakes. Seams left for hardware:
  `IScanSource` (Armory RF), `ISensorSource` (Wellness), `ICaptureSource` (PCAP), `IBoard`/display/
  touch/crown/haptics.
- **Services on the Ferrum bus** (`ferrum`) — a typed **command + event bus** with capability tiers
  **T0–T3**. Services never call each other directly; they talk over the bus.
- **UI** (`totem::ui`) — LVGL screens, split into an LVGL-free **model** (unit-tested) + an LVGL
  **render** (verified by running the sim, never pixel-tested).

**Security spine (load-bearing, proven by invariant tests):**
- A received frame / sensor observation / captured packet can **only ever produce data/events** —
  there is no code path from ingest to `Bus::dispatch`.
- A **Tier-3** command never auto-executes. It runs **only** when its source is `ferrum::Source::
  Confirmed`, which is minted in exactly ONE place (SecurityService) after a **Local physical
  crown-hold confirm** of a timed challenge (the Ferrum 2-phase-commit "latch"). External transports
  can neither request nor confirm a challenge.
- `Source::External && effective tier ≥ T2 → 403`. Command structs are **fail-closed** (default
  tier T3, source External).
- Off-device actions (`wellness.export`, `armory.pcap.export`, `mesh.identity.reset`, `config.clear`,
  `armory.self_test`) are all T3 behind that latch.

## 3. Status — as of 2026-11-02
Seven feature cycles shipped as a **linear stack of GitHub PRs #2–#8**, each branch cut from the
previous, each an independently-reviewed simulator slice. **Nothing is merged yet** — they merge in
order #2→#8.

| PR | Branch | What |
|----|--------|------|
| #2 | worktree-totem-firmware-phase0 | Platform/Phase-0: Ferrum bus, HAL, services, power, UI shell, watch face |
| #3 | feature/mesh-comms | Mesh: IMeshStack, identity/contact/trust (TOFU vs NFC-verified), wire frame, delivery SM, tap-to-trust |
| #4 | feature/armory | Armory: OUI-Spy **detection** as 6 toggleable submodes + SignatureDb + ScanScheduler (passive-only) |
| #5 | feature/wellness | Wellness: vitals/HRV, PersonalBaseline, IllnessRadar, **ECTemp** thermal strain + PSI, Readiness, FallGait (non-medical) |
| #6 | feature/security-vault | Security-Vault: `Source::Confirmed` + crown-hold latch, TrustMachine, ConfigLock, SealedLog |
| #7 | feature/armory-pcap | Armory II: PCAP capture (radiotap 127 / BLE-LE-LL-PHDR 256) + rolling buffer; export **latch-gated** |
| #8 | feature/design-system | Design system: tokens + tested LVGL-free formatters/layout + components; all screens migrated |

Final suite at that time: 379/379 on the #8 tip. Current status: `docs/open-tasks.md` and `docs/sessions/`.
The `MeshServiceTx.NoAckRetriesThenFails` flake was a test bug, fixed 2026-11-24.

**Full OUI-Spy parity reached**: detection submodes (#4), the boot config-lock one-way seal (#6), and
PCAP capture + pcap/radiotap export (#7). The only OUI-Spy item permanently out is nRF52
connected-pairing sniff (TOTEM has one radio → advertisements only).

**Remaining:** the **Web companion** (Web BLE/Serial — settings, face editor, decrypt sealed logs,
download pcaps, flashing) is the last feature spec; then **hardware bring-up** (Phase 1 T-Watch Ultra:
real display/touch/radio behind the HAL seams), real X25519/age crypto for the sealer, USB-CDC
transport, duress wipe, OTA. Specs/plans are in `docs/firmware-*-spec.md` / `docs/firmware-*-plan.md`;
`docs/design-system.md` documents the UI system.

## 4. How the work is run (methodology)
Per cycle: **brainstorm → spec → plan → subagent-driven build → whole-branch review → fix wave →
stacked PR.**
- **Spec**: scope a tractable simulator slice; pin exact interfaces + hard numbers (Kalman constants,
  pcap byte layout); list deferred items. Correct research against primary sources (the original
  research report contained invented claims).
- **Plan**: 6–12 TDD tasks, each with exact signatures + the exact failing test, plus a "Review Focus"
  list of edge cases.
- **Build**: one task at a time — a fresh **sonnet** implementer (from a written brief file), then a
  fresh **reviewer** on the task diff; a ledger at `.superpowers/sdd/<plan>/progress.md`. Reviewers do
  real work: recompute golden values, prove bounds-safety, run dedicated **security reviews** on
  keystones. Fold a review's surfaced obligation into the next task's brief.
- **End**: a whole-branch review on **opus**, one fix wave (small fixes inline + regression tests),
  scoped re-review, then the stacked PR.
- **Refactors** keep screen models + tests untouched so the suite proves no behavior change.
- Reviewer reports are model output, not proof — verify the suite/diff before claiming done.

## 5. Working agreement with the user
- **"Assume all future specs are approved — just keep going."** Don't pause at approval gates.
- **One stacked PR per cycle**; **never merge** (or enable auto-merge) without an explicit instruction.
  The user merges in order when ready. The repo has **no CI**.
- The **user picks feature order** — offer the next choice at each wrap-up; they answer briefly and let
  the loop run. Minimal intervention; they redirect if needed.
- Commit trailer for this repo: `Co-Authored-By: Claude Opus 4.8 <noreply@anthropic.com>`; PR bodies end
  with the `🤖 Generated with [Claude Code]` line.

## 6. Environment gotchas
- The session runs in a **git worktree with a sandbox guard** that refuses Bash commands it can't verify
  stay in the worktree — any git combined with heredocs, redirects, `$(...)`, `&&`-chains, or loops.
  Workarounds: write commit messages to a file and `git commit -F <file>`; create multi-line content
  (SDD briefs, reports) with the editor, not shell heredocs; append to ledgers with a single
  `printf … >> abs-path`; run status/branch checks as plain single commands.
- The superpowers `task-brief`/`review-package` scripts get refused — write brief files directly and
  have reviewers derive their own diff from BASE..HEAD SHAs.
- LVGL fonts compiled in: 14/20/48 only (a 28pt title falls back to 20). `totem_core` is LVGL-free;
  LVGL lives only in `totem_ui` / `*_lvgl.cpp` / `components.*`, so `totem_tests` never links LVGL.

---
*This file is a snapshot for cross-machine knowledge transfer; the live, authoritative state is the
repo + the open PRs.*
