# 2026-11-24: C-2, per-peer mesh sessions

Branch: `worktree-agent-a4d85621ec5d8b880`, from `fix/p0-and-sota` at 7642286. Status: `working`. Nothing pushed.

## Log
- Baseline on 7642286: debug ctest 601/601, release 574/574, both exit 0.
- Vectors fetched, not typed: cacophony `vectors/cacophony.txt` (IKpsk2 entry) and RFC 8439 2.8.2. The snow file
  has no IKpsk2 25519/ChaChaPoly/BLAKE2b entry.
- RED: Noise 8/8 failed on a stub. GREEN: 8/8, both sides match every byte of the six cacophony messages.
- RED: Session 19/22 failed on a stub; the three that passed only assert silence. MeshServiceSession 14/19
  failed on the old service; the five that passed assert behaviour that must not change.
- Added Hello / Challenge in front of the two Noise messages. IKpsk2 message 1 alone lets anyone make the
  responder do X25519, and a MAC alone does not stop a recording.
- Stricter than asked: a bound contact is refused version 1 and 2 even before a session exists. Sessions are RAM
  only, so the weaker rule would let a link-key holder speak as the contact after every reboot.
- Found while testing: message ids started at 1 on every boot. A rebooted sender's first text was acked and
  never shown, and two senders' first texts collided (the second was dropped). Ids now start at a random value
  when a link key is set.
- Rejected: per-message ratchet with stored skipped keys (memory, and nothing gained over a 16-message epoch at
  LoRa rates); DH ratchet (needs an answer per step).
- Independent review findings taken into this branch, each RED first: release `send()`/`tick()` sent plaintext without a
  key; an all-zero link key was accepted; the identity key and link key were not wiped. Release tests for sealed
  receive, version 1 refusal and the version 2 replay limit added. The plaintext guard in `onReceive_` has no RED of
  its own in release: without a key the service never installs the receive callback.
- Mutations: first run 52 of 63 caught. Tests added for the 11 that survived, and 3 more mutations; 66 of 66 caught.
- ASan and UBSan over the mesh and crypto tests: clean.

## Second review: availability (F1, F3, F4, F6, F7, F9)
- Fast-forwarded to `fix/p0-and-sota` 304c806. Reviewer proofs reproduced as tests first.
- RED at session level: `SessionLiveness` 9 of 11 and `SessionHeap` 3 of 4 failed. The two that passed pin behaviour that
  must stay (a bound contact's own budget; a step back revives nothing). `SessionHeap.TheProbeSeesALeak` is the probe's control.
- RED at service level, after the session fix: 7 of the 9 new tests. The two F1 tests were green by then; mutations
  "waiting never sent" and "answered ignored" are their RED.
- F4 fixed at the root: frame MACs are keyed per pair (static-static X25519 and the link key), not per mesh. Forging
  as a contact now needs one of the two private keys.
- F1: batch Challenge with keyed sampling, answered-nonce memory, round-robin, global transmit budget. Dropped: a token
  bound to the Hello nonce (does not help, the attacker does not need the token), a bigger gate table (still fills).
- Challenge grew from 34 to 34..90 bytes. One Hello still gets 34.
- Found on the way, RED first: an ack was ignored once a flood had pushed the outbound row out of the 256-message log; the
  same flood made a session retransmit look new; `setDelivery` matched inbound rows; pending messages stalled after a
  clock step back; eight unconfirmed handshakes locked the next contact out for 20 s.
- ASan found a dangling entropy reference in the new test rig (a moved `Node`), not in the code. `Node` is no longer
  copyable there. Measurements were repeated after the fix.
- The first version answered waiting Hellos from tick() only; the reviewer's harness, which does not tick, never
  connected. A Hello that arrives on the contact's turn now triggers the batch itself.
- Mutations (run on copies, never in the tree): 120 in all, first run 21 survived. Tests added for 19; 17 of those mutants
  were seen killed afterwards. Not re-run after the last test was
  added: "svc: session ids unbounded", "svc: session ids kept after revoke". Equivalent, as `allocId_` never
  takes an id already in the log: "svc: ack matches inbound", "svc: markSent matches inbound".
- Last full suites: debug 751/751, release 726/726 (715 and 690 at the merge). PAUSED by the owner after that:
  `RememberedTextIdsAreBoundedAndGoWithTheContact` and the accessor it uses (`rememberedTexts`) were added later
  and have been neither compiled nor run.
- Not done: nothing was run on a chip. The X25519 per bound contact is not measured on the ESP32-S3.
- Tests changed, all made stricter: `withMac` in test_session.cpp now forges the pair MAC with the receiver's private
  key, so the checks behind the MAC are still reached; `ALinkKeyHolderCannotImpersonateAPeer` expects no Challenge;
  `ALinkKeyHolderCanOnlySpendTheDiffieHellmanBudget` expects 0 from an impostor, keeps the old bounds for the contact
  itself, and ends with an honest peer connecting; `ARecordedHandshakeNeverCostsADiffieHellmanNorMakesASession` ends
  with the honest peer connecting while the recordings play.
