#!/usr/bin/env node
// Compiles every GLSL shader in shaders/ to SPIR-V with glslang (WASM build), so shader edits
// cannot land unverified on machines with no Vulkan SDK / glslc installed:
//
//   npm install @webgpu/glslang
//   node tools/validate_shaders.cjs [shaderDir]
//
// Exits non-zero when any shader fails to compile.
//
// NOTE: this uses CommonJS `require` on purpose. The WASM build hangs (100% CPU, no progress)
// when instantiated from an ESM module with top-level await; the require path is fine.

const { readFileSync, readdirSync } = require('node:fs');
const { join, dirname } = require('node:path');

const root = join(__dirname, '..');
const shaderDir = process.argv[2] ?? process.env.SAKURA_SHADERS ?? join(root, 'shaders');
// The WASM glslang build has no mesh/task stages and no GL_EXT_ray_query, so those shaders are
// reported as skipped here (they still compile with a Vulkan SDK's glslc).
const stages = { '.vert': 'vertex', '.frag': 'fragment', '.comp': 'compute' };
const needsVendorToolchain = ['.mesh', '.task'];

require('@webgpu/glslang')().then((glslang) => {
  const all = readdirSync(shaderDir).sort();
  const files = all.filter((f) => Object.keys(stages).some((ext) => f.endsWith(ext)));

  let failures = 0;
  let compiled = 0;
  let skipped = 0;
  for (const file of all) {
    if (needsVendorToolchain.some((ext) => file.endsWith(ext))) {
      skipped += 1;
      console.log(`  skip ${file.padEnd(26)} needs a mesh/task-capable compiler (glslc)`);
      continue;
    }
    if (!files.includes(file)) continue;
    const source = readFileSync(join(shaderDir, file), 'utf8');
    if (source.includes('GL_EXT_ray_query')) {
      skipped += 1;
      console.log(`  skip ${file.padEnd(26)} needs VK_KHR_ray_query (Vulkan SDK)`);
      continue;
    }
    const ext = Object.keys(stages).find((e) => file.endsWith(e));
    const stage = stages[ext];
    try {
      const spirv = glslang.compileGLSL(source, stage, false);
      if (!spirv || spirv.length === 0) throw new Error('empty SPIR-V');
      compiled += 1;
      console.log(`  ok   ${file.padEnd(26)} ${stage.padEnd(9)} ${String(spirv.length * 4).padStart(6)} bytes SPIR-V`);
    } catch (error) {
      failures += 1;
      console.error(`  FAIL ${file}: ${error.message ?? error}`);
    }
  }
  console.log(`\n${compiled} compiled, ${skipped} skipped, ${failures} failed (${all.length} shader files)`);
  process.exit(failures === 0 ? 0 : 1);
});
