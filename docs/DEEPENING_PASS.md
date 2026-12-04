# Deepening Pass — v0.10.0

The v0.10 UI work made the engine *look* like a game. This pass makes the runtime behind the
UI behave like one. Everything below is compiled into `libsakura_core`, exercised by
`tests/CoreTests.cpp` (`testV010ReliableUdpAndSnapshots`, `testV010DeepeningSystems`) and
covered by ordinary `ALL tests passed` runs — nothing here is a header-only sketch.

Two rules shaped the design:

1. **No parallel re-implementations.** Three candidate systems already existed in the tree
   (`anime::RibbonTrail`, `anime::TwoBoneIKChain`, `ReliableUdpChannel` in `Networking.hpp`).
   Where the new work overlapped, the old code was rewired onto the new core rather than
   copied: `TwoBoneIKChain::solve()` now delegates to the single analytic `solveTwoBoneIk`.
2. **Honest limits.** Each section ends with what is *not* wired into the shipping game loop.

---

## 1. Networking — `sakura/engine/NetworkSession.hpp`

`RudpSession` is the socket-owning, session-level channel. `Networking.hpp`'s
`ReliableUdpChannel` only produces/consumes datagrams and leaves the socket to the caller;
this one owns the socket so a co-op session is `open` → `connect` → `send`/`update`/`drain` →
`close`.

Wire format (little-endian, 22-byte header):

```
magic "SKN1" | type u8 | lane u8 | seq u16 | ackBase u16 | ackBits u32
             | fragIndex u16 | fragCount u16 | group u16 | payloadBytes u16 | payload
```

| Concern | Behaviour |
| --- | --- |
| Lanes | `Reliable` (acked, retransmitted, ordered), `Unreliable` (fire-and-forget, sent inline) |
| Fragmentation | `kMaxFragmentPayload = 1024`, messages capped at 64 KiB, reassembled by `group` |
| Ordering | reliable messages released only when every earlier `group` has arrived |
| Acks | ack base + 32-bit history piggybacked on every packet, **plus** a standalone ack datagram when a peer has received data but has nothing to send (a listen-only server) |
| Retransmit | 0.15 s timer, 8 attempts, then counted as loss |
| Metrics | sent/received/lost/duplicates/resends, fragment count, **RTT (smoothed) and jitter** |

The message-id bug worth remembering: the first cut keyed reassembly on the *per-fragment*
sequence, so a 5-fragment message created five 1-of-5 assemblies and never completed. Acks and
retransmits need per-fragment sequence numbers; reassembly and ordering need a **per-message
group id**. They are now separate fields.

### Snapshot replication

`SnapshotReplicator` keeps a bounded ring of authoritative ticks (64). `encodeDelta` sends the
entities inside the viewer's interest radius that differ from the client's baseline tick;
unchanged entities cost **zero bytes** once a baseline is known (the client keeps its own copy
and interpolates). A baseline the server no longer retains degrades to a full snapshot instead
of silently sending nothing.

Measured on the test scene (40 entities, default 80 m interest radius):

```
full snapshot : 1216 B  (40 relevant)
delta, 1 moved:   46 B  (1 changed)   -> 26.4x smaller
```

Corrupt/foreign deltas (bad magic, truncated header) are rejected without touching client state.

**Not wired yet:** matchmaking, lobbies, NAT punch-through, delta-compressed floats
(positions are still raw `float32`), and no shipping game mode calls `RudpSession` — the
vertical slice is single-player.

---

## 2. VFX — `VfxRibbonTrail`

`anime::RibbonTrail` is the Wicked-style *camera-facing* trail with a manual `fade()`. A katana
slash is not camera-facing: it has an authored sweep direction. `VfxRibbonTrail` therefore keeps
an explicit side vector per sample and adds:

- **sample rejection** — samples closer than `minSampleDistance` are dropped, so a stationary
  blade cannot emit degenerate quads;
- **wall-clock lifetime** — `update(now)` erases expired samples, no manual fade bookkeeping;
- **arc-length taper + fade** — width runs from `widthStart` (newest) to `widthEnd` (oldest),
  alpha follows sample age and (optionally) fades ribbons that pass too close to the camera;
- **triangle-list build** — two triangles per segment, `u` running along the arc so a slash
  texture sweeps with the blade.

Measured: 24 samples over an arc → 46 triangles / 138 vertices / 2.78 m arc length.

**Not wired yet:** the rig still drives `bladeTrail` (the camera-facing variant) in captures;
`VfxRibbonTrail` is not yet consumed by `WickedAnimeRig` or the VFX emitter presets.

---

## 3. Animation — one analytic IK solver

`solveTwoBoneIk` (now in `sakura/anime/WickedAnimeSystems.hpp`) is law-of-cosines, exact, and
iteration-free. It reports `reachable`, `extension` and the bend direction, and it takes an
optional **softness** so a limb stops just short of locking rigid. `TwoBoneIKChain::solve()`
delegates to it, so the rig and gameplay code cannot drift apart.

Asserted invariants: `|joint - root| == upperLength`, `|end - joint| == lowerLength`, a
reachable target is hit exactly, an unreachable one clamps to full extension and reports
`reachable == false`, and the joint bends toward the pole.

---

## 4. Audio — `AudioMixBus`

The device layer has no bus graph; this is one. Linear bus gains → smoothed toward their target
(`smoothingSeconds`), a **duck** window per bus (dialogue over music), perceptual taper
(`gain²`), equal-power crossfade (`out² + in² == 1`) and a soft-knee limiter that keeps peaks
below full scale.

Typical use: music 0.8, `setDuckGain("music", 0.35)`, `triggerDuck("music", 0.5)` on a voice
line → music drops to 0.28 linear and recovers by itself when the timer expires.

**Not wired yet:** the mixer is not yet inserted into `AudioSystem`'s submission path; no bus
routing/effects (EQ, reverb sends) exist.

---

## 5. AI — `PerceptionMemory` + `pickCover`

- `observe()` records position/velocity/confidence; `decay()` marks anything not reported this
  frame as unseen and decays confidence; `prune()` forgets it entirely after the memory window.
- `predictedPosition()` extrapolates last-seen velocity for lead-aim and search behaviour.
- `threatLevel(viewer)` fuses confidence with proximity (full weight inside 8 m, zero at 40 m).
- `pickCover()` scores `protection²·0.7 + (1 - normalised travel)·0.3`, rejects candidates
  beyond `maxTravel`, penalises cover that is itself close to the threat, and breaks ties
  deterministically.

**Not wired yet:** no behaviour tree/GOAP consumer; the existing NPC crowd uses scripted routes.

---

## 6. Dialogue — `DialogueDirector`

`DialogueGraphSystem` authors and renders the graph. This owns *playback*:

- **history/backlog** with the line shown, the choices offered and the one taken
  (`formatHistory` for a backlog screen);
- **rewind(n)** — restores flags, affection and the visible node to that point; rewinding past
  the first line restarts the conversation;
- **conditional choices** — gated on a flag or a minimum affection, filtered at query time;
- **codepoint-safe typewriter** — reveals whole UTF-8 codepoints, so kana/kanji never render as
  half a glyph; `skipTypewriter()` reveals the line instantly.

**Not wired yet:** the RmlUi VN screen still renders static script lines rather than a live
`DialogueDirector`; no voice-over/auto-advance timing, no save/load of the playback state.

---

## Verification

```bash
export PATH="$PWD/.venv/bin:$PATH"
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_POLICY_VERSION_MINIMUM=3.5
cmake --build build -j"$(nproc)"
./build/sakura_core_tests
```

Loopback networking runs on two ephemeral `127.0.0.1` sockets inside the test process; no
external peer, no fixed port, no flakiness knob to tune.
