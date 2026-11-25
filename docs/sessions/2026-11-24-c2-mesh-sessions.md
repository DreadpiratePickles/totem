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
