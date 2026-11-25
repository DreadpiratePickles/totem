# P0 fixes and SOTA upgrades (plan, 2026-11-24)

Source: an external review pasted on 2026-11-24. Every claim is checked against the code before it is acted on.
Earlier decisions stand: EMG is v2 and physical bring-up is the owner's (`firmware-completion-roadmap.md` 0a).

Each row needs a failing test first. "Host" means proven by `totem_tests`. "Config" means checked by a script or a compile only.

| ID | Requirement | Proof |
|---|---|---|
| P0-1 | `TOTEM_RELEASE=ON` builds and its tests pass; release seals with RealSealer to a provisioned owner key and refuses to seal without one | Host, both modes |
| P0-2 | Mesh nonces never repeat across reboot or between two nodes sharing a key | Host |
| P0-3 | RealSealer: TRNG seam, no reuse after reboot, key length checked, low-order point refused, secrets wiped, header bound as AD | Host |
| P0-4 | Identity is a real key pair; a TRNG path exists; `deterministic` is absent from release | Host |
| P0-5 | Secure Boot v2 config is RSA-3072 | Config test |
| P0-6 | AXP2101 is read-modify-write, cannot drop DCDC1, switched rails stay off at boot | Host |
| P0-7 | `security.seal_log` is Local-only and bounded | Host |
| P0-8 | Device image uses `i2c_master.h`; octal PSRAM, NimBLE and 32 kHz clock set | Compile only |
| P0-9 | CI builds the release mode | CI file (Actions is billing-blocked) |
| A-1 | Tracker parsing per published formats | Host |
| A-2 | ODID message pack 0xF | Host |
| A-3 | pcapng export, linktype verified against the tcpdump list | Host |
| A-4 | 24 h co-travel correlation with motion | Host |
| W-1 | fall_gait: no underflow, step hysteresis, a path that does not need free fall | Host |
| W-2 | Sigmoid ECTemp, constants from the paper only | Host |
| W-3 | Ectopic-beat filter (Lipponen-Tarvainen) ahead of RMSSD | Host |
| W-4 | Nightly baseline with z-score and CuSum, frozen during illness | Host |
| C-1 | Hybrid ML-KEM-768 + X25519 sealing | Host, after P0 |
| C-2 | Per-peer mesh sessions (Noise IK with ratchet) | Host, after P0 |
| M-1 | RadioArbiter switches radio modes | Host, after P0 |

Out of scope: anything that needs silicon to prove, EMG wiring, nRF54 or S31 evaluation boards.

## Outcome (2026-11-25)
"Done" means host-tested or, for config rows, compiled or checked. Nothing has run on a chip.

| ID | State |
|---|---|
| P0-1 to P0-9 | Done. P0-6 failed the first review and was redone (rails off first). P0-9 is written but Actions is billing-blocked, so it has not been seen to run |
| A-1 to A-4 | Done. A-4 was strengthened after review (512 addresses) |
| W-1, W-3, W-4 | Done after review fixes; residuals in `open-tasks.md` |
| W-2 | Held on `hold/ectemp-sigmoid`: patent, owner decision |
| C-1 | Done. Passed independent review on the host |
| C-2 | Done on the host, on `wip/mesh-availability` until merged. The first review failed availability; the fixes failed a second review on one High (low-order card), fixed, and passed the third. Residuals in `open-tasks.md` |
| M-1 | Dropped: `radio_arbiter.hpp` records the decision against it |
