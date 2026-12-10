# Dynamic Force-Driven Wind

A practical guide to how DynamicWind's force-based mode actually works and what
levers you have to make foliage feel right.

> **Mode switch:** `DynamicWind.Mode 1` (default). `0` evaluates only the legacy
> parametric/cardinal rotation, statelessly: no integrator, bone state, per-instance
> tracks, forces or push capsules (for low-end hardware). Everything in this guide
> assumes mode `1`.

---

## 1. The big picture in five sentences

For every bone of every wind-driven instance, every frame:

1. The system computes a **torque** from three sources: global aerodynamic
   drag, per-instance force volumes (`UDynamicWindForceComponent`), and push
   capsules.
2. That torque feeds **two oscillators per bone**: a low-frequency *sway* and
   a high-frequency *flutter*.
3. Sway is an underdamped spring driven by drag — slow body movement.
4. Flutter is a critically-damped spring driven by **vortex-shedding lift** —
   the shimmer/buffeting layer that grows with wind speed.
5. Both bends are summed into a single rotation per bone — that rotation
   **is** the bone's local rotation in force mode — and then composed up the
   skeleton by the FK pass.

That's it. The rest of this doc is *which knobs change what part of that
pipeline*.

---

## 2. What's auto-computed from the mesh (you don't tune these)

When you assign a `UDynamicWindSkeletalData` asset to a SkeletalMesh, the
`DynamicWindMeshAnalyzer` derives per-bone physical quantities offline (cached
in DDC). This bake runs once per mesh edit; if it hasn't completed yet the
bones hold bind pose without forces.

| Field | Source | Meaning |
|---|---|---|
| `Mass` | wood volume × `Density`, plus leaf area × `LeafArealDensity` | kg per bone cluster |
| `InertiaAboutCenterOfMass` | geometry-derived inertia; uniform-rod approximation may be used for fallback geometry | bending inertia |
| `DragArea` | surface area × `SurfaceToProjectedAreaScale` | m² catching wind |
| `CenterOfMass` / `CenterOfPressure` | geometric centroids | lever arm origins |
| `Subtree*` | bottom-up compounding | **every** resolved bone uses its full outboard subtree for drag, CoP, and inertia — so each bone bends under everything hanging off it |
| `LongestPathArcLength` | longest path through the bone, **within its simulation group** | the real branch length that drives the sway length/frequency law and converts the `MaxBend` budget into a curvature |
| Nanite assembly geometry | assembly parts folded in per node, classified per material section | a section that encloses a volume is folded in as wood (volume × `Density`); everything else as thin sheets (area × `LeafArealDensity`). Disable per-asset with `bIncludeAssemblyGeometry` or globally with `DynamicWind.Bake.IncludeAssemblyGeometry` |
| `CrossSectionRadius` | base-mesh volume only: `sqrt(V / (pi * L))` | structural width per joint, used by the debug rings. Assembly geometry excluded |

**Implication for you:** identical *authored scales* on a small bush and a hero
tree won't look the same in motion — the *mesh* determines mass, inertia, and
drag area, and the length ramp then grades frequency by the length of each bone's
own chain within its simulation group. What you author is a **multiplier on the project model**, not an absolute;
max bend and the scales are the observable controls, and the system back-solves
spring stiffness and damping coefficient from
each bone's actual baked inertia so the *visible* behavior matches what you
authored.

**Required for the bake:** the mesh must keep its source `FMeshDescription`
(bulk data preserved on import) and have skin weights. If the bake errors out,
the bones go zero-stiffness / zero-drag — the asset will look stuck in bind
pose.

---

## 3. Structuring the skeleton — bone chains and segment length

Everything in this guide tunes a skeleton you've *already rigged*. A few structural
choices upstream of tuning decide whether the knobs behave predictably. Short
version: **use enough segments to resolve the bend you want, and avoid
sub-centimetre segments.**

The solver's state is a *curvature* applied over each bone's own segment length, so
a chain's total bend is ~invariant to how finely it is boned — and both the
`MaxBend` budget and the sway length/frequency law key off **branch path length**,
not segment length. What is genuinely length-sensitive is 3.1 (taper is indexed by
bone count) and 3.2 (a bone is the unit of bend resolution).

Uniform segment length is **not** a solver-stability requirement. Each bone's
stiffness and damping are back-solved from that bone's *own* baked inertia to hit
the frequency you author (`k = (2πf)²·I`, `c = 2ζ·√(k·I)` in
`DynamicWindProvider.cpp`), so raw length/inertia is largely compensated on the
frequency axis — a long, heavy bone just gets proportionally more stiffness.
Uniform lengths matter for the two reasons below.

### 3.1 Taper is indexed by bone count, not arc length

Every Base→Tip taper (the frequency and settling scales, `MaxBend`, and the
`TipFalloffPower` curve over them) is applied along a **chain ratio** that is
purely topological:

```
ChainRatio = IndexInBoneChain / (NumBones − 1)
```

It counts bones, not centimeters. If one segment eats half the chain's arc but is
1 of 8 bones, it sits at ratio `≈0.14` — so the taper you authored lands at the
wrong *physical* place along the branch. Uniform segment lengths make chain ratio
track real distance, so the taper reads where you drew it.

> **Trunks differ:** trunk taper uses world height (`Z / SkeletonHeight`), not
> chain ratio, so trunk segment *count* matters less for taper — but 3.2 and 3.3
> still apply to trunks.

### 3.2 A bone is the unit of bend resolution

Bending happens only at joints; each segment is a rigid facet.

- **Overly long bones** → coarse, angular silhouette. The chain can't form a
  smooth arc because there are too few hinges — a hero branch that should curve
  reads like a folding ruler. Add segments where you need the bend to be smooth.
- **Overly short bones** → wasted resolution and possible degeneracy. In the
  derivation, bone length is floored at 1 cm and inertia at a tiny epsilon;
  sub-centimeter segments can hit those floors and read as twitchy or jittery.

Rule of thumb: pick a segment length that matches the *bending detail* you need,
then hold it consistent down the chain.

### 3.3 Branch sway frequency scales with the branch's physical length

Branch **sway** frequency (not flutter) carries a length term against a fixed 1 m
reference:

```
TargetFreqHz *= pow(Branch.LengthReference / BranchPathLength, LengthFrequencyVariation)
```

`BranchPathLength` is the arc length of the longest path through that bone measured
**within its own simulation group** — a real branch length, not the bone's own
segment. Re-boning a chain more finely does not change it.

This applies to the resolved frequency — the CVar default multiplied by the group's
`Base/TipFrequencyScale`. **There is no way to bypass the ramp by authoring**; a group
opts out only by setting its own `LengthFrequencyVariation` to `0`.

Trunks have the same term against their own height, with its own CVar default (`1.0`) and
an additional knee (see 7.3). With `LengthFrequencyVariation > 0` (branch CVar default
`0.3`), **shorter branches sway faster**, which is the correct cantilever behaviour and
what stops short branches
looking rubbery (amplitude falls as 1/f²). `0` disables the term and makes every
branch sway at the raw default regardless of length. `1.0` is the physically
correct exponent but drives the shortest branches high enough to alias, so the
result is bounded by `Branch.LengthFrequencyMin` / `Max` (default 0.5–6 Hz).

This keys off branch length, so **segment length does not affect it** — grading
segment lengths within a chain does not change sway speed.

### 3.4 Checklist

- Uniform segment length within each chain.
- Comparable lengths across sibling chains at the same tier.
- Enough segments per chain to resolve the bend you want (smooth arc = more hinges).
- No sub-centimeter segments.

| Symptom | Likely structural cause |
|---|---|
| Taper "bunches" — Base values persist too far or Tip hits too early, regardless of `TipFalloffPower` | Uneven segment lengths: chain ratio (bone count) doesn't match arc length. |
| Branch bends in visible straight facets, won't form a smooth arc | Too few / too-long segments — not enough hinges. |
| A short branch sways much faster than its neighbours | `LengthFrequencyVariation` acting on a genuinely short *branch* (not segment). Evening out segment lengths will not change this — lower the exponent or set it to `0`. |
| Bone reads jittery / over-twitchy at rest | Sub-centimeter segment hitting the length/inertia clamp floors. |

---

## 4. Who tunes what — four tiers

DynamicWind's tuning surface splits by *who owns what*. Most tech artists work
in **Tier 3 (per-asset)**. Tier 1 is set once during project setup and shouldn't
be touched per asset; Tier 2 is driven by gameplay/weather state, not tuned
directly; Tier 4 is gameplay-event placement.

| Tier | Scope | Examples | Who owns it |
|---|---|---|---|
| **1. Project setup** | Calibrates the physics baseline across **all** foliage in the project. Set once. | The length ramp (`LengthFrequencyVariation`, `StiffnessCompensation`), absolute frequency/settling defaults, flutter wind ramp | TA lead / rendering engineer |
| **2. Runtime wind feed** | World wind state supplied each frame by gameplay/weather. | `WindDirection`, `WindSpeed`, `WindAmplitude`, `WindTexture` | Wind manager / weather logic |
| **3. Per-asset** | This particular tree/bush/grass — how it responds vs. the project baseline. **The main TA tuning surface.** | Simulation-group physics fields (frequency/settling **scales**, `MaxBend`, `WindResponseScale`, influence ramps), `MaxActiveInstances` | Asset TA |
| **4. Per-instance gameplay** | Localized events. Spawned by gameplay. | Force volumes, push capsules | Gameplay / level designers |

Tier 5 — **the mesh** — gets you mass, drag area, inertia, CoP, and the shedding
coefficient via the auto-bake (see [§2](#2-whats-auto-computed-from-the-mesh-you-dont-tune-these)).
No knobs there for you.

The resolution order for any per-bone physics value is: **per-group override (if
`bOverride*` is checked) → the matching `DynamicWind.Default.Trunk.*` or
`…Default.Branch.*` CVar** (Tier 1). Whether the trunk or branch CVar applies is
decided by the group's `bIsTrunkGroup` flag.

For frequency and settling time the two tiers **combine** rather than one replacing the
other: Tier 1 supplies the absolute Hz and seconds, and the Tier 3 scale multiplies it.
That is what lets a project-wide retune reach assets that have been individually tuned.

> `bIsEnabled` on the asset is **not** a tuning field — it gates whether the bake is
> generated at all, in the editor. An asset with it off has no baked bone data and stays
> in bind pose; it is a setup switch, not a per-asset response control.

---

## 5. Tier 1 — Project-level wind tuning

**Set these once when you spin up the project.** They define the physical
baseline of foliage in your world — the modal inertia correction and how
flutter ramps with wind speed. Per-asset overrides exist for some of them, but
you should almost never need them — if a single asset feels wrong, prefer
tuning that asset's sway frequency or `WindResponseScale` first.

### 5.1 The length ramp — the primary project-level control

**This is where project-level tuning happens.** The ramp grades sway frequency by the
length of the **bone chain the bone belongs to — the longest path through it measured
within its own simulation group**, not the bone's own segment and not the whole skeleton.
A twig on a big tree is graded as a twig. It then couples settling time and amplitude to
that grading, so one set of values produces size-appropriate motion across every asset
instead of a compromise.

#### `LengthFrequencyVariation` — how strongly chain length affects rate

| CVar | Default | Notes |
|---|---|---|
| `DynamicWind.Default.Branch.LengthFrequencyVariation` | `0.3` | Spreads the response across the full range of branch lengths in a typical asset. |
| `DynamicWind.Default.Trunk.LengthFrequencyVariation` | `1.0` | Trunks span a much narrower height range, and the knee softens it further (7.3). |

Shorter chains resolve to a higher frequency. **A faster spring is a stiffer spring** —
making a short branch oscillate quicker also makes it harder for wind to push, so the
same gust moves it less. That is the anti-noodle correction, and it arrives automatically
with the frequency change rather than being a separate knob.

#### Why low exponents read better than `1.0`

This is the part that surprises people. **The exponent does not decide how much frequency
variation you get — the clamps do.**

`LengthFrequencyMin` and `LengthFrequencyMax` bound the *resolved frequency*, and for
branches they ship at **1.5 Hz and 6 Hz**. Those are the two ends of the ramp: the longest
chain in an asset lands near 1.5 Hz, the shortest near 6 Hz, and **no exponent moves either
bound**. All the exponent changes is *which chain lengths reach them*:

| `LengthFrequencyVariation` | Chain lengths still on the gradient |
|---|---|
| `0.2` | 0.13 m – 32 m |
| `0.3` | 0.26 m – 10.1 m |
| `0.5` | 0.44 m – 4.0 m |
| `1.0` | 0.67 m – 2.0 m |
| `1.5` | 0.76 m – 1.6 m |

At `1.0` only chains between about `0.67 m` and `2 m` are still on the ramp. Every chain
shorter is pinned at 6 Hz — all at the same rate, up where motion starts to buzz — and
every chain longer is pinned at 1.5 Hz, also all at the same rate. A real asset spans far
more than a 3:1 range of chain lengths, so most of it saturates at one end or the other,
and **you lose the size differentiation the ramp exists to create**: big branches flatten
into each other, small ones sit over-excited at the ceiling.

At `0.3` the same 1.5–6 Hz range is spread across chains from `0.26 m` to `10 m`, which
comfortably brackets the branch lengths in a real tree. Every chain stays on the gradient,
so the ramp is actually *used* rather than saturated. **That, not the steepness, is why the
low values look best.**

If you want more frequency contrast than `1.5–6 Hz` gives you, **widen that window rather
than steepening the exponent** — raise `DynamicWind.Branch.LengthFrequencyMax`. Steepening
only narrows the band of chains that reach the existing bounds.

#### `StiffnessCompensation` — how much of that stiffening to hand back

| CVar | Default | Notes |
|---|---|---|
| `DynamicWind.{Trunk,Branch}.StiffnessCompensation` | `0.5` | `1.0` cancels the stiffening entirely, so the ramp changes only the *rate* of motion and everything travels the same distance. `0` keeps the full stiffening. `0.5` splits it. |

These two are the intended pair: **`LengthFrequencyVariation` sets how much chain length
changes the motion; `StiffnessCompensation` decides whether that reads as rate
alone, or as rate plus travel distance.** The spring itself stays physical either way —
compensation moves only where the bone comes to rest, not how it oscillates on the way.

Raise compensation when short branches are flicking at the right speed but look too
restrained; lower it when they are travelling too far. Use the mass viewer's *Frequency vs
Length* graph (12.1) while you work — it redraws as you change either CVar.

### 5.2 Flutter wind ramp

Flutter intensity and frequency ramp with wind speed. These six values define the ramp.
Set once per project so storms shimmer consistently across all foliage.

| Field (on `FDynamicWindParameters`) | Default | Notes |
|---|---|---|
| `FlutterWindRampStart` (m/s) | `3.0` | Wind speed at the bottom of the ramp. |
| `FlutterWindRampEnd` (m/s) | `20.0` | Wind speed at the top of the ramp. Pick your project's "storm" wind speed. |
| `FlutterFrequencyScaleStart` | `0.25` | Flutter frequency multiplier at/below the wind-ramp start. |
| `FlutterFrequencyScaleEnd` | `1.0` | Flutter frequency multiplier at/above the wind-ramp end. |
| `FlutterAmplitudeScaleStart` | `1.0` | Calm-wind shimmer baseline. The always-on flutter intensity floor. |
| `FlutterAmplitudeScaleEnd` | `1.0` | **Main storm-shimmer dial.** Bump above `Start` until heavy wind shimmer reads. |

The four scale fields drive a **geometric** ramp, `exp2(t * log2(End / Start))`, so both
endpoints must stay positive — they are clamped to a minimum of `0.01`. A zero endpoint
would pin the scale at `Start` for every wind speed and make `End` unreachable.

Each has a console override for live tuning, taking effect immediately without
re-authoring the parameters struct. `-1` (the default) means "use the authored value":

| CVar | Default | Notes |
|---|---|---|
| `DynamicWind.OverrideFlutterFrequencyScaleStart` | `-1.0` | Overrides the authored frequency ramp start. |
| `DynamicWind.OverrideFlutterFrequencyScaleEnd` | `-1.0` | Overrides the authored frequency ramp end. |
| `DynamicWind.OverrideFlutterAmplitudeScaleStart` | `-1.0` | Overrides the authored amplitude ramp start. |
| `DynamicWind.OverrideFlutterAmplitudeScaleEnd` | `-1.0` | Overrides the authored amplitude ramp end. |

Overrides are floored at `0.01` like the properties, so typing `0` gives you the minimum
rather than a collapsed ramp.

**Simple recipe:** set `FlutterWindRampEnd` to your project's storm wind speed
(typically 15–25 m/s). Leave `FlutterAmplitudeScaleStart` at `1.0`. Tune
`FlutterAmplitudeScaleEnd` upward (typical: `1.5–3.0`) until storms shimmer
hard enough to read — use the override CVars to find the value, then bake it into the
parameters struct.

### 5.3 Misc project CVars

| CVar | Default | Notes |
|---|---|---|
| `DynamicWind.Mode` | `1` | `1`=force-based (this guide). `0`=stateless stylized wind (legacy canned animation only; no integrator, bone state or forces). |
| `DynamicWind.SpeedRateOfChange` | `10.0` | Slew rate (m/s per second) on wind **speed** changes - prevents pops. Applies to speed fed through the parameters struct as well as the override. Crosses the full 0-20 m/s range in ~2 s. |
| `DynamicWind.AmplitudeRateOfChange` | `0.5` | Same for **amplitude**. Separate knob because the units differ - amplitude is a ~0-1 multiplier, so the default crosses its full range in ~2 s. |
| `DynamicWind.MaxActiveInstances` | `256` | Default per-mesh per-instance track budget when the asset doesn't set its own. |
| `DynamicWind.DemoteGracePeriod` (s) | `3.0` | How long an inactive per-instance track lingers before demoting. Tune up to avoid pop, down to reduce slot pressure. |
| `DynamicWind.MinActiveInstances` | `0` | Floor on the per-mesh track budget. |
| `DynamicWind.TrimDecayTime` (s) | `0.0` | Decay window used when trimming tracks back toward the floor. `0` disables. |
| `DynamicWind.PreferAsyncCompute` | `false` | Perf knob — run on async compute if supported. |
| `DynamicWind.Cull.UseDeformingHint` | `1` | Perf knob — skip simulation for Nanite instances no view is animating. |
| `DynamicWind.Enable` | `true` | Master switch for the whole system. |
| `DynamicWind.Force.Enable` | `true` | Master switch for per-instance force components. |
| `DynamicWind.UseGlobalDefaults` | `0` | `1` ignores **every** per-asset override and resolves purely from the `Default.*` CVars. Useful for judging the project baseline without asset noise. |
| `DynamicWind.ExternalVolume.SpeedThreshold` (m/s) | `3.0` | Velocity a volume texel must exceed to count as occupied for promotion. |

#### The length ramp and its couplings

These are the project-level shape of the frequency/settling model described in 7.3. The
curve graph in the mass viewer (12.3) plots the result of all of them together.

| CVar | Trunk default | Branch default | Notes |
|---|---|---|---|
| `DynamicWind.{Trunk,Branch}.LengthReference` (m) | `1.0` | `1.0` | Pivot length where the ramp multiplier is exactly `1.0`. Shifts the whole active band. |
| `DynamicWind.{Trunk,Branch}.LengthFrequencyMin` (Hz) | `0.5` | `1.5` | Lower bound feeding the multiplier floor. |
| `DynamicWind.{Trunk,Branch}.LengthFrequencyMax` (Hz) | `6.0` | `6.0` | Upper bound feeding the multiplier ceiling. Raising the branch value widens the active band at the small end — the main knob for twigs pinned flat. See the trunk caveat in 7.3. |
| `DynamicWind.{Trunk,Branch}.MaxSettlingTime` (s) | `6.0` | `6.0` | Ceiling on resolved settling time. |
| `DynamicWind.Default.{Trunk,Branch}.LengthFrequencyVariation` | `1.0` | `0.3` | Ramp exponent when the group does not override it. |
| `DynamicWind.Trunk.LengthFrequencyKneeStart` (m) | `6.0` | — | Trunk only. Height below which the knee exponent applies in full. |
| `DynamicWind.Trunk.LengthFrequencyKneeEnd` (m) | `14.0` | — | Trunk only. Height above which the group exponent applies in full. |
| `DynamicWind.Trunk.LengthFrequencyKneeVariation` | `0.2` | — | Trunk only. Exponent at and below `KneeStart`. |
| `DynamicWind.SettlingTimeRampExponent` | `1.7` | `1.7` | How hard settling time follows frequency. `1.0` keeps bounce count size-invariant. |
| `DynamicWind.{Trunk,Branch}.StiffnessCompensation` | `0.5` | `0.5` | How much of the ramp's `1/f²` amplitude loss to restore. `1.0` cancels it exactly. |
| `DynamicWind.{Trunk,Branch}.DragCoefficient` | `0.9` | `1.2` | Per-group-type drag coefficient. |

#### Project-level frequency and settling defaults

These are the **absolute** values that per-group scales multiply (see 7.3).

| CVar | Trunk default | Branch default |
|---|---|---|
| `DynamicWind.Default.{Trunk,Branch}.BaseFrequency` (Hz) | `4.5` | `3.0` |
| `DynamicWind.Default.{Trunk,Branch}.TipFrequency` (Hz) | `6.0` | `4.0` |
| `DynamicWind.Default.{Trunk,Branch}.BaseSettlingTime` (s) | `1.2` | `1.2` |
| `DynamicWind.Default.{Trunk,Branch}.TipSettlingTime` (s) | `0.6` | `0.8` |
| `DynamicWind.Default.{Trunk,Branch}.BaseMaxBend` (rad) | `0.0` | `1.0` |
| `DynamicWind.Default.{Trunk,Branch}.TipMaxBend` (rad) | `1.5` | `2.0` |
| `DynamicWind.Default.{Trunk,Branch}.TipFalloffPower` | `1.0` | `1.0` |
| `DynamicWind.Default.{Trunk,Branch}.WindResponseScale` | `1.0` | `1.0` |
| `DynamicWind.Default.Flutter.Frequency` | `1.0` | `1.0` |

---

## 6. Tier 2 — Runtime wind feed (`FDynamicWindParameters`)

The world's wind state, in motion — wired up by whatever runs your wind in-game
(a wind manager or transform-provider plumbing). Driven by gameplay/weather;
not "tuned" in the static sense.

### 6.1 Wind speed reference

| Wind speed | Feel | Notes |
|---|---|---|
| `3 m/s`  | Light breeze | Leaves rustle. |
| `5 m/s`  | Default | Visible sway. |
| `10 m/s` | Stiff breeze | ~4× the push of 5 m/s — force scales with wind speed *squared*. |
| `20 m/s` | Storm | Dramatic bending. |
| `30+ m/s` | Gale | ~75 mph; engine caps around here. |

### 6.2 The fields

| Field | What it does |
|---|---|
| `WindDirection` | World-space direction wind blows TOWARD. |
| `WindSpeed` (m/s) | The actual wind speed. Driven by weather/storms. Drives aerodynamic pressure everywhere. |
| `WindTexture` | 2D noise sampled for spatial turbulence variation. Without it, drag noise is purely temporal. |

### 6.3 `WindAmplitude` — depends on your project

This one's worth its own callout because the right usage depends on scene style.

- **Physically-based scenes:** treat `WindAmplitude` as a *calibration constant*.
  Set once and leave it. Modulate `WindSpeed` for storms instead so force
  scaling stays physically consistent — a 2× wind speed is a 4× push, which is
  what you want.
- **Stylized scenes:** OK to modulate `WindAmplitude` dynamically. It's a global
  multiplier on applied torque (sway *and* flutter together) — the global
  intensity knob. Useful for fading wind in/out for indoor scenes, dramatic
  beats, or designer-driven storm flares.

### 6.4 External velocity volumes

The global wind feed is uniform across the world. An **external velocity volume** injects a
local 3D velocity field on top of it — a fluid sim, an explosion shockwave, rotor wash —
without going through the force/capsule path. Foliage inside the volume reads the field
directly and both sways and flutters from it.

**Up to four volumes** may be registered at once
(`DYNAMIC_WIND_MAX_EXTERNAL_VOLUMES` in `DynamicWindCommon.h`).

#### Registering one

The subsystem owns the registry, and all three entry points are Blueprint-callable:

| Function | Notes |
|---|---|
| `RegisterExternalVolume(Params)` | Returns a generation-safe `FDynamicWindSimulationVolumeHandle`. |
| `UpdateExternalVolume(Handle, Params)` | Re-push after moving the volume or swapping its texture. No-op on a stale handle. |
| `ReleaseExternalVolume(Handle)` | No-op on a stale handle. |

`FDynamicWindSimulationVolumeParameters` carries three fields:

| Field | Default | Notes |
|---|---|---|
| `VolumeTexture` | `nullptr` | A `UTextureRenderTargetVolume` holding RGB velocity. Whatever writes it — Niagara, a compute pass, a render-target blueprint — is up to you. |
| `VolumeUVToWorld` | identity | `FTransform` mapping the texture's `[0,1]` UVW space to world space. Non-uniform scale is fine, so the volume can cover a non-cubic region; shear is not expressed. |
| `VelocityToMeters` | `0.01` | Converts sampled texel units to m/s. `0.01` for cm/s. **Clamped to a `0.0001` minimum** — zero would silence the volume while still paying for its occupancy build and dispatch every frame. |

**A moving volume must call `UpdateExternalVolume` each time it moves.** The transform is
captured at registration; the subsystem does not poll the component.

#### Occupancy — why registering a volume is cheap

A volume that covers a large region mostly contains still air, and testing every instance
against every texel would be wasteful. Each registered volume therefore gets a
**hierarchical occupancy bitmask** built on the GPU: one bit per cell marking whether that
cell's velocity exceeds

| CVar | Default | Notes |
|---|---|---|
| `DynamicWind.ExternalVolume.SpeedThreshold` (m/s) | `3.0` | Velocity a texel must exceed to count as occupied. Raise it to promote fewer instances in gently-moving fields; lower it to catch subtle flow. |

The mask is folded down through every mip level (up to
`DYNAMIC_WIND_OCCUPANCY_MAX_LEVELS`, currently 10) in a single dispatch, so a primitive
bound of any size can be tested against the appropriate level with one lookup. Promotion
culling uses it: an instance is only promoted to its own simulation track if its bounds
overlap an occupied cell. **A registered volume sitting over still air costs the occupancy
build and nothing more.**

#### Interaction with promotion

External volumes are a promotion trigger in their own right, alongside forces and push
capsules (see §9). An instance inside an occupied region earns a track; when the field
quiets or moves away, it demotes on the usual grace period. That means a fluid sim sweeping
across a field of grass promotes and demotes instances as it passes, and the track budget
(`MaxActiveInstances`) applies exactly as it does for forces.

#### Cost

The evaluation shader is **permuted on volume count** (`0`–`4`), so a project registering
no volumes compiles and runs a variant with the whole sampling branch removed — there is no
runtime cost to the feature being available. Each additional registered volume adds one
sampling path to the permutation in use.

#### Trying it out

`UDynamicWindTestVolumeComponent` (a `UBoxComponent` subclass) creates a volume render
target, fills it, keeps it centred on the component and registers it with the subsystem —
the quickest way to see the feature work without building a fluid sim. Its `Resolution`
defaults to `32³` and it exposes the same `VelocityToMeters`. Use
`DynamicWind.Debug.VolumeArrow.Enable 1` to draw an arrow per texel and confirm the field
is oriented as you expect; `VolumeArrow.Stride` thins the arrows on dense volumes.

---

## 7. Tier 3 — Per-asset tuning

### 7.1 Asset top level (`UDynamicWindSkeletalData`)

Open the asset (it lives as `AssetUserData` on the SkeletalMesh).

| Field | Meaning |
|---|---|
| `bIsEnabled` | Gates the mesh-physics bake. Off = no mass/drag/inertia data, integrator emits zero-stiffness/zero-drag and the bone holds bind pose under any force. Effectively a master switch even in force mode. |
| `MaxActiveInstances` / `bOverrideMaxActiveInstances` | Cap on simultaneously-active per-instance integrator tracks for this mesh. When exceeded, extra instances fall back to the shared cardinal pool. Tune **up** when every visible copy needs its own response to nearby forces (hero foliage at low draw counts); tune **down** to save GPU budget on assets where shared animation is good enough (dense scatter like grass, weeds). |
| `SimulationGroups` | The actual tuning surface — see below. |
| `Density` (kg/m³) | Bulk density used to turn wood volume into mass. Softwood (spruce, pine) ~450–550; hardwood ~700–900. Default `700`. **Changing this re-bakes.** |
| `LeafArealDensity` (kg/m²) | Leaf mass per unit surface area, for geometry that encloses no volume. Default `0.6`. **Changing this re-bakes.** |
| `bIncludeAssemblyGeometry` | Whether Nanite assembly parts contribute mass, drag and area at all. |

#### Density and LeafArealDensity

These are the only knobs that change what the *bake* produces, so they are the lever
for "this asset is too heavy / too floppy" problems that no amount of frequency tuning
fixes. Both feed the derived data key, so editing either forces a re-bake.

Neither changes how **fast** anything oscillates. Stiffness is derived from the target
frequency and the baked inertia, so raising `Density` raises mass and inertia together
and the sway rate stays put — what moves is how far a bone deflects under the same
wind, and how much its subtree loads the joints above it.

`LeafArealDensity` is the one to reach for on dense canopies. Leaf mass dominates
branch-tip inertia, so lowering it is what makes tips lively again; raising it settles
a canopy that flails. It is clamped above zero — zero leaf mass on card geometry gives
the massless-sail behaviour the wood/leaf split exists to prevent.

> **Ordering:** re-bake before you judge any frequency or amplitude work. Mass feeds
> inertia, which feeds the stiffness solve, so numbers measured before a density change
> do not carry over.

> **Parametric-wind-only fields:** `bIsGroundCover` and `GustAttenuation`
> affect the legacy parametric/cardinal rotation used by `DynamicWind.Mode 0`.
> They do not alter the force-mode integrator path.

### 7.2 Simulation Groups (`FDynamicWindSimulationGroupData`)

A simulation group is a labeled set of bones (e.g. "trunk", "low_branches",
"leaves") that share physics parameters. **This is where you'll spend most of
your tuning time.** Every parameter below tapers **Base → Tip** along the chain
via `TipFalloffPower`. Set Base = Tip for uniform behavior.

For Base&rarr;Tip tapers, defaults shown as `Base → Tip` (or a single number
when Base = Tip, i.e. no taper).

| Field | Branch default | Trunk default | What it controls |
|---|---|---|---|
| `bIsTrunkGroup` | `false` | `true` | Switches taper basis (chain ratio for branches; Z/SkeletonHeight for trunks) and which CVar defaults apply. **Set this first.** |
| `Base/TipFrequencyScale` (multiplier) | `1.0` | `1.0` | **Multiplier on the resolved default frequency**, not an absolute Hz value. `1.0` = exactly the project default for this group type. `2.0` = twice as fast (and so a quarter the amplitude — see 7.3). Tapers Base&rarr;Tip like everything else, so `1.0 → 1.4` biases the tip whippier. |
| `Base/TipSettlingTimeScale` (multiplier) | `1.0` | `1.0` | **Multiplier on the resolved default settling time.** `1.0` = the project default. `>1` rings longer, `<1` snaps. Applied after the length ramp's own settling coupling, so it biases the whole ramp rather than replacing it. |
| `Base/TipMaxBend` (rad chain budget) | `2.0` | `0 → 1.5` | **Total bend budget for the whole chain, in radians end to end** (1.57 = 90°) — not a per-joint angle. Runtime divides it by the group path length to produce the per-bone curvature limit (radians per metre). Applies to trunk and branch groups alike. `0` = rigid. Sway and flutter are clamped against the resulting runtime limit. |
| `TipFalloffPower` | `1.0` | `1.0` | Power curve on every Base→Tip lerp, including the Scale values. `>1` reaches Tip values **earlier** along the chain; `<1` holds Base values longer, giving a rooted base and a whippy tip. `1.0` is a straight linear ramp. |
| `LengthFrequencyVariation` | group property `0.5`; CVar fallback `0.3` | group property `0.5`; CVar fallback `1.0` | `>0` makes shorter structures sway faster (see 3.3 and 7.3) — keyed on group-scoped path length for branches and on tree height for trunks, never on segment length. `0` disables the ramp entirely for this group, including its settling coupling and stiffness compensation. |
| `FlutterFrequency` | `1.0` | `1.0` | Multiplier on per-bone natural frequency for the flutter oscillator. `>1` = fast shimmer above sway; `<1` = slower buffet. Combines with the project-level flutter ramp (Tier 1). |
| `WindResponseScale` | `1.0` | `1.0` | **Per-asset intensity knob.** Scales `DragArea` for this group (sway AND flutter together). The asset-level counterpart to global `WindAmplitude` — use to dial individual foliage assets up or down vs. the project baseline. |


### 7.3 Tuning frequency — and why it also controls amplitude

> **Frequency and settling time are authored as *scales*, not absolute values.**
> `BaseFrequencyScale`/`TipFrequencyScale` and `BaseSettlingTimeScale`/`TipSettlingTimeScale`
> all default to `1.0`, meaning "use the project default for this group type". The
> absolute Hz and seconds live in the Tier 1 CVars
> (`DynamicWind.Default.{Trunk,Branch}.{Base,Tip}{Frequency,SettlingTime}`).
> Authoring a scale of `1.3` says *"30% faster than the model says"*, and it keeps
> tracking the model when the project baseline is retuned. Read the resolved Hz in the
> mass viewer panel (section 12.3) — you never have to compute it by hand.

**A faster spring is a stiffer spring.** Stiffness is derived from the resolved frequency,
so raising frequency also makes a bone harder for wind to push — the same gust moves it
less. Double a frequency and it travels about a quarter as far. That coupling is why
frequency is not a safe thing to reach for when you only want to change the *rate* of
motion.

**Which is why the two ways of raising frequency behave differently.**

| Source of the frequency change | Amplitude effect |
|---|---|
| The **length ramp** (`LengthFrequencyVariation`) | Partly handed back by `StiffnessCompensation`. At the shipped `0.5` a chain that runs twice as fast travels about **half** as far, not a quarter. At `1.0` it travels the **same** distance and only the rate changes. |
| An authored **`Base/TipFrequencyScale`** | **Not compensated at all.** Compensation keys off the ramp's own length multiplier, so a group you set to `2.0` runs twice as fast *and* travels a quarter as far. |

That asymmetry is deliberate: the ramp is a model of size, so its amplitude side-effect is
something you get to dial; an authored scale is you overriding the model, so it lands in
full. It also means **a frequency scale is the strongest amplitude control in the system,
and the least obvious one.** If you find yourself reaching for it to calm something down,
the ramp or `WindResponseScale` is almost always the better lever.

**Set compensation for the relationship you want between size and travel distance, then
use the ramp to set rate.**

#### The noodling failure case

Short branches are where this bites. Curvature works out roughly as:

```
curvature  ~  1 / (f^2 * branchLength^2)
```

So at a **single frequency for the whole asset**, a short branch takes on far more
curvature than a long one — it has less mass and inertia to resist the wind it catches. A
rate that looks right on a hero bough leaves twigs and small shrubs wobbling through
huge arcs.

That reads as **noodling**: rubbery, spaghetti-like motion, tips describing big lazy
loops instead of flicking. It is not a damping problem and not a clamp problem — the
branch is simply too soft for its size, because its stiffness came from a rate that
ignored its size.

**The fix is the length ramp.** Raising `LengthFrequencyVariation` makes short chains
resolve to a higher frequency *because they are short*, and the accompanying stiffening
firms up exactly the branches that were too soft — in proportion, per chain, with the long
ones untouched. Raising a group's frequency scale instead applies the same correction
everywhere, stiffening the boughs you already had right.

**But compensation decides how much of that fix survives.** The stiffening *is* the
anti-noodle correction, and `StiffnessCompensation` hands it back:

| Compensation | Effect on noodling |
|---|---|
| `0` | Full stiffening kept. Strongest anti-noodle effect, but short branches also visibly travel less than long ones. |
| `0.5` (shipped) | Half kept. Short branches firm up noticeably while still reading as lively. |
| `1.0` | Stiffening entirely handed back. Short chains run faster but travel just as far — **so the ramp no longer fixes noodling at all.** |

So the two CVars are not independent knobs for this problem: **at compensation `1.0` no
amount of `LengthFrequencyVariation` will calm a noodling twig**, because every bit of
stiffening the ramp produces is being given straight back. If you have raised the exponent
and nothing firmed up, check compensation before pushing the exponent further.

#### Let length do it for you: the length ramp

Rather than hand-tuning each group, the ramp scales frequency by the arc length of the
bone chain through that bone, measured **within its own simulation group** — not the
bone's segment, and not the whole skeleton (see 3.3):

```
Multiplier = (LengthReference / pathLength) ^ LengthFrequencyVariation
f          = resolvedDefault * FrequencyScale * Multiplier
```

Shorter branches get proportionally higher frequency, which is both the correct
cantilever behaviour and exactly the anti-noodle correction described above — applied
automatically, per branch, instead of as a global compromise.

The ramp is **always on** when `LengthFrequencyVariation > 0`; authoring a frequency scale
does not bypass it. Every group therefore gets the same three coupled effects, and the
project can be retuned once for all assets.

| `LengthFrequencyVariation` | Effect |
|---|---|
| `0` | Ramp off for this group, including its settling coupling and stiffness compensation. |
| `0.3` (branch CVar default) | Gentle separation. Short branches firm up without the long ones changing much. |
| `0.5` (group property default) | Moderate separation. |
| `1.0` (trunk CVar default) | Physically correct for a tapering beam, and makes curvature **length-invariant** — short and long structures take the same curvature. |
| `>1.0` | The shortest structures run away and the clamp does all the work, flattening the distinction the law exists to create. Not recommended. |

#### The clamp band — why the curve looks flat at both ends

The ramp cannot push frequency outside `LengthFrequencyMin`–`LengthFrequencyMax`, shipped
for branches at **1.5–6 Hz**. The bound is applied to the length *multiplier* rather than to
each bone individually, which is what lets a base-to-tip taper keep its ratio when it clamps
instead of collapsing onto the limit — the whole taper shifts together.

With branch defaults (`LengthReference 1.0`, `Variation 0.3`) the ramp is therefore only
active between roughly **0.26 m and 10.1 m** of chain length. Outside that band the curve is
flat — not because tuning failed, but because frequency has hit a bound. Many twigs are
shorter than 0.26 m and sit pinned at 6 Hz.

To bring more short chains onto the ramp, raise `DynamicWind.Branch.LengthFrequencyMax`. At
`12.0` the saturation point moves from 0.26 m to about 0.03 m, which brings nearly every
branch into the gradient. To shift the whole band instead of widening it, move
`DynamicWind.Branch.LengthReference` — the chain length that resolves to exactly the group
default.

> **Known limitation.** The trunk ceiling (`Trunk.LengthFrequencyMax`, `6.0` Hz) is the same
> value as the trunk tip default (`6.0` Hz), so there is **no headroom above the default** —
> the ramp can only ever slow a trunk down, never speed one up. The "shorter than reference
> sways faster" half of the trunk curve is unreachable, and `Trunk.LengthFrequencyMax` has
> no effect as shipped. Raise it above the tip frequency to get that half back.

#### The trunk knee

Trunks run the same term against **tree height**, with one addition: the exponent itself
blends across a height band, so the gradient stays soft through the heights most assets
occupy and only steepens once a trunk is genuinely tall.

| CVar | Default | Meaning |
|---|---|---|
| `DynamicWind.Trunk.LengthFrequencyKneeStart` | `6.0` | Height (m) below which the knee exponent applies in full. |
| `DynamicWind.Trunk.LengthFrequencyKneeEnd` | `14.0` | Height (m) above which the group's own exponent applies in full. |
| `DynamicWind.Trunk.LengthFrequencyKneeVariation` | `0.2` | Exponent used at and below `KneeStart`. Lower = flatter response among short and mid trunks. |

Between the two heights the exponent is smoothstepped from `KneeVariation` up to the
group's `LengthFrequencyVariation`. Branches have **no** knee — they are a single power
law between the two clamps.

#### Settling time follows frequency

Raising frequency alone would change how *damped* everything reads, so the ramp scales
settling time by the inverse:

```
SettlingScale = 1 / Multiplier ^ DynamicWind.SettlingTimeRampExponent     (default 1.7)
SettlingTime  = resolvedDefault * SettlingTimeScale * SettlingScale
```

At an exponent of `1.0` the product `f × SettlingTime` is invariant, so every bone
bounces the **same number of times** regardless of length — only the rate differs. The
shipped `1.7` over-damps short structures relative to that, so twigs settle in fewer
bounces than boughs. This is the knob for "how much does size affect dampedness",
independent of the frequency curve itself.

The result is bounded by `DynamicWind.{Trunk,Branch}.MaxSettlingTime` (both `6.0` s).

> **Known limitation.** The exponent also determines whether `MaxSettlingTime` is
> reachable at all. For branches the multiplier floors at `0.5×`, so the largest settling
> scale is `0.5^-exponent` — `2.0×` at exponent `1.0`, `3.25×` at `1.7`. Against a
> `MaxScale` of `6.0 / 1.2 = 5.0×` the ceiling is not reached until the exponent passes
> about `2.32`. For trunks the opposite happens: the multiplier floors near `0.111×`, so
> at exponent `1.7` the scale wants ~`42×` and trunks pin against the 6 s cap from about
> 8–10 m upward. The exponent is currently the de facto ceiling, and it behaves
> differently for the two group types.

#### Stiffness compensation

Because stiffness goes as `f²`, the ramp would quietly shrink the motion of every short
branch it speeds up. `DynamicWind.{Trunk,Branch}.StiffnessCompensation` (default `0.5`) scales the
equilibrium back:

```
CurvatureGain = Multiplier ^ (2 * Compensation)
```

At `1.0` it cancels the `f²` stiffening exactly — the ramp then changes only the *rate*
of motion, not how far things move. At `0` you get the raw `1/f²` amplitude loss. The
shipped `0.5` restores half of it. Frequency and damping stay physical either way; only
the equilibrium is scaled.

**Important:** the ramp keys off **path length**, not segment length. Re-boning a chain
more finely will not change it, and grading segment lengths within a chain will not
either. If one branch behaves differently from its neighbour, the cause is that it is
genuinely a different *length*.

#### Two side effects of a faster resolved frequency

**It can get ringy.** A faster oscillation covers more cycles in the same settling window,
so it reads as less damped. The ramp's settling coupling exists to cancel this — it shortens
the settle by the same factor the frequency rose — but if a group still rings after you
raise the exponent, lower `Base/TipSettlingTimeScale`, or raise
`DynamicWind.SettlingTimeRampExponent` so the coupling bites harder with size.

**Too high aliases.** The sway integrator is analytically stable and will not blow up,
but above roughly half the simulation rate the motion aliases into buzz or jitter.
That is what `LengthFrequencyMax` (6 Hz for both trunk and branch) is protecting against;
treat chains sitting on that ceiling as a sign the exponent is too aggressive for the
range of chain lengths in that asset.

#### Recipe

1. Leave the scales at `1.0` and judge the **project defaults** first, on a mid-sized
   branch — not the biggest or the smallest. Open the mass viewer (12.3) and switch the
   graph to *Frequency vs Length* so you can see the whole ramp while you work.
2. Raise `LengthFrequencyVariation` toward `1.0` until the short branches stop noodling.
   This is almost always better than raising the frequency scale, which would stiffen the
   large branches you already had right.
3. If short branches are still pinned flat, you are against the clamp — raise
   `DynamicWind.Branch.LengthFrequencyMax`. The graph shows the flat region directly.
4. Only now reach for `Base/TipFrequencyScale`, and only on groups that genuinely need to
   deviate from the project model. Watch the resolved Hz readout as you drag it.
5. If the higher frequency causes ringing, lower `Base/TipSettlingTimeScale`, or change
   `DynamicWind.SettlingTimeRampExponent` if the problem is size-dependent rather than
   asset-wide. The *Bounces vs Length* graph mode makes that distinction visible: a flat
   line means bounce count is size-invariant, a slope means it is not.
6. Check with `DynamicWind.Debug.Bone.Enable 1`. Raising frequency lowers equilibrium
   amplitude, so it is also the way to pull bones **out** of the clamped (red) regime
   when they are pinned and unresponsive.



---

## 8. Tier 4 — Per-instance forces (`UDynamicWindForceComponent`)

Spawnable component, inherits `USphereComponent` so the editor's wireframe
sphere already shows the radius.

| Property | Default | Tuning |
|---|---|---|
| `Strength` (Pa) | `100` | **Pressure at the origin.** Multiplied internally by per-bone `DragArea` (m²) to produce force in Newtons. Reference values from the header tooltip:<br>· ~30 Pa = walking person<br>· ~100 Pa = vehicle pass<br>· ~500 Pa = grenade close-range<br>· ~1000 Pa = strong shockwave |
| `SphereRadius` (cm) | `800` | Inherited from `USphereComponent`. Bones farther than this from origin get nothing. |
| `FalloffPower` | `2.0` | Exponent on the radial linear-pressure falloff. `1` = linear, `2` = quadratic (default — smooth center, sharp edge), higher = concentrated near center. |
| `StrengthVarianceAmount` | `0.0` | Slow modulation amplitude. `0` = constant, `1` = oscillates between `0` and `2×Strength`. |
| `StrengthVarianceFrequency` (Hz) | `0.3` | How fast the slow modulation cycles. Combined with a per-actor position seed so multiple emitters don't pulse in unison. |

Internally, the strength is converted back to an effective wind speed
(`v = √(2·P/ρ)`) and run through the same drag/shedding code as global wind.
That means a "windy area" force volume gets the same turbulence, shedding, and
gust modulation as the global wind field — you can drop one near a fan, a
turbine, a jetpack jet, or a chopper downwash and it feels consistent with
the world wind.

### Push capsules (`UDynamicWindPushCapsuleComponent`)

Direct contact force — no aerodynamics, no shedding, no turbulence. Use for
character contact (player wading through grass), vehicle hulls grazing
foliage, doors swinging through brush.

| Property | Notes |
|---|---|
| `A`, `B` (cm) | Endpoints of the capsule axis. |
| `Radius` (cm) | Capsule radius. |
| `Strength` | Direct force scale. Default `1000` — higher than force volumes because there's no `DragArea` multiplier. |
| `PenetrationFalloff` | Exponent on penetration depth. `1` = linear, `2` = quadratic. Higher concentrates push near the surface. |

---

## 9. Promotion & demotion — how instances earn their own track

Not every visible foliage instance runs its own integrator. To keep GPU cost
sane, DynamicWind uses a two-tier scheme:

- **Cardinal pool (shared, cheap):** Instances not under any per-instance force
  share a small pool of pre-computed simulation tracks (one per directionality
  slot). All instances in a slot look identical.
- **Per-instance track (promoted, individual):** When a force volume or push
  capsule overlaps an instance, it's *promoted* to its own integrator track
  with private state. This is what makes localized gameplay events read
  individually instead of as a synchronized wave across all foliage.

### 9.1 The lifecycle

```
Cardinal (pool)
      │ force touches; seeds from cardinal
      ▼
Promoted (active)
      │ force leaves
      ▼
Decay (grace: DemoteGracePeriod)
      │ grace expires; forces clear
      ▼
Fading (blend toward cardinal: DemoteFadeDuration)
      │ fade completes
      └──────────────► Cardinal (pool)
```

Fading tracks remain alive and continue occupying the per-instance pool. A force
re-touch during fade cancels the fade and resumes the private track.

1. **Cardinal (default).** Instance reads from the shared cardinal pool.
2. **Promotion.** A force overlaps the instance → it gets its own track. The
   new track *seeds* its initial bend state from the cardinal pool, so the
   promotion is invisible — no pop at the moment of touch.
3. **Active.** Track integrates per-frame as long as any force touches it.
4. **Decay.** When no force touches the instance anymore, a grace timer starts.
   The track keeps running under global wind while it relaxes, but counts as
   inactive against the cap.
5. **Fade-out.** When the grace period expires, forces are cleared and the
   track remains alive while its output blends toward the matching cardinal
   state over `DynamicWind.DemoteFadeDuration` seconds. The cardinal slice is
   kept integrating during this blend so the target remains current. Trunk
   bones use the full fade window; branch bones converge faster according to
   `DynamicWind.DemoteFadeStagger`.
6. **Demotion.** When the fade completes, the track is freed and the instance
   returns to the cardinal pool. A committed slot with fade duration `0` skips
   the blend; a slot outside the committed cap also demotes immediately.

### 9.2 The decay timer (`DynamicWind.DemoteGracePeriod`)

| CVar | Default | What it does |
|---|---|---|
| `DynamicWind.DemoteGracePeriod` (s) | `3.0` | Grace period after the last force frame. When it expires, the track enters fade-out. |
| `DynamicWind.DemoteFadeDuration` (s) | `0.4` | Duration of the output blend toward the matching cardinal state. `0` skips the blend for committed slots. |
| `DynamicWind.DemoteFadeStagger` | `2/3` | Branch fade stagger. Clamped below `1.0`; at `2/3`, branches converge in one-third of the full fade window while trunks use the full window. |

The grace period lets the track relax under global wind before fade-out begins.
During fade-out, forces are cleared and the output blends toward the matching
cardinal state rather than snapping directly to it. **Roughly: the grace period
should be at least one or two settling-times of the asset's slowest sway.**
Trunks default to ~4 s settling time; 3 s provides less than one settling time
for slow trees, while 5+ s provides more margin for hero trees.

### 9.3 Trade-off

- **Higher `DemoteGracePeriod`** → more time for the track to relax before
  fade-out, but more concurrent tracks alive and more pressure against
  `MaxActiveInstances`.
- **Lower `DemoteGracePeriod`** → cheaper, but starts fade-out sooner; the fade
  duration controls how long the visual blend lasts.
- **Default `3.0`** is a reasonable middle ground for most projects.

`DynamicWind.DemoteFadeDuration` defaults to `0.4 s`. It controls the blend from
per-instance output to the matching cardinal output after the grace period.
`0` restores immediate demotion for committed slots. The value is clamped to a
non-negative duration.

`DynamicWind.DemoteFadeStagger` defaults to `2/3` and is clamped below `1.0`.
Trunk bones use the full fade window; branch bones converge faster. At `2/3`,
branches complete in the first one-third of the fade window. A force that
re-touches a fading instance clears the fade and resumes its private track.

### 9.4 Interaction with `MaxActiveInstances`

The per-asset `MaxActiveInstances` cap counts **active, grace-period, and fading**
tracks. Total occupancy can last approximately `DemoteGracePeriod +
DemoteFadeDuration`. Two consequences:

- In scenes with lots of brief force events sweeping across foliage, the cap
  can fill with grace-period and fading tracks even when very few instances are
  currently under force.
- When the cap is hit and a new instance needs promotion, an existing track may
  be reclaimed outside the normal grace/fade lifecycle. That reclamation can
  show a pop, so cap hits remain visible artifacts rather than only budget
  alarms.

### 9.5 Symptoms

| Symptom | Likely cause |
|---|---|
| Visible pop when foliage exits a force region | Increase `DemoteGracePeriod` to allow more relaxation, or increase `DemoteFadeDuration` to lengthen the blend. |
| Foliage near a force not responding individually | Cap hit. Bump `MaxActiveInstances` for the asset, or lower `DemoteGracePeriod` to free decaying tracks faster. |
| First frame after a force touches an asset looks fine | That's promotion seeding from cardinal — by design. |
| A fading instance is touched by a force | The fade is cancelled and the private track resumes. |

---

## 10. Recommended tuning workflow

Two-pass: get the asset feeling right alone, then re-check it in context with
wind dialed up/down.

### Pass 1 — asset in isolation

1. **Designate groups.** Put trunk bones in a group with `bIsTrunkGroup =
   true`, branches in their own groups. The taper basis (chain ratio for
   branches, Z/SkeletonHeight for trunks) only flips when this is right.
2. **Judge the ramp, not the asset.** Leave every scale at `1.0` and watch the asset
   under steady wind (`DynamicWind.OverrideSpeed 8`). Open the Wind Mass Viewer (12.1)
   and switch the graph to *Frequency vs Length* so you can see where this asset's chains
   sit on the ramp while you work. Most "this asset feels wrong" problems are the ramp
   being wrong for the whole project, not the asset needing its own values.
3. **Short chains noodling?** Raise `LengthFrequencyVariation`. If nothing firms up, check
   `StiffnessCompensation` — at `1.0` it hands the stiffening straight back and the
   ramp cannot fix noodling at all. If chains are pinned flat at either end of the graph,
   you are against the clamp: raise `DynamicWind.Branch.LengthFrequencyMax`.
4. **Settling.** Briefly punch wind down to `0` and watch how long it takes to settle.
   `Base/TipSettlingTimeScale` is a **multiplier**, not seconds — read the resolved
   seconds in the panel. Less ringing → lower number. Heavy/wet leaves → higher.
5. **MaxBend.** Push wind up (`DynamicWind.OverrideSpeed 20`). Make sure the
   silhouette never clips into nearby walls/ground. If it's still timid,
   raise `TipMaxBend`. If it punches through geometry, lower it.
6. **TipFalloffPower.** If only the very tip moves, tune up (`>1`) to reach Tip values
   earlier along the chain. For a rooted base with a whippy end, tune down (`<1`).
7. **Scales, only if the asset genuinely differs from the model.** `Base/TipFrequencyScale`
   is a multiplier on the project default — watch the resolved Hz as you drag it, and note
   an authored scale is **not** amplitude-compensated, so it moves travel distance hard.
8. **WindResponseScale.** Last-mile knob to balance one group against the
   others without re-tuning everything.

### Pass 2 — flutter and storms

1. Isolate the flutter layer to see *just* the buffeting:
   `DynamicWind.Flutter.DebugIsolate 1`.
2. Tune `FlutterFrequency` (per group) until shimmer reads at calm winds.
3. Ramp wind up. Tune the world `FlutterFrequencyScaleEnd` and
   `FlutterAmplitudeScaleEnd` until storm shimmer reads.
4. `DynamicWind.Flutter.DebugIsolate 2` to see sway alone — confirm it's
   not riding on top of unwanted flutter.
5. `DynamicWind.Flutter.DebugIsolate 0` to return to normal.

### Pass 3 — in context

1. Drop the asset in a scene with the actual wind feed.
2. Sanity-check at calm, normal, and gale conditions. Use
   `DynamicWind.OverrideAmplitude` to drive amplitude directly while
   debugging.
3. Place a `UDynamicWindForceComponent` near it and verify localized
   response. Strengths of `100–500 Pa` are typical for gameplay events; a
   `2000+ Pa` short-radius force reads as an explosion.

---

## 11. Mental model: how the two modes compose

Both modes integrate **second-order spring-mass-damper** dynamics on a bend
vector (an angular-axis vector — its magnitude is the bend angle in radians,
its direction is the rotation axis). Sway and flutter each have their own
independent state so one can't damp the other; only their sum is converted to
a rotation at output.

```
             Torque (drag + force volumes + push capsules)
                          │
                          ▼
              ┌─── Sway (Mode L) ───────┐
              │  underdamped spring,    │
              │  damping from           │
              │  SettlingTime,          │
              │  driven by drag torque  │
              └────────┬────────────────┘
                       │ sway bend
                       ▼
                                          +
                                          │
              ┌─── Flutter (Mode H) ────┐  │
              │  critically-damped      │  │
              │  spring, frequency      │  │
              │  ramps with wind speed, │  │
              │  driven by              │  │
              │  vortex-shedding lift   │  │
              └────────┬────────────────┘
                       │ flutter bend
                       ▼
                    bend rotation = axis-angle(sway + flutter)
                       │
                       ▼
        local rotation = bend rotation              (force mode)
        local rotation = bend rotation × cardinal   (parametric mode)
```

The **flutter is always on** even at low wind, because the shedding bank
samples a low-frequency phase even when amplitude is small. That's by
design — it's what keeps grass and leaves "alive" when nothing else is
happening. The wind ramp scales its intensity and frequency upward as wind
picks up.

---

## 12. Debugging tools

### 12.1 The Wind Mass Viewer panel — start here

The **Wind Mass Viewer** is a docked panel in the skeletal mesh editor, and it is the only
place that shows you the *resolved* physics values — what the simulation will actually use after defaults,
scales, the length ramp and every clamp have been applied.

Open it from the skeletal mesh editor's **Window** menu → **Wind Mass Viewer**. Opening it
activates the viewport gizmo mode automatically; closing it deactivates it.

#### Panel layout, top to bottom

| Control | What it does |
|---|---|
| **Field combo** (`Self (Per-Bone)` / `Subtree (Aggregated)`) | `Self` shows the bone's own mass, area and centroids — the numbers you can check against the mesh geometry. `Subtree` shows the bone plus every descendant hanging off it, which is what the solver actually integrates. **`Subtree` is the one that matches the simulation**; `Self` is the one for verifying the bake measured a joint correctly. |
| **Graph mode combo** | What the curve graph plots against chain length. Three modes — see below. |
| **Curve graph** | Plots the selected quantity against chain length, 0–30 m. |
| **Heat field combo** | What the heat overlay colours by. Five fields — see below. Greyed out unless the overlay is on. |
| **Heat Map Overlay** checkbox | Colours every bone segment in the viewport by the selected heat field. |
| **Heat scale** spin box | The value mapped to red. Each field remembers its own ceiling. |
| **Show Center of Mass** | Sphere at the centre of mass whose **volume is the bone's own volume**, from the bake density. True scale — it is that much wood, balled up. |
| **Show Center of Pressure** | Sphere at the point wind levers against. Magnitude-mapped, so its size is only meaningful relative to other CoP spheres. |
| **Show Cross-Section Ring** / **Drag Area Disc** | Measured cross-section, and a disc whose *area* equals the drag area. Both at true scale. |
| **Show All Bones** | Draw gizmos for every bone rather than just the selection. Non-selected bones dim while something is selected. |
| **Gizmo Scale** | Multiplier on the **centre-of-pressure sphere only**. Every other gizmo is drawn at true world scale and ignores it. |
| **Copy Bone Data** | Selected bone's baked values to the clipboard as TSV. |

#### The readout rows

With a bone selected the panel lists its baked values (mass, drag area, rod inertia,
length, CoM/CoP offsets, and the subtree equivalents), plus three **resolved** rows that
do not exist anywhere in the bake:

- **Frequency (base → tip)** — resolved Hz at both ends of this bone's chain, after scale
  and ramp. This is the number to watch when dragging `Base/TipFrequencyScale`.
- **Settling (base → tip)** — resolved seconds, after the ramp's settling coupling.
- **Amplitude Gain** — the `CurvatureGain` the stiffness compensation is applying.

#### The three graph modes

| Mode | Plots | Read it for |
|---|---|---|
| **Frequency vs Length** | Resolved Hz | The shape of the length ramp. The flat regions at each end are the multiplier clamp saturating (see 7.3) — this is the fastest way to see whether your assets sit inside the active band or pinned outside it. |
| **Settling Time vs Length** | Resolved seconds | Whether `MaxSettlingTime` is binding. A flat top means trunks are pinned against the 6 s cap. |
| **Bounces vs Length** | `f × SettlingTime` | Oscillations before decay. **A flat line means bounce count is size-invariant**; a slope means it is not. With `SettlingTimeRampExponent` at `1.0` this should be flat, so any slope tells you the exponent or the settling clamp is doing something. |

The graph draws **two curves** — blue for the chain base, yellow for the chain tip — so
the Base&rarr;Tip taper is visible alongside the length ramp. A **magenta vertical rule**
marks the selected bone's own chain length, showing where that bone sits on the curve.

The axis label names the group type (`trunk:` or `branch:`), which matters because the two
resolve from entirely different CVar sets and only trunks get the knee. **With no bone
selected the graph still draws**, using the branch defaults with unit scales, labelled
`(defaults)`.

The graph redraws when any console variable changes, so you can keep it open and type
`DynamicWind.Branch.LengthFrequencyMax 12` in the console to watch the clamp band widen
live.

#### The heat map

Ticking **Heat Map Overlay** colours each bone segment blue → cyan → green → yellow → red
by the selected heat field. Five fields are available:

| Heat field | Default ceiling | Shows |
|---|---|---|
| **Frequency (Hz)** | `10` | Resolved sway rate per bone. |
| **Settling Time** | `6` | Resolved settle per bone. |
| **Bounces** | `12` | Oscillations before decay. |
| **Mass (kg)** | `2.0` | **Where the mass actually is.** Straight from the bake, so it needs no ramp and no force. |
| **Drag Area (m2)** | `0.5` | Where the sail area is. Read against Mass to spot bones carrying a lot of area for very little weight. |

The three ramp fields are evaluated with each bone's *own* taper ratio — height ratio for
trunks, chain position for branches — so the colours are real per-bone values rather than
an approximation. **Mass and Drag Area come straight from the bake** and follow the
**Self / Subtree** combo: `Self` is that bone's own geometry (what you want for "how much
mass is in this bone"), `Subtree` accumulates everything hanging below it, so a trunk root
lights up with the whole tree.

The scale is **absolute**, set by the spin box, and each field remembers its own ceiling.
Absolute rather than fitted means a colour means the same value in every asset, so two
trees can be compared. The cost is that a uniform skeleton renders entirely blue — if that
happens, lower the ceiling until the range spreads. Mass especially: twigs weigh grams, so
the `2.0 kg` default will read blue across a whole canopy until you drop it.

Use the heat map to find *outliers* — the one chain running far faster, or carrying far
more sail than its neighbours — and the graph to understand *why* the ramp puts it there.

The panel needs **no promotion and no force** — it reads the baked data directly, which is
what makes it the first tool to reach for. The in-world views below all require a promoted
instance.

### 12.2 In-world debug views (`DynamicWind.Debug.*`)

In-world visualizations, all off by default. The bone viewer in particular answers the
question that decides which knob to reach for: *is this bone against its clamp or not?*

| Tool | Reach for it when |
|---|---|
| **Wind Mass Viewer** tab (12.1) | You want the **resolved** frequency / settling / amplitude values, or the shape of the length ramp. Needs no force. **Start here.** |
| `DynamicWind.Debug.Arrow.Enable 1` | You need to know whether force is *arriving* at all. |
| `DynamicWind.Debug.Ring.Enable 1` | You are debugging **promotion / demotion** — which instances own a track. |
| `DynamicWind.Debug.Bone.Enable 1` | You are debugging **motion**: clamping, and how energy is distributed across the asset. |
| `DynamicWind.Debug.Body.Enable 1` | You are debugging **the bake**: mass, drag, inertia, thickness. |
| `DynamicWind.Debug.Tracks 1` | You are debugging **budget**: is the track pool full, which assets are starved, what is memory doing. |
| `DynamicWind.Debug.VolumeArrow.Enable 1` | You are checking an **external velocity volume** — draws an arrow per texel so you can confirm the field is oriented and scaled as you expect. `VolumeArrow.Stride` thins them on dense volumes. |

#### 12.2.1 You must promote an instance first

**The bone and body views only draw instances that own a per-instance track slot.**
They build their list from live track slots, so anything still animating from the
shared cardinal pool is invisible to them no matter how the CVars are set. This is the
single most common reason "the debug view does nothing."

To promote something, put a force on it — drop a `UDynamicWindForceComponent` (or a
push capsule) near the foliage. That is what moves an instance from the cardinal pool
to its own track (see section 9). The ring view is the fastest confirmation: if there
is no ring, there is no track, and bone/body will stay empty.

`DynamicWind.Debug.Bone.InstanceCount` (default `16`) caps how many promoted instances
get drawn, for **both** the bone and body views. On a dense scatter, drop it to `1`–`2`
so you are looking at one plant instead of a thicket of overlapping gizmos.

#### 12.2.2 Ring view — promotion lifecycle

One ring at the base of every live track, coloured by lifecycle state:

| Colour | State |
|---|---|
| **Green** | Driven — force-touched within `Ring.ActiveSeconds` (default `0.05`) |
| **Yellow** | Coasting — still owns the track, inside the `DemoteGracePeriod` window |
| **Red** | Fading — blending back toward the cardinal animation |

This is the view for "why did this instance stop reacting", for watching
`MaxActiveInstances` starve a dense scatter, and for confirming a force volume actually
covers what you think it does. Knobs: `Ring.Radius`, `Ring.Segments`,
`Ring.ActiveSeconds`.

#### 12.2.3 Bone view — clamping and energy distribution

Per-bone oscillator state on the promoted instances: a **cyan** sway vector along each
bone's lean, and an **orange** flutter amplitude disc at its tip. Either turns **red**
when that mode is at or past its bend limit.

Read it two ways. *Locally*, red answers which knob to reach for. *Globally*, the
relative vector lengths across the asset show where the energy actually is — a trunk
with long vectors and dead tips is a different problem from lively tips on a rigid
trunk, and the picture tells you which taper is wrong before you touch a number.

Knobs: `Bone.SwayScale` / `Bone.FlutterScale` (cm per radian — raise to see small
motion), `Bone.Threshold` (hide bones below this bend), `Bone.ClampThreshold`
(fraction of the limit that counts as clamped, default `0.98`).

**Reading the red:** red means that mode is pinned at its bend limit, so *input*
knobs (`WindResponseScale`, drag coefficients, wind speed) will do nothing to it —
only raising `MaxBend` will. If nothing is red and foliage still won't move, the
opposite applies: it is stiffness-limited, and the length ramp or a frequency scale is
the knob.

#### 12.2.4 Body view — what the bake produced

Draws the *physical properties* the solver is working from, at true world scale, so you
can compare them against the mesh silhouette. All sub-gizmos require
`Body.Enable 1`; `SectionRing` is the only one on by default.

| Sub-mode | Colour | Shows |
|---|---|---|
| `Body.SectionRing` | hot yellow | Structural cross-section radius at each joint, from base-mesh volume. Compare against the trunk/branch silhouette — a ring far off the geometry means the bake misread that cluster. |
| `Body.AreaRing` | spring green | A disc whose **area** equals the bone's drag area. The gap against the section ring is how much sail it carries per unit wood. |
| `Body.MassRing` | amber | A sphere whose **volume is the bone's own volume**, from the bake density — that much wood, balled up. Position shows where the weight sits. Exact for woody bones; leaf mass comes from an areal density, so leafy bones read small for the mass they carry. |
| `Body.FrequencyHeat` | ramp | Colours each bone by its resolved sway frequency between `FrequencyHeatMin` / `Max` (default `0.5`–`6` Hz). Not a measurement — it has its own scale and floor so it stays legible. |

`DynamicWind.Debug.Body.UseAggregate` switches what those describe: `0` (default) is the
bone's **own** geometry, which is what you can check against the mesh; `1` is the whole
outboard **subtree**, which is what the solver actually integrates. Flip to `1` when the
question is "why does this bone bend like that", stay at `0` when it is "did the bake
measure this joint correctly". Section radius is always per-joint either way.

Each sub-gizmo has a `*Scale` multiplier, and `Body.MinRadius` (default `0.5` cm) keeps
sub-millimetre tips visible.

#### 12.2.5 Arrow view — the force field

The wind force vector field on a configurable grid: the actual forces reaching foliage,
including force components and push capsules. Knobs: `Arrow.CellSize`, `Arrow.Scale`,
`Arrow.MaxForce`. Needs no promotion — it draws the field, not the instances.

#### 12.2.6 Track pool HUD - budget and memory

An on-screen readout rather than an in-world gizmo, and the one view here that needs
**no promotion and no force**: it reports the pool itself, so it works the moment you
enable it.

```
DynamicWind.Debug.Tracks 1     pool occupancy + bone-state map
DynamicWind.Debug.Tracks 2     the above plus the per-asset table
```

The first line and bar are slot occupancy - committed tracks against pool capacity.
When `unmet` is non-zero, instances asked for a track this frame and did not get one,
so they fell back to the shared cardinal animation and **will look dead no matter what
you tune on the asset**. That makes this the view that explains a whole class of "the
wind stopped working" reports, where the Ring view can only show one instance at a time.

The second bar is the bone-state buffer drawn as an **address-space map**: every
allocation at its real offset, **blue** for cardinal regions and **green** for
per-instance chunks, with dark gaps being genuinely free space. Because the offsets are
real, a cardinal region pinned near the top of the buffer draws at the right-hand end
and its free space shows as an interior hole - which is the difference between
fragmentation and ordinary headroom.

Below it, `N allocations / N free runs / largest <size>` is the fragmentation reading,
and it turns amber when free space is split across more than one run. **`largest` is
the number that matters**: once the biggest single run is smaller than what an asset
needs, the buffer grows and the watermark ratchets up even while the total free figure
still looks comfortable.

Tier 2 adds a row per asset - `Committed`, `Min`, `Peak`, `Unmet` and `Bone Mem`.
`Peak` shows `-` rather than `0` until the first GPU readback of that asset's
generation lands, which is a different state from idle. Cardinal cost is charged **per
asset** (8 directionality slices x bone count) and does not vary with instance count,
so a library of many assets at low density can spend most of the buffer on cardinal
regions for foliage it is barely instancing - visible here as a mostly blue map.

Knobs: `Tracks.MaxRows` (default `10`; overflow is summarised, not dropped, so the
totals always reconcile) and `Tracks.SortBy` (`0` unmet descending - worst first, `1`
committed, `2` name).

The HUD also registers a `DynamicWindTracks` show flag under **Show > Developer**,
defaulted on, so the CVar stays the single switch; the flag is a per-viewport override.

### 12.3 Symptom table

| Symptom | Try |
|---|---|
| Asset stuck in bind pose | The bake has not produced usable data. Open the Wind Mass Viewer (12.1) and check the selected bone's mass, drag area and inertia are non-zero. If they are zero, the bake hasn't finished or the mesh has no source `FMeshDescription`. |
| Asset stuck in bind pose, was working | Bake invalidated — check that `DynamicWind.Mode` is `1`, asset's `bIsEnabled` is true, and FeatureLevel is SM6. |
| Flutter is buzzing/aliased | Per-group `FlutterFrequency` is too high. Lower it, or reduce `FlutterFrequencyScaleEnd` on the wind ramp (Tier 1). |
| Sway dies too fast / never settles | Adjust `Base/TipSettlingTimeScale` — a multiplier on the resolved settle, so low = damped, high = ringy. If the problem is size-dependent rather than asset-wide, change `DynamicWind.SettlingTimeRampExponent` instead. |
| Whole tree pulses uniformly | Branches and trunk share a sim group, or `TipFalloffPower` is so low that every bone hits Tip values immediately. |
| Force volume has no effect | Sphere radius too small (it's cm — `100` is one meter), `Strength` too low (try `200+` for a noticeable push on dense foliage), or per-instance limit hit — check `STAT_DynamicWind` for `Active Forces` and `Per-Slot Forces`. |
| Wind intensity ramps up too slowly with wind speed | Bump `FlutterAmplitudeScaleEnd` above `FlutterAmplitudeScaleStart` (Tier 1). Verify `FlutterWindRampEnd` matches your project's storm wind speed. |
| Want to A/B without re-saving | Use `DynamicWind.OverrideSpeed`/`OverrideAmplitude` and the `DynamicWind.Default.*` CVars. They invalidate render state on change and reapply. |
| Branch won't bend further no matter what | It is clamped. Confirm with `DynamicWind.Debug.Bone.Enable 1` (red = pinned). Raise `MaxBend` — the authored value is a **total budget for the whole branch in radians**, so `1.57` is 90° end to end. Input-side knobs cannot move a clamped bone. |
| Trunk barely bends under wind | Trunks are usually nowhere near their clamp, so `MaxBend` is inert. Raise `DynamicWind.Trunk.StiffnessCompensation` toward `1.0` so the ramp stops stiffening them, or lower `DynamicWind.Default.Trunk.LengthFrequencyVariation`. |
| Short branches look rubbery / noodle | `LengthFrequencyVariation` too low — shorter branches should sway faster (3.3, 7.3). Raise toward `1.0`, and keep `DynamicWind.Branch.StiffnessCompensation` low enough to let the resulting stiffening through. |
| Foliage differs after a re-bake | The bake format or analyzer changed and the DDC key was bumped. In the Wind Mass Viewer (12.1), compare the CoM and CoP offsets on affected bones: identical offsets mean the bake fell back to the area centroid for open or degenerate geometry. |

### Stat group

`stat DynamicWind` shows:
- Active Forces / Active Push Capsules — what's registered
- Registered Assets / Active Batches — bake/registration health
- Visible Instances / Alive Slots — per-instance budget pressure
- Per-Slot Forces / Per-Slot Capsules — how many bones are getting
  per-instance forcing this frame (high = expensive)
- Bone State / Bone Data / Leaf Path buffer memory

---

## 13. Things that look like tuning knobs but aren't

- **`Influence` / `bUseDualInfluence` / `MinInfluence` / `MaxInfluence` / `ShiftTop`**
  are read only by the parametric path (`EvaluateCardinalBoneRotation`) and have
  **no effect in simulation mode**. The **global intensity knob is `WindAmplitude`**
  (Tier 2); the **per-asset intensity knob is `WindResponseScale`** (Tier 3).
- **`DynamicWind.PreferAsyncCompute`** is a perf knob, not a tuning knob.
  Safe to enable on platforms that report `GSupportsEfficientAsyncCompute`.
- **`DynamicWind.Cull.UseDeformingHint`** skips simulation for Nanite
  instances no view is animating — perf, not look.
- **Push capsule `Strength`** is direct force, not pressure. Don't compare
  numerically to force-component `Strength` (which is pressure in Pa).

---

## 14. Glossary

- **Sway (Mode L)** — slow, low-frequency body motion. One spring-mass-damper
  per bone, driven by aerodynamic drag torque. Underdamped — the bone
  oscillates around its equilibrium.
- **Flutter (Mode H)** — high-frequency shimmer/buffet. Critically-damped
  spring-mass-damper driven by vortex-shedding lift (the lateral force a
  bluff body generates as wind sheds vortices off its sides). Always on.
- **Stylized/cardinal rotation** — the legacy art-driven base rotation used by
  `DynamicWind.Mode 0`, evaluated statelessly (no spring-mass integrator).
  Force mode (`DynamicWind.Mode 1`) selects the force-mode base rotation plus
  the integrator and is the default.
- **Cardinal animation** — a *batching optimization*, not a mode. Foliage
  instances not currently affected or promoted by per-instance forces share a
  small pool of pre-computed simulation tracks (the "cardinal slice"). The
  moment an instance is touched by a force volume / push capsule it's
  promoted to its own per-slot integrator track. Independent of whether the
  project is running force mode or stylized mode.
- **Per-instance track** — a slot in the GPU pool that runs the full
  integrator for one visible instance under active force. Limited (default
  256/mesh). Beyond the cap, instances fall back to the shared cardinal pool.
- **Trunk bone** — bone in a group with `bIsTrunkGroup = true`. Uses full
  outboard-subtree mass/drag/inertia and subtree CoP in the active provider path.
  Trunk taper is by world-Z height.
- **Branch bone** — everything else. Also uses full outboard-subtree mass/drag/
  inertia and subtree CoP in the active provider path. Taper is by chain ratio
  (`IndexInBoneChain / (NumBones - 1)`).
- **Center of Pressure (CoP)** — area-weighted centroid; lever arm origin for
  wind forces. Drag and shedding torques are taken about the parent joint
  using the CoP, so they feel like they act on the right physical point.
- **Length ramp** — grades sway frequency by the arc length of the bone chain
  through that bone, measured within its own simulation group
  (`LengthFrequencyVariation`), then couples settling time
  (`SettlingTimeRampExponent`) and resting amplitude
  (`StiffnessCompensation`) to that grading. The primary project-level
  tuning surface. Active whenever the exponent is non-zero.
- **Frequency / settling scale** — the per-group authored values
  (`Base/TipFrequencyScale`, `Base/TipSettlingTimeScale`) are **multipliers on the
  project defaults**, not absolute Hz or seconds. `1.0` means "use the model".

---

## 15. Where to dig further

- `Engine/Plugins/Experimental/DynamicWind/Source/DynamicWind/Public/DynamicWindSkeletalData.h`
  — every tunable simulation-group field, with tooltips.
- `Engine/Plugins/Experimental/DynamicWind/Source/DynamicWind/Public/DynamicWindParameters.h`
  — every world-level parameter.
- `Engine/Plugins/Experimental/DynamicWind/Source/DynamicWind/Public/DynamicWindForceComponent.h`
  — the force-component contract and clamps.
- `Engine/Plugins/Experimental/DynamicWind/Shaders/DynamicWindEval.usf`
  — the integrator and torque accumulator (the actual physics).
- `Engine/Plugins/Experimental/DynamicWind/Source/DynamicWind/Private/DynamicWindMeshAnalyzer.cpp`
  — how mass / drag area / inertia are baked from the mesh.
- `Engine/Plugins/Experimental/DynamicWind/Source/DynamicWind/Private/DynamicWindProvider.cpp`
  — how per-bone spring stiffness, damping coefficient, and inverse inertia
  are derived from the resolved frequency and settling time, and where the length
  ramp, its settling coupling and the stiffness compensation are applied
  (`DynamicWindResolveBonePhysics`).
