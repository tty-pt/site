# NeverDark Pure-C Procedural Creatures — Next-Gen Architecture Plan

> **Status:** `COMPLETED` (all 5 phases + V2 landed in `nd-mob` v1.1.0, `nd-mob-gl` v0.1.0, and `mods/nd/nd_{customizer_ui.cx,seven_customizer.c}`; canonical reference: `docs/neverdark/CREATURES.md`)
> **Updated:** `2026-12-06` · **Scope:** `external/nd-mob/**`, `external/nd-mob-gl/**` · **Owner of:** Next-gen procedural creature geometry, PBR atlas, hair cards, and customization plan

Pure-C procedural anatomy, UV-mapped procedural PBR textures, Catmull-Clark
subdivision bodies, alpha-cutout anisotropic hair/feather cards, living
secondary motion, held props, and live WoW-style character customization with
portrait inspection. Zero external 3D assets, zero AI generation, zero
site-specific JavaScript.

---

## 1. Core Data Layouts & Hardware Invariants

### 1.1 64-Byte Cache-Line GPU Vertex (`nd_mob_gl_vert_t`)
Expand `mob_vtx3d_t` and `nd_mob_gl_vert_t` from 48 B to **64 B exact**
(`_Static_assert(sizeof(nd_mob_gl_vert_t) == 64)`):
- Existing 48 B: `pos[3]`, `nrm[3]`, `col[4]` (`rgb` + `ao`), `uint8_t bone0, bone1, mat_id, part_flags`, `float bone_w`.
- Added 16 B (`location 9: vec4 a_uv_meta` — 10/16 WebGL2 guaranteed attributes):
  - `float uv[2]` — tile-local `(u, v)` in `[0..1]`.
  - `uint8_t uv_tile` — `0 = untextured/legacy`, `1..15 = 4x4` atlas tile index.
  - `uint8_t surf_flags` — bit 0: alpha-cutout card (`discard` when `alpha < 0.45`), bit 1: Kajiya-Kay anisotropic tangent along `V`, bit 2: eyelid blink zone.
  - `uint8_t aux0, aux1` — signed eyelid travel / card layer / spring hint.
  - `float uv_scale` — detail repeat scale / anisotropy gain.
- Fragment shader computes exact skinned cotangent frame `(T, B)` from `dFdx/dFdy(vPosePos, vUV)` with zero extra vertex tangent attributes.

### 1.2 WebGL2 Texture Unit Budget (≤ 16 units, zero collisions)
- `GL_TEXTURE13` (`ND_MOB_GL_ATLAS_TEX_UNIT`): 1024×1024 RGBA8 procedural albedo + alpha-cutout atlas (4×4 grid of 256×256 tiles with 4 px mip gutters).
- `GL_TEXTURE14` (`ND_MOB_GL_BONE_TEX_UNIT`): existing 100×256 RGBA32F actor LUT (32 bones + 4 palette RGBA slots).
- `GL_TEXTURE15` (`ND_MOB_GL_NORM_TEX_UNIT`): 1024×1024 RGBA8 procedural tangent-space normal `(RG)` + roughness `(B)` + cavity/metallic-wear `(A)` atlas.

### 1.3 Zero-ABI-Break Living State (`uBoneTex` + Free Bone Slots)
- `nd_mob_gl_inst_t` remains **64 B** (1 cache line).
- Palette texels `96..99` carry 4 free `.a` float32 channels per actor:
  - `pal[0].a` = `blink_t` (`0.0` open → `1.0` closed)
  - `pal[1].a` = `breath_t` (idle chest/nostril cycle)
  - `pal[2].a` = `eye_yaw_offset` (micro saccades / gaze)
  - `pal[3].a` = `actor_var_seed` (per-actor freckles/coat variation)
- Unused bones (`21..31` inside `MOB_MAX_BONES = 32`) drive secondary physics (`MOB_BIPED_CLOAK_MID`, `MOB_BIPED_CLOAK_HEM`, `MOB_BIPED_HAIR_BACK`, `MOB_BIPED_BEARD`, `MOB_UNGULATE_MANE`, `MOB_UNGULATE_TAIL_TIP`) using existing 2-bone LBS in both shadow and color passes.

### 1.4 Held Props & Zero-Leak Live Customizer Slot
- Use existing `uint8_t _pad[2]` in `creature_biped_genes_t` for `weapon_r` and `weapon_l` (zero struct size growth).
- Reserve 1 reusable **live-preview species slot** in `libnd-mob-gl.c` updated in-place via `glBufferSubData` so dragging customizer sliders smoothly never leaks mega-VBO geometry.

---

## 2. Sequenced 5-Phase Roadmap (Abstraction-First TDD)

### Phase 1 — Procedural UV Atlas & PBR Detail Pipeline (`mob_atlas.h` + `nd-mob-gl`)
- Create `external/nd-mob/include/nd/mob_atlas.h` generating 1024×1024 RGBA8 albedo/alpha + normal/roughness/cavity atlases across 10 anatomical tiles:
  1. Human face (lashes, lip tint/border, cheek/nose warmth, nostril AO, elder wrinkle normal map)
  2. Eye/iris (radial iris fibers, limbal ring, shaded sclera)
  3. Hair/beard/mane alpha-cutout tapered strand cards
  4. Bird feather/wing pinion alpha-cutout cards
  5. Cloth weave + embroidered hem trim
  6. Stitched leather + brass rivets/straps
  7. Hammered brushed metal + edge wear + chainmail rings
  8. Curly wool fleece tufts
  9. Horse/quadruped hair-flow coat + dapple/blaze variation
  10. Overlapping iridescent fish scales
- Emit anatomical UVs on `mob_head3d.h` and `mob_mesh3d.h`.
- Bind `GL_TEXTURE13`/`GL_TEXTURE15` in `libnd-mob-gl.c` and integrate atlas + tangent-space normal sampling into `mob_gl_shaders.h` (preserving `GL_COMPLETION_STATUS_KHR` async linking).
- **Verify (Tier 0):** `tests/unit/test_mob_atlas.c`, `test_mob_head3d.c`, `test_mob_mesh3d.c`, `tests/unit/run-test-nd-mob-gl.sh` (`glslangValidator`), `make -C mods/nd`.

### Phase 2 — Parametric Catmull-Clark Subdivision Bodies (`mob_subdiv.h`)
- Create `external/nd-mob/include/nd/mob_subdiv.h`: indexed quad control cage with per-vertex `(pos, uv, bone0, bone1, bw)`, per-face `(mat_id, pal_slot, uv_tile)`, and semi-sharp edge creases (`0..3`), 2-pass Catmull-Clark subdivision (< 1 ms), smooth normals, and cavity AO.
- Keep `mob_sdf.h` and `test_mob_sdf.c` unbroken.
- Build UV-mapped anatomical control cages in `mob_mesh3d.h` with full 5-stage Baby → Elder morphing for Biped (torso, shoulders, limbs, sculpted palm+thumb+fingers, creased armor/garments), Ungulate (barrel chest, withers, cannon/fetlock, creased hooves), Avian, and Piscine.
- **Verify (Tier 0):** `tests/unit/test_mob_subdiv.c` (watertight Euler invariant, crease preservation, UV continuity, < 2 ms), `tests/unit/test_mob_mesh3d.c` (all 4 archetypes × 5 age stages).

### Phase 3 — Alpha-Cutout Hair, Beard, Mane, Wool & Feather Cards + Kajiya-Kay Specular
- Emit layered curved double-sided ribbon cards (`surf_flags = CUTOUT | ANISO_V`) for human hair locks, beards, horse manes/tails, lamb outer wool tufts, and bird wing pinions/tail fans.
- Add conditional alpha-test discard in both color FS and shadow FS (zero texture fetches on opaque tris) plus dual-lobe shifted Kajiya-Kay anisotropic specular in `mob_gl_shaders.h`.
- **Verify (Tier 0):** `test_mob_mesh3d.c` card UV/bounds assertions + `run-test-nd-mob-gl.sh` (`glslangValidator`).

### Phase 4 — Living Motion: Blinking, Breathing, Secondary Springs & Held Props
- Tag orbital eyelid vertices (`surf_flags |= BLINK`) and drive deterministic 3–5 s blink + gaze saccades via `pal[0..2].a` and idle breathing in `mob_anim.h`.
- Add 2nd-order angular spring-damper state to `mob_actor_track_t` driving `MOB_BIPED_CLOAK_MID/HEM`, `MOB_BIPED_HAIR_BACK`, `MOB_BIPED_BEARD`, and `MOB_UNGULATE_MANE/TAIL_TIP`.
- Emit pure-C creased held props attached to `MOB_BIPED_HAND_R/L` and `CHEST` (broadsword, heater shield, runed staff, recurve bow + quiver, battleaxe, pack + lantern).
- **Verify (Tier 0):** `tests/unit/test_mob_anim_live.c` (spring stability/damping, blink cadence, prop attachment), `run-test-nd-mob-gl.sh`, `run-test-seven-render.sh`.

### Phase 5 — Live WoW-Style Character Customizer & Portrait Camera
- Add smooth front-facing Portrait Inspect camera (`p` hotkey / UI toggle) in `nd_seven_ground.c` / `nd_seven_gl.c` framing head/upper torso with interactive orbit.
- Expose mutable local-player DNA overrides in `nd_seven.h/.c` routed through `libnd-mob-gl.c`'s reusable live-preview slot (`glBufferSubData`, zero VBO leak).
- Add pure-C isomorphic customizer drawer (`mods/nd/ux/nd_customizer_ui.cx`, `c` hotkey + Settings entry) with Identity/Age, Face (11 sliders + eye color + brows), and Hair/Gear/Palette tabs.
- **Verify (Tier 0):** `make -C mods/nd && make -C apps/nd-native && make site-wasm`, `run-test-seven-render.sh`, `(cd mods/nd && ./test.sh)`, `check-module-boundaries.sh`, `check-wasm-imports.sh`, `check-no-site-specific-js.sh`.

---

## 3. Skyrim-Grounded Path A Overhaul (V2)

*Target aesthetic: Skyrim grounded proportions, natural weathered materials (steel, leather, linen, wool), planar craniofacial structure, zero external assets.*

1. **Manifold Topology (`mob_subdiv.h` v2):** `mob_sd_bridge_loops()`, `mob_sd_mirror_x()`, `mob_sd_add_profile_loft()`, `mob_sd_add_beveled_shell()`, and `mob_mesh_apply_value_hierarchy()` (darkened boots/crevices, bright focal chest/face). Welds arms/legs/5-digit hands continuously onto the biped torso and replaces capsule armor/box weapons with beveled solid shells and single-mesh weapons/shields.
2. **Concentric Edge-Loop Facial Cage (`mob_head3d.h` v2):** Replaces the lat-long sphere with a mirrored anatomical quad cage featuring 10-quad eye & mouth loops, tangential corneal blink, planar brow/cheekbone/jaw planes, and UV-locked landmarks (`mob_head_dir_to_uv`) so slider morphs never drift off the face texture.
3. **2048×2048 16-Tile Atlas & Skyrim PBR (`mob_atlas.h` + `mob_gl_shaders.h`):** Upgrades `GL_TEXTURE13`/`GL_TEXTURE15` to 2048×2048 (`512px/tile`, 8px gutter, transient heap scratch buffers), fills `MOB_TILE_SKIN`, `MOB_TILE_TRIM_CLOTH`, `MOB_TILE_TRIM_ARMOR`, and `MOB_TILE_HAIR_LOCK`, and adds corneal double-catchlight + iris depth bounce, stronger skin terminator SSS, silhouette rim lighting, and high-contrast sky-to-ground metallic reflection.
4. **Contrapposto Idle & Weapon-Aware Stances (`mob_anim.h`):** Asymmetric planted-right contrapposto weight shift + weapon-aware idle/walk/run/swing poses for sword, staff, bow, battleaxe, lantern, and heater shield.
5. **Connected Animal Parity (`mob_mesh3d.h`):** Connected shoulder/haunch manifold bridges, sculpted muzzle/hooves/fleece for ungulates, layered feather tiers for avian, and rayed fins + operculum for piscine.
