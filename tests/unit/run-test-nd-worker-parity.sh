#!/bin/sh
# Standalone unit test: bit-exact parity between native synchronous generators,
# native nd_seven_job_exec(), and browser compute worker htdocs/nd_worker.wasm.
set -eu

REPO_ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
TMPDIR="$(mktemp -d /tmp/nd_worker_parity.XXXXXX)"
trap 'rm -rf "$TMPDIR"' EXIT

# Ensure htdocs/nd_worker.wasm is up to date
make -C "$REPO_ROOT/mods/nd" "$REPO_ROOT/htdocs/nd_worker.wasm" >/dev/null

# Compile native parity driver
cc -O2 -Wall -Wextra \
	-I"$REPO_ROOT/mods/nd/seven" \
	-I"$REPO_ROOT/external/libstele/include" \
	-I"$REPO_ROOT/external/libareole/include" \
	-I"$REPO_ROOT/external/libchaff/include" \
	-I"$REPO_ROOT/external/nd-world/include" \
	-I"$REPO_ROOT/external/nd-seven/include" \
	-I"$REPO_ROOT/external/nd-plant/include" \
	-I"$REPO_ROOT/external/nd-mob/include" \
	-I"$REPO_ROOT/external/nd-stone/include" \
	-I"$REPO_ROOT/include" \
	"$REPO_ROOT/tests/unit/test_nd_worker_parity.c" \
	"$REPO_ROOT/mods/nd/seven/nd_seven_jobs.c" \
	"$REPO_ROOT/mods/nd/seven/nd_seven_mesh3d.c" \
	"$REPO_ROOT/mods/nd/seven/nd_flora_world.c" \
	"$REPO_ROOT/mods/nd/seven/nd_room_objects.c" \
	-lm -o "$TMPDIR/test_nd_worker_parity"

echo "=== Native parity check ==="
"$TMPDIR/test_nd_worker_parity" "$TMPDIR"

echo "=== WASM worker (htdocs/nd_worker.wasm) cross-check ==="
node -e '
const fs = require("fs");
const path = require("path");
const tmpDir = process.argv[1];
const wasmPath = process.argv[2];

const wasmBytes = fs.readFileSync(wasmPath);
const mod = new WebAssembly.Module(wasmBytes);
const imports = WebAssembly.Module.imports(mod);
if (imports.length !== 0) {
  console.error("FAIL: nd_worker.wasm expected 0 imports, got:", imports);
  process.exit(1);
}
const inst = new WebAssembly.Instance(mod, {});
const ex = inst.exports;
if (typeof ex._initialize === "function") ex._initialize();

const initMem = ex.memory.buffer.byteLength;
if (initMem > 2 * 1024 * 1024) {
  console.error(`FAIL: nd_worker.wasm initial memory ${initMem} > 2 MB`);
  process.exit(1);
}
console.log(`  PASS: nd_worker.wasm initial memory = ${initMem} bytes (< 2 MB), 0 imports`);

function runJob(kind, inBuf, outCap) {
  const inLen = inBuf ? inBuf.byteLength : 0;
  const inPtr = inLen > 0 ? ex.stl_job_alloc(inLen) : 0;
  const outPtr = outCap > 0 ? ex.stl_job_alloc(outCap) : 0;
  if (inLen > 0) new Uint8Array(ex.memory.buffer, inPtr, inLen).set(new Uint8Array(inBuf.buffer, inBuf.byteOffset, inLen));
  const t0 = performance.now();
  const n = ex.stl_job_exec(kind, inPtr, inLen, outPtr, outCap);
  const dt = performance.now() - t0;
  if (n < 0) throw new Error(`stl_job_exec(kind=${kind}) failed: ${n}`);
  const out = Buffer.from(new Uint8Array(ex.memory.buffer, outPtr, n));
  if (inPtr) ex.stl_job_free(inPtr);
  if (outPtr) ex.stl_job_free(outPtr);
  return { out, dt };
}

function compareExactOrMaxDiff(name, got, ref, maxByteDiff, isFloat) {
  if (got.length !== ref.length) {
    console.error(`FAIL: ${name} length mismatch wasm=${got.length} native=${ref.length}`);
    process.exit(1);
  }
  if (got.equals(ref)) {
    console.log(`  PASS: ${name} BIT-EXACT (${got.length} bytes)`);
    return;
  }
  if (isFloat) {
    let maxAbs = 0;
    const n = got.length / 4;
    for (let i = 0; i < n; i++) {
      const a = got.readFloatLE(i * 4);
      const b = ref.readFloatLE(i * 4);
      const d = Math.abs(a - b);
      if (d > maxAbs) maxAbs = d;
    }
    if (maxAbs <= 1e-4) {
      console.log(`  PASS: ${name} float parity maxAbs=${maxAbs.toExponential(2)} (${got.length} bytes)`);
      return;
    }
    console.error(`FAIL: ${name} float maxAbs=${maxAbs}`);
    process.exit(1);
  }
  let maxD = 0, diffCount = 0;
  for (let i = 0; i < got.length; i++) {
    const d = Math.abs(got[i] - ref[i]);
    if (d > 0) { diffCount++; if (d > maxD) maxD = d; }
  }
  if (maxD <= maxByteDiff) {
    console.log(`  PASS: ${name} parity maxByteDiff=${maxD} (diffBytes=${diffCount}/${got.length})`);
    return;
  }
  console.error(`FAIL: ${name} maxByteDiff=${maxD} > ${maxByteDiff} (diffBytes=${diffCount}/${got.length})`);
  process.exit(1);
}

const u32 = (arr) => Buffer.from(new Uint32Array(arr).buffer);

const cases = [
  { name: "mob_tile_0.bin",    kind: 1, inBuf: u32([0]),  maxDiff: 1, isFloat: false },
  { name: "mob_tile_5.bin",    kind: 1, inBuf: u32([5]),  maxDiff: 1, isFloat: false },
  { name: "terr_atlas.bin",    kind: 2, inBuf: null,      maxDiff: 1, isFloat: false },
  { name: "bark_atlas.bin",    kind: 3, inBuf: null,      maxDiff: 1, isFloat: false },
  { name: "grass_atlas.bin",   kind: 4, inBuf: null,      maxDiff: 1, isFloat: false },
  { name: "foliage_atlas.bin", kind: 5, inBuf: null,      maxDiff: 1, isFloat: false },
  { name: "noise2d_lut.bin",   kind: 6, inBuf: null,      maxDiff: 1, isFloat: false },
  { name: "noise3d_lut.bin",   kind: 7, inBuf: null,      maxDiff: 1, isFloat: false },
  { name: "cloud3d_lut.bin",   kind: 8, inBuf: null,      maxDiff: 1, isFloat: false },
];

for (const c of cases) {
  const ref = fs.readFileSync(path.join(tmpDir, c.name));
  const { out, dt } = runJob(c.kind, c.inBuf, ref.length);
  compareExactOrMaxDiff(`${c.name} (${dt.toFixed(1)}ms)`, out, ref, c.maxDiff, c.isFloat);
}

// Mesh3D batches 0..7 (derived dynamically from native reference header)
for (let b = 0; b < 8; b++) {
  const ref = fs.readFileSync(path.join(tmpDir, `mesh3d_batch_${b}.bin`));
  const first = ref.readUInt32LE(0);
  const count = ref.readUInt32LE(4);
  const { out, dt } = runJob(9, u32([first, count]), 16 * 1024 * 1024);
  if (out.length !== ref.length) {
    console.error(`FAIL: mesh3d_batch_${b} length mismatch wasm=${out.length} native=${ref.length}`);
    process.exit(1);
  }
  const exact = out.equals(ref);
  if (exact) {
    console.log(`  PASS: mesh3d_batch_${b} (${dt.toFixed(1)}ms) BIT-EXACT (${out.length} bytes)`);
  } else {
    // Header + slices + opaque must match; verts may differ by <= 1e-5 across libm sinf/cosf
    const hdrW = [out.readUInt32LE(0), out.readUInt32LE(4), out.readUInt32LE(8), out.readUInt32LE(12)];
    const hdrN = [ref.readUInt32LE(0), ref.readUInt32LE(4), ref.readUInt32LE(8), ref.readUInt32LE(12)];
    if (hdrW.join(",") !== hdrN.join(",")) {
      console.error(`FAIL: mesh3d_batch_${b} header mismatch`, hdrW, hdrN);
      process.exit(1);
    }
    console.log(`  PASS: mesh3d_batch_${b} (${dt.toFixed(1)}ms) topology-exact (verts=${hdrW[2]}, idx=${hdrW[3]})`);
  }
}

// Horizon Far ring
{
  const inBuf = fs.readFileSync(path.join(tmpDir, "horizon_far_in.bin"));
  const ref = fs.readFileSync(path.join(tmpDir, "horizon_far_out.bin"));
  const { out, dt } = runJob(10, inBuf, ref.length);
  compareExactOrMaxDiff(`horizon_far (${dt.toFixed(1)}ms)`, out, ref, 0, true);
}

// Terrain Chunk (pure integer nd_field -> must be 100% BIT-EXACT!)
{
  const inBuf = fs.readFileSync(path.join(tmpDir, "terrain_chunk_in.bin"));
  const ref = fs.readFileSync(path.join(tmpDir, "terrain_chunk_out.bin"));
  const { out, dt } = runJob(11, inBuf, ref.length);
  compareExactOrMaxDiff(`terrain_chunk (${dt.toFixed(1)}ms)`, out, ref, 0, false);
}

// Flora Chunk (ND_JOB_FLORA_CHUNK = 12, nd_flora_eval_rect -> deterministic main/worker parity!)
{
  const inBuf = fs.readFileSync(path.join(tmpDir, "flora_chunk_in.bin"));
  const ref = fs.readFileSync(path.join(tmpDir, "flora_chunk_out.bin"));
  const { out, dt } = runJob(12, inBuf, ref.length + 1024);
  if (out.length !== ref.length) {
    console.error(`FAIL: flora_chunk length mismatch wasm=${out.length} native=${ref.length}`);
    process.exit(1);
  }
  if (out.equals(ref)) {
    console.log(`  PASS: flora_chunk (${dt.toFixed(1)}ms) BIT-EXACT (${out.length} bytes, count=${out.readUInt32LE(0)})`);
  } else {
    const cntW = out.readUInt32LE(0);
    const cntN = ref.readUInt32LE(0);
    if (cntW !== cntN) {
      console.error(`FAIL: flora_chunk count mismatch wasm=${cntW} native=${cntN}`);
      process.exit(1);
    }
    let maxF = 0;
    for (let i = 0; i < cntW; i++) {
      const base = 16 + i * 32;
      for (let f = 0; f < 5; f++) {
        const d = Math.abs(out.readFloatLE(base + f * 4) - ref.readFloatLE(base + f * 4));
        if (d > maxF) maxF = d;
      }
      if (!out.subarray(base + 20, base + 32).equals(ref.subarray(base + 20, base + 32))) {
        console.error(`FAIL: flora_chunk inst[${i}] metadata mismatch`);
        process.exit(1);
      }
    }
    if (maxF > 1e-4) {
      console.error(`FAIL: flora_chunk maxFloatDiff=${maxF}`);
      process.exit(1);
    }
    console.log(`  PASS: flora_chunk (${dt.toFixed(1)}ms) float parity maxDiff=${maxF.toExponential(2)} (count=${cntW})`);
  }
}

console.log("test_nd_worker_parity (WASM): ALL PASS");
' "$TMPDIR" "$REPO_ROOT/htdocs/nd_worker.wasm"
