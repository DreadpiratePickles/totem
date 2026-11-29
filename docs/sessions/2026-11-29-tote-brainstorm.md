# 2026-11-29 — TOTE brainstorm + session wrap

Started from Bobby asking whether the LilyGO T-MixRF could swap a couple of Rev-C parts.
Read the official T-MixRF repo (README + `examples/rf_test/pin.h`); store page HTTP 429 so
price/stock unverified. Assessment: MCU-less RF module (LR1121, CC1101, nRF24L01, ST25R3916 on one
SPI bus, 5 V in); overlaps the Rev-C LoRa + NFC blocks; good for bench bring-up, not a drop-in for
the watch. See `docs/sessions/2026-11-25-t-mixrf-look.md`.

That turned into a project pivot. Bobby wants a **personal** (non-commercial) spin-off, **TOTE**:
own-gear RF security multitool watch that **transmits and receives**, rivaling **HaleHound-CYD**'s
full catalog, with **sEMG gestures** as the eyes-free control + TX-authorization surface. Decisions
captured in **`docs/tote-brainstorm-decisions.md`** (the handoff / design-doc input).

Key calls: full RF catalog first then gestures; sim-first behind a unified `IRfTool` seam; TX routes
through the Ferrum T3 latch + gesture liveness + sealed log; drone/skimmer stay detection-only;
reject grafting HaleHound's Arduino/GPL code; carry form-factor **B** (watch + detachable RF pod) as
the planning assumption. Board layout/parts remain the owner's.

**Process state:** brainstorming complete; formal design doc NOT written; builder-check + owner
approval gate still ahead. No code written.

**Housekeeping this session:** Bobby granted **standing push/merge permission** to his GitHub
(guardrails kept: gitleaks scan every push, never push `design/` or `hold/ectemp-sigmoid`, nothing
personal in commits/PRs/logs). Set up `~/Documents/wiki/git/` to track git activity. Created branch
`tote` with the two docs above; pushed. Resume prompt written into `CLAUDE.local.md`.
