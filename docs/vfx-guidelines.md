# SakuraVfx development guidelines

## Current scope

`SakuraVfx` provides a deterministic, single-threaded CPU `ParticleSystem` for a
single emitter. It owns emitter settings, particle storage, spawn accumulation,
and a seeded random sequence. It does not own a Scene, renderer resources, asset
references, or a visual editor.

## Emitter settings and validation

`EmitterSettings` contains position, direction, color, acceleration, spawn rate,
speed, lifetime, cone spread, drag, capacity, and seed. Vectors must be finite;
direction must be non-zero; spawn rate, speed, and drag must be non-negative;
lifetime must be positive; spread is a cone angle in `[0, pi]`; and capacity must
be positive. `set_settings` validates before changing state and rejects a new
capacity smaller than current particle storage. Replacing settings preserves
existing particles but resets the spawn accumulator and random sequence.

## Update and spawning rules

`update(delta)` requires a finite, non-negative delta and returns the number of
live particles after the update. `particle_count()` is storage size (including
dead reusable slots), while `alive_count()` is the live count. Existing live
particles are advanced first using semi-implicit motion:

1. Add acceleration times delta to velocity.
2. Multiply velocity by `exp(-drag * delta)`.
3. Add velocity times delta to position.
4. Mark particles dead when their age reaches their individual lifetime.

New particles are then spawned at age zero, so they are not advanced until the
next update. Spawn rate is accumulated in double precision. Whole spawns are
bounded by available capacity; excess whole spawns in a large update are
discarded, while the fractional accumulator is retained. Dead slots are reused.
`set_emitting(false)` stops spawning and clears the spawn accumulator without
killing existing particles. `clear()` removes all particles and resets spawn and
random state without changing settings or the emitting flag. A rejected update
leaves the particle storage, spawn accumulator, and random sequence unchanged.

Spread uses a seeded cone around the normalized direction. Given the same
settings, seed, and update sequence, particle values are reproducible. The
runtime does not provide GPU simulation, rendering, Scene components, clip/asset
loading, editor controls, or hardware validation.

## Validation

Tests execute real particle updates for spawn timing, motion, drag, lifetime,
dead-slot reuse, emitter toggling, deterministic seeded spread, capacity limits,
clear/reset behavior, and malformed settings/deltas. Normal and ASan/UBSan runs
are required. No visual VFX, renderer integration, or hardware-performance claim
is made.
