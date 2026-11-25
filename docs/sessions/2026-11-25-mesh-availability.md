# 2026-11-25: finish the mesh availability fixes

Branch: `wip/mesh-availability`. Status: `working`.

Request: "resume", following the local resume steps. No push or merge without the owner's yes.

## Log
- main is green on 86a4b1d. The red runs on other branches are the account billing limit; no job started.
- Merged main (86a4b1d) into the branch: 104772e, no conflicts.
- cmake and ninja from a scratch venv, builds at -j4; the Mac is at a load of about 125.
- On 104772e: debug ctest 818/818, release 793/793, web 52/52. The never-compiled commit compiles and passes unchanged.
- Mutants "session ids unbounded" and "session ids kept after revoke": both killed by
  `RememberedTextIdsAreBoundedAndGoWithTheContact`; the unmutated control built the same way passes.
- Test diff read against main. `withMac` gives the forger the receiver's private key, more than the threat model allows,
  so the checks behind the MAC stay reachable. The impostor loop went from "at most the budget" to 0; the old bounds moved
  to the bound contact, the only party that can still spend them. No assertion was weakened by my reading.
- Independent security review (fresh agent, code and the F-list only) and ASan/UBSan running.
- Review round 1 on 104772e: FAIL. F1, F4, F6, F7, F9 fixed; F3 fixed for bound peers only (a shared link key cannot do more).
  N1 High, new here: a low-order card's key is re-derived on every junk frame and drains the global derivation budget.
  N2 Medium, also in main: ids restart at 1 when entropy fails only at `setLinkKey`. N3 to N8 Low. 48 of 50 mutants killed.
- ASan/UBSan on 104772e: 814/814 (the four `SessionHeap` tests are compiled out under sanitizers).
- Round 1 fixes, RED first (5 tests failed): a low-order key is refused at tap and by `contact.verify`, and its failure
  is cached without a MAC key (N1, N4); ids are redrawn until entropy answers, and a text numbered before is never
  transmitted (N2). No existing assertion changed for that. Also: LRU and reflection tests (no RED, they pin behaviour
  that was right), the vacuous "as far as Handshake1" check replaced by "0 answers", two misnamed tests renamed,
  overclaims corrected in `session.hpp`, `mesh_service.hpp` and the spec. Mutants on the new lines: 13/13 killed, after
  one survivor ("old id sent after draw") got a test. N3, N5 to N8 go to open-tasks.
- On efa4cc3: debug 826/826, release 801/801. ASan/UBSan 822/822 with no reports, web 52/52.
- Device images on efa4cc3, IDF v6.1.1: dev exit 0 (totem.bin 0x355d0), release exit 0, signed with a
  throwaway key outside the repo. The device image compiles only `main.cpp`, `i2c_bus.cpp` and `axp2101.cpp`: this is no
  evidence about the mesh code on the device toolchain. Never run on a chip.
- Review round 2 on efa4cc3: PASS. N1, N2, N4 confirmed fixed by the reviewer's own proofs; nothing weakened in the tests.
  R1 Low, mine: a second `setLinkKey` redrew ids and stranded pending texts. Fixed, RED first. Also fixed: a vacuous
  `forget` check of mine, the id range and failure-bookkeeping survivors (5/5 killed), three wording nits.
  R2 and R3 are in open-tasks. These last changes came after the second round and are not independently reviewed
  (two rounds is the limit).
- Final gates on b1ef162: debug 828/828, release 803/803, ASan/UBSan 824/824, web 52/52, dev and release device images
  exit 0 (they contain no mesh code). gitleaks over origin/main..HEAD: no leaks. Later commits are docs only.
- Stopped here: push and merge need the owner's yes.

## Merged
The owner said push and merge. gitleaks clean, PR #35 green on hosted CI (firmware, firmware-release, web, board, on branch and PR), merged as ee935ba. Reviewed state unchanged: b1ef162 is still the one commit without an independent review.
