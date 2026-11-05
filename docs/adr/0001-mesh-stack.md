# ADR 0001 — Mesh stack: MeshCore (MIT) + Reticulum via RNode, not Meshtastic

- **Status:** Accepted (2026-11-05)
- **Deciders:** project owner (confirmed 2026-11-05); firmware
- **Supersedes the "Meshtastic interop" line item** of the 2026-11-04 SOTA audit
  (`docs/sota-audit-2026-11-04.md` §R6) and the Meshtastic wording in
  `docs/firmware-completion-roadmap.md`.

## Context

The off-grid mesh is TOTEM's headline feature: encrypted LoRa text + position with no
cell network. Two documents disagreed on which mesh stack provides it:

- `docs/firmware-os-architecture-spec.md` (§Overview table, §9 RF, §11 Licensing) and
  `docs/firmware-mesh-comms-spec.md` chose **MeshCore (MIT)** as the on-watch stack, with
  **Reticulum/LXMF** reached by running the watch as an **RNode modem** for a paired phone,
  and **explicitly avoided Meshtastic**.
- `README.md` described the radio as "running Meshtastic", and the SOTA-audit roadmap (written
  2026-11-04) proposed an R6 that would build a clean-room Meshtastic codec — i.e. reverse the
  spec's locked decision.

The 2026-11-04 audit flagged this as a decision that needs the owner's direction plus a
licence/trademark opinion, because adopting Meshtastic reverses a deliberately-locked choice and
touches licensing and a registered trademark. That decision has now been made.

## Decision

**Keep the locked architecture: MeshCore (MIT) on-watch, Reticulum via RNode-modem mode. Do not
put TOTEM on the Meshtastic network and do not ship a Meshtastic codec on-device.**

Rationale (carried from `firmware-os-architecture-spec.md` §11, affirmed by the owner):

1. **Licence.** MeshCore is MIT — it composes cleanly with the rest of the firmware core
   (ESP-IDF Apache-2.0, NimBLE Apache-2.0, LVGL MIT). **Meshtastic is GPL-3**: linking it on-device
   would relicense the whole firmware, which is incompatible with this project's permissive posture
   and its closed Armory/Ferrum components.
2. **Trademark.** "Meshtastic" is a registered trademark; claiming Meshtastic compatibility or
   branding would carry trademark obligations this project does not want to take on.
3. **Reticulum licence fit.** On-device Reticulum/LXMF is both alpha and carries licence clauses
   restricting "harmful" and AI/ML uses that conflict with the Armory and Ferrum/AI features.
   Reaching Reticulum via **RNode-modem mode** (the watch is a KISS/RNode modem; a paired
   phone/laptop runs RNS/LXMF over the watch's radio) sidesteps both problems and keeps the
   on-watch code licence-clean.
4. **Interop is not lost, only deferred.** The mesh lives behind the `IMeshStack` adapter seam
   (`core/mesh/mesh_stack.hpp`). A Meshtastic-**wire-interop** adapter could be added later as one
   more adapter *without touching the core* and without linking GPL-3 code — but that is a future,
   owner-gated choice, not a requirement now.

## Consequences

- The firmware core stays MIT-compatible; no GPL-3 obligation is introduced.
- `README.md` is corrected to describe MeshCore + Reticulum-via-RNode (done in this change).
- The SOTA-audit roadmap's R6 is re-scoped from "build a Meshtastic codec" to "affirm this ADR,
  reconcile the docs, and make the on-watch radio arbitration real" (`RadioArbiter`).
- The existing simulator mesh (`core/mesh/wire.*`, `sim_mesh_adapter.*`, contacts/conversations)
  is unaffected: it was always protocol-agnostic behind `IMeshStack`, and MeshCore is simply the
  first real adapter, landed at hardware-bring-up time.
- OTA Meshtastic interop (sync word `0x2B`, LongFast preset, protobuf header, AES-CTR, PKC, router)
  is **out of scope**. If an interop bridge is ever wanted, the LoRa-transport PortNum to reserve is
  `PRIVATE_APP = 256`.

## References

- `docs/firmware-os-architecture-spec.md` §Overview, §9 (RF & radio arbiter), §11 (Licensing)
- `docs/firmware-mesh-comms-spec.md` (on-watch stack + RNode-modem mode)
- MeshCore (MIT): https://github.com/meshcore-dev/MeshCore
- RNode firmware: https://github.com/markqvist/RNode_Firmware · RNS licence:
  https://github.com/markqvist/Reticulum/blob/master/LICENSE
