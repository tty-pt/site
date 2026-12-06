# NeverDark Realistic Procedural Mobs & Characters (`REALISM_MOB.md`)

> **Status:** `COMPLETED` (all 5 Pillars A–E landed in `nd-mob` v1.1.0, `nd-mob-gl` v0.1.0, and `mods/nd/seven/nd_seven_scene_build.c`; canonical reference: `docs/neverdark/CREATURES.md`)
> **Updated:** `2026-12-06` · **Scope:** `external/nd-mob/**`, `external/nd-mob-gl/**`, `mods/nd/seven/**` · **Owner of:** Realistic pure-C procedural anatomy, fur/skin/armor shading, and grounded locomotion

**Goal:** Close the visual gap between NeverDark's photorealistic terrain/sky/water
and its 3D characters & fauna—achieving grounded, realistic anatomy, fur/wool,
skin, weathered armor, and terrain-locked motion **100% reproducibly in pure C**
(zero Python, zero external 3D artist dependencies, dual-compiled for native
OpenGL and WebGL2 WASM).

---

## 0. Hard Engineering Constraints (Verified Against Codebase)

1. **Pure-C Reproducibility Only:** All geometry, morphs, atlases, shaders, and
   verification run deterministically in C11 / GLSL ES 3.00. No Python, Blender,
   or external asset-pipeline scripts.
2. **WebGL2 / `liblamina` Parity:** `external/liblamina/include/ttypt/webgl.h`
   does not expose `GL_SAMPLE_ALPHA_TO_COVERAGE` (`0x809E`), and users can set
   MSAA to `0x` in Settings (`nd_seven_ground.c`). Soft hair/fur/feather edges
   must work identically at `0x`, `2x`, and `4x` MSAA via standard GLSL ES 3.00
   (`fwidth()` coverage + opaque core / translucent fringe passes).
3. **Texture Unit & Vertex Attribute Budget:**
   - WebGL2 guaranteed 16 vertex attribs (currently 10 used: `0..10` minus gap).
   - WebGL2 guaranteed 16 FS texture units: Seven uses `0, 3..6, 8..12`;
     `nd-mob-gl` uses `13` (`uAtlasTex`), `14` (`uBoneTex`), `15` (`uNormTex`).
     Any new shared LUT (e.g., Pre-Integrated Skin SSS) packs into a dedicated
     row/region of `uAtlasTex`/`uNormTex` or evaluates analytically with zero
     extra texture unit bindings.
4. **64-Byte Cache-Line Alignment:** `nd_mob_gl_vert_t` and `nd_mob_gl_inst_t`
   remain 64 bytes exact (`_Static_assert`).

---

## 1. Why Current Mobs Still Look Unconvincing (Root Causes)

1. **Generic Loft Silhouettes:** Even with Catmull-Clark subdivision (`mob_subdiv.h`),
   cylindrical/elliptical rings lack real musculoskeletal landmarks (clavicles,
   scapulae, ribcage/serratus, muscle bellies, patella, ankle malleoli, horse
   withers/stifle/hock tendons, avian keel/coverts).
2. **Smooth-Surface Fur & Wool:** A sheep or furry animal rendered as a solid
   opaque shell always reads like molded plastic. Real wool and fur need
   volumetric silhouette depth (strands catching grazing sunlight).
3. **Flat Skin & Specular Plasticity:** Single-term exponential SSS + unoccluded
   GGX specular makes eyelids, nostrils, ear hollows, and folds look waxy/oily,
   and `glGenerateMipmap()` box-averaging erodes fine hair/feather alpha cutouts
   past 10–15 m.
4. **Floating / Clipping Feet on Terrain:** Current grounding probes only a single
   center `(x, y)` elevation and pitch/roll. On hills, rocks, and stairs, one
   foot floats in midair while the opposite foot buries past the ankle/hoof.
5. **Robotic Phase-Driven Stride:** `gait_phase` advances from velocity without
   world-space foot-plant pinning or center-of-mass momentum transfer.

---

## 2. Architecture: Five Pure-C Realism Pillars

### Pillar A — Volumetric Shell-Based Fur, Wool & Plumage (`nd-mob-gl`)
Transforms sheep, lambs, furred animals, and feathered breasts from hard plastic
shells into soft, backlit volumetric coats with zero extra CPU vertices.

- **Data Model:**
  - Base bind mesh adds `MOB_SURF_FUR_SHELL` (`1 << 3`) to `surf_flags` on furry/woolly
    triangles (`mId == MOB_MAT_WOOL` on ungulates/carnivores/avian breast).
  - Compact secondary index sub-range per species (`fur_first_idx`, `fur_idx_count`,
    `fur_height_m`) extracted automatically in `libnd-mob-gl.c` from `MOB_SURF_FUR_SHELL`
    triangles — zero changes to `external/nd-mob` vertex/instance ABI.
- **GPU Multi-Shell Pass (`nd_mob_gl_draw_color`):**
  - Renders `N = 10` concentric shell instances (`uShellFrac = 0.1 .. 1.0`,
    `uShellHeight = coat_density * base_fur_m`) after the opaque skin/armor pass
    using a lightweight `s_mob_fur_vs` / `s_mob_fur_fs` program (async-compiled
    with `GL_COMPLETION_STATUS_KHR` polling for Firefox compatibility).
  - Vertex shader displaces along skinned normal `N` + gravity droop (`-Z`) +
    motion lag, attenuated near bare faces/hooves via `aux0`.
  - Fragment shader evaluates 3D curled tuft / strand field in bind space:
    - Tapered strand threshold (`strand_density > mix(0.18, 0.88, uShellFrac)`).
    - Root-to-tip self-shadowing (`ao *= mix(0.32, 1.05, uShellFrac)`).
    - Marschner/Kajiya-Kay backlit transmissive rim scatter at `uShellFrac > 0.5`.
  - **LOD:** `N = 10` shells within `12 m`, `N = 5` at `12..25 m`, `0` shells
    beyond `25 m` (falls back smoothly to the base opaque wool/fur coat).

### Pillar B — Musculoskeletal Anatomy & Dermal Sculpting (`mob_anatomy.h` + `mob_head3d.h` v3)
Replaces smooth geometric cross-sections with **anatomical landmark sculpting**
evaluated deterministically in pure C across all 5 ontogeny stages (Baby → Elder).

- **Biped Musculoskeletal Sculpting (`mob_anatomy.h`):**
  - **Torso:** Anatomical cross-section harmonic shaping (clavicular notch,
    sternum groove, pectoralis shelf, rib-arch taper, rectus/oblique planes,
    deep dorsal spinal furrow + erector spinae ridges + scapular prominence,
    iliac crest & gluteal fold).
  - **Limbs & Hands:** Asymmetric anatomical profiles — deltoid teardrop cap,
    biceps/triceps split, brachioradialis forearm flare, ulnar/radial wrist
    bony landmarks, articulated 5-digit hands with metacarpal arch, proximal/distal
    knuckle ridges & nail beds; sartorius/quadriceps vastus flare, patella knee
    cap, popliteal hollow, asymmetric gastrocnemius calf belly, Achilles tendon
    pinch, medial/lateral ankle malleoli.
  - **Baby → Elder Allometry:** Babies suppress muscle harmonic amplitude (`0.08x`)
    and boost subcutaneous fat padding (`1.35x` round cheeks/belly/wrists); adults
    express full dimorphic musculature/skeleton; elders attenuate muscle mass
    (`0.62x`), sharpen bony landmarks (clavicles, knuckles, zygoma, tendons),
    and deepen sub-orbital/cheek hollows.
- **Face Micro-Sculpting (`mob_head3d.h` v3):**
  - True orbital cavity + upper/lower tarsal lid thickness + medial caruncle +
    corneal refraction concavity (eliminates flat-masked eyes).
  - Defined nasal bridge ridge, lateral nasal wall planes, alar wing crease,
    recessed nostril cavities, philtrum dimple, Cupid's bow lip volume,
    mentolabial sulcus, gonial jaw corner, and contoured auricular helix/antihelix.
  - Progressive aging morphs: baby buccal fat pads & round chin → adult facial
    planes → elder brow droop, deeper nasolabial/marionette folds, thinner lips,
    and sharper orbital rims.
- **Animal Anatomical Sculpting (`mob_mesh3d.h`):**
  - **Ungulates:** Scapular ridge, prominent horse/cow withers, brisket keel,
    ribcage taper, visible hock/stifle tendon grooves, pastern narrowing,
    coronet band, and beveled cleft (sheep/cow) vs. solid (horse) hooves.
  - **Avian:** Prominent pectoral keel, layered scapular/median/greater covert
    terraces, cere/nostril ridge on hooked vs. conical beaks, scaled tarsus & toes.
  - **Piscine:** Creased gill operculum edge, recessed mouth/jaw line, raised
    lateral line ridge, and fin-ray corrugated translucent membranes.
  - **Carnivore (`CREATURE_ARCH_QUAD_CARNIVORE`):** Add full wolf/fox/bear/cat
    skeleton + digitigrade paw-pad anatomy + canine muzzle/fang/ruff geometry so
    all declared archetypes in `mob_dna.h` are real.

### Pillar C — Physically Based Skin, Eyes, Steel & Antialiased Hair (`mob_atlas.h` v3 + `mob_gl_shaders.h` v3)
Elevates surface physics from generic procedural FBM to physically grounded shading.

1. **Pre-Integrated Skin SSS (Curvature-Aware Terminator):**
   - Pure-C pre-integrated skin SSS curve (Penner & Borshukov wrap + red/amber/blue
     channel separation driven by surface curvature `length(fwidth(N_geom)) / max(length(fwidth(vPosePos)), 1e-4)`) — tints shadow terminators warm
     hemoglobin-red at thin/curved areas (ears, nose, cheeks, knuckles) while
     keeping broad planes neutral.
2. **Cavity-Driven Specular Occlusion & Dual-Lobe Skin Specular:**
   - Compute `specOcc = clamp(pow(ndotv + ao, exp2(-16.0 * rough - 1.0)) - 1.0 + ao, 0.0, 1.0)`
     so deep eye sockets, nostrils, ear interiors, lip corners, and cloth creases
     never catch oily plastic highlights.
   - Skin uses dual-lobe GGX (broad dermal oil `r = 0.42` + crisp micro-pore `r = 0.18`
     at 18% weight) for natural skin sheen without looking wet.
3. **Parallax Corneal Refraction & Wet Tear-Line (`MOB_TILE_EYE`):**
   - Parallax-offset iris UV inward along refracted view vector `refract(-V, N, 1/1.33)`
     by `0.06` iris radii so the iris recedes naturally behind a glossy convex
     cornea — adding real depth when orbiting the Portrait camera.
4. **Alpha-Preserving Mipmaps + Antialiased Dual-Pass Hair/Feathers:**
   - Replace `glGenerateMipmap()` with custom pure-C **alpha-coverage-preserving
     mip chain** (`glTexImage2D` levels `0..11`), preventing thin hair locks and
     feather tips from vanishing past 10 m.
   - Replace hard `discard` edges on `MOB_SURF_CUTOUT` with:
     - **Pass 1 (Opaque Core):** `if (a < 0.72) discard;` writes depth cleanly.
     - **Pass 2 (Soft Fringe):** `depthMask(false)`, alpha-blended edge gradient
       (`smoothstep(0.18, 0.72, a)`) — completely eliminates jagged stairsteps at
       `0x`, `2x`, and `4x` MSAA.
5. **High-Detail Procedural Texture Upgrade (`mob_atlas.h` v3, 2048×2048):**
   - **Face & Skin:** Directional Langer's-line pore micro-normal field + anatomical
     capillary/melanin variation + age-modulated forehead/crow's-feet/nasolabial
     normal detail + subtle freckles/weathering.
   - **Garments & Armor:** Real herringbone/twill weave with warped thread crossings,
     leather grain + edge scuffing + waxed stitch indentations, forged steel
     hammered dimples + brushed directional grain + curvature/edge brightening +
     crevice grime/patina.

### Pillar D — Terrain-Locked 2-Bone Analytical Foot IK & Grounding (`mob_ik.h` + `nd_seven`)
Eliminates floating hooves and terrain clipping on slopes, boulders, and stairs.

- **Data Layout (`nd_mob_gl_actor_t`):**
  - Add 4 compact ground height deltas (meters relative to actor root `z`,
    zero-init = flat ground):
    ```c
    float foot_dz[4];   /* Biped/Avian: [L, R, 0, 0]; Quad: [FL, FR, BL, BR] */
    uint8_t ik_active;  /* 1 when ground probes valid & actor grounded */
    ```
  - Populated in `mods/nd/seven/nd_seven.c` from `nd_seven_lamb_elevation_f`
    at each foot's world `(x, y)` (for the local player and nearest 16 actors;
    costs only 2–4 field probes per nearby actor).
- **Analytical 2-Bone Law-of-Cosines Solver (`mob_ik.h`):**
  - Adjusts pelvis root `root_dz = min(foot_dz) - crouch_comp` so the lowest-ground
    foot stays planted without over-extending the uphill leg.
  - Solves exact knee/ankle (biped) or shoulder/knee/hock (quadruped) flexion angles
    in the limb sagittal plane so each foot target hits `foot_dz[k]` cleanly,
    aligned to local terrain normal `(gx, gy)` during stance phase and smoothly
    blended out (`(1 - swing_lift)`) during stride swing.
  - Emits exact grounded contact shadow ellipses under each planted foot/hoof.

### Pillar E — Weight-Transferred Locomotion & Micro-Life (`mob_anim.h` v3)
- **World-Space Foot-Plant Phase Lock:** Derive stride frequency dynamically from
  actual ground displacement / leg length so boots and hooves never skate on ground
  during walk, trot, sprint, or turns.
- **Weight & Momentum:** Real lateral hip sway over the stance foot (`pelvis_tx`),
  shoulder counter-drop, inertia lean on sudden starts/stops (`accel_fwd`, `accel_lat`),
  and foot-roll heel-strike → flat-plant → toe-off.
- **Subtle Living Micro-Motion:** Respiratory nostril/chest expansion, saccadic eye
  darts toward movement/target, natural eyelid blinks with upper-lid lag, and
  wind-coupled hair/cloak/mane flutter.

---

## 3. Implementation Sequence (Abstraction-First TDD)

Each step ships with standalone pure-C C11 unit tests (`-Wall -Wextra -Wpedantic -Werror`)
and GLSL ES 3.00 `glslangValidator` verification before moving to the next:

```text
Phase R1 — Antialiased Cutouts, Custom Mips, Specular Occlusion & Eye Parallax
  - Custom coverage-preserving mip generator in mob_atlas.h + libnd-mob-gl.c
  - Curvature-aware pre-integrated skin SSS + specular occlusion + dual-pass
    hair/feather alpha softening + corneal iris refraction parallax in mob_gl_shaders.h
  -> verify: test_mob_atlas (mip coverage invariance), run-test-nd-mob-gl.sh
             (glslangValidator + dual-pass coverage), mods/nd + apps/nd-native

Phase R2 — Volumetric Shell Fur, Wool & Plumage (Instant Realism Jump on Lamb/Sheep)
  - MOB_SURF_FUR_SHELL tagging + automatic fur sub-index extraction in libnd-mob-gl.c
  - s_mob_fur_vs / s_mob_fur_fs 10-shell pass with distance LOD (0..12..25m)
  -> verify: run-test-nd-mob-gl.sh (fur buffer + Firefox async shaderWorker poll +
             glslangValidator), live check on Lamb & Owl/Parrot

Phase R3 — Musculoskeletal Anatomy & Head Micro-Sculpting (mob_anatomy.h + mob_head3d.h v3)
  - Pure-C anatomical harmonic muscle/bone displacement + 5-digit articulated hands
  - Upgraded orbital cavity/tarsal lids/nasal alae/ear helix & Langer skin detail
  - Complete CREATURE_ARCH_QUAD_CARNIVORE (wolf/fox/bear/cat) + animal anatomy upgrades
  -> verify: test_mob_head3d, test_mob_mesh3d (watertightness, all 5 age stages,
             carnivore + all existing species), <14k verts & <3ms build budget

Phase R4 — Terrain-Locked 2-Bone Analytical Foot IK & Weight-Transferred Gait (mob_ik.h)
  - mob_ik.h pure-C 2-bone analytical IK solver + pelvis drop + foot normal tilt
  - Seven foot_dz[4] elevation probes for player + nearest 16 actors
  - Heel-strike/toe-off ankle roll & COM lateral weight transfer in mob_anim.h
  -> verify: test_mob_ik.c (0.0mm foot-target error across +-35 deg slopes),
             test_mob_anim_live.c, run-test-seven-render.sh, live hillside walk check

Phase R5 — Full Cross-Stack Integration, Portrait Inspection & Live Visual Verification
  - Ensure all showcase presets + carnivores/fish/birds showcase new anatomy,
    fur shells, eye parallax, and foot IK cleanly in Portrait & gameplay views
  - Run full Tier 0 + headless Firefox-mode WebGL2 visual screenshot inspection
```
