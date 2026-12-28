# <img src="docs/logo.svg" width="28" height="28" alt="BROOOM" align="absmiddle" /> BROOOM (`v0.5.0`)

**Pure-Blood CPU Software Vulkan 1.4 ICD & 4-wide SIMD rasterizer** — inspired by [Google VROOOM](https://github.com/google/vrooom), built for deterministic headless rendering on CPU machines without a GPU (and multi-core WebAssembly in the browser).

- **Official Khronos `vulkaninfo` 1.4.370** discovers `BROOOM (Software Vulkan 1.4, Blood 0.0.19)` with zero warnings.
- **100% unmodified standard Vulkan 1.4 C app** ([examples/real_vk_app.c](examples/real_vk_app.c)) linked *only* against `libvulkan` uploads its own `VkBuffer` VBO+IBO (`3,942` verts / `7,296` tris), loads real `glslangValidator -V` vertex (`2,460 B`) + fragment (`3,080 B`) `.spv` shaders, pushes MVP via `vkCmdPushConstants`, and renders `1280×720` via `vkCmdDrawIndexed` → `vkQueueSubmit` → `vkMapMemory`.
- **Full CPU PBR pipeline (`0` `std.Unsafe`, `@budget(max_heap_allocs: 0)` hot loop):** `128×128` procedural albedo + Sobel height-to-normal maps + 3-level mipmaps, `1024×1024` directional ortho shadow map (`3×3` PCF), Cook-Torrance GGX specular (scalar + 4-wide SIMD), Sutherland-Hodgman near-plane clipping, `8×8` sub-tile Hi-Z occlusion, quarter-res HDR bloom, and parallel 5-tap FXAA.
- **4-wide SIMD SPIR-V 1.3 VM (`SpirvVm4`):** executes straight-line GLSL 450 fragment shaders on 4 pixels per wave (plus scalar `OpBranch`/`OpBranchConditional`/`OpPhi` control flow, push constants, vertex shaders, and `OpImageSampleImplicitLod`).
- **106,528-triangle Hyper-Reactor Cathedral** renders on CPU at **`84.27 ms` (`11.87 FPS`, `8` cores)** with **`22,188` Hi-Z occluded triangle-tile rejections** and **`0` hot-loop heap allocations**.
- **`71.0 KB` gzipped Multi-Core WebAssembly SIMD128 Engine** ([web/dist/index.html](web/dist/index.html) + [web/dist/worker.js](web/dist/worker.js) + [web/dist/brooom.wasm](web/dist/brooom.wasm)) — `24.7 FPS` (`40.5 ms`) @ `640×360` on `4T` Web Workers with **zero COOP/COEP headers**!

![BROOOM v0.2+ Reactor Core — GGX PBR, Normal Maps, 1024×1024 PCF Shadows, FXAA & HDR Bloom](docs/v0.2_pbr_shadows.png)

## Release Progression (`v0.1.0` → `v0.5.0`)

| Version | Key Upgrade | Verified Highlight (Apple M1 Pro) |
|---|---|---|
| **`v0.1.0`** | Pure-Blood Vulkan 1.4 ICD, 4-wide SIMD rasterizer, `PoolTasks` scheduler | `16.33 ms` (`61.2 FPS`, `8` cores), `41.8 KB` gzip Wasm |
| **`v0.2.0`** | Procedural `128×128` albedo + Sobel normal maps, `1024×1024` PCF shadows, GGX PBR, near-plane clipping, parallel 5-tap FXAA | `42.42 ms` (`23.58 FPS`, `3.17×`), `0` hot-loop allocs, `11/11` tests |
| **`v0.3.0`** | 4-wide SIMD SPIR-V 1.3 VM (`SpirvVm4`), vertex+fragment shaders, push constants, control flow (`OpPhi`), caller VBO+IBO | `real_vk_app` renders `7,296` tris via `vkCmdDrawIndexed`; `46.46 ms` SIMD4 `180`-inst SPIR-V |
| **`v0.4.0`** | Stack `8×8` Hi-Z tile occlusion, parallel triangle setup, `106K`-tri cathedral stress scene, headless `render-batch` CLI | `34.35 ms` (`4.06×`) Reactor; **`84.27 ms` (`11.87 FPS`)** on `106,528` tris (`22,188` Hi-Z culled) |
| **`v0.5.0`** | Multi-core Web Worker tile-band Wasm engine, zero per-frame tile array alloc, `SHADOW`/`FXAA`/`BLOOM`/`1T–8T`/scene toggles | **`207,929 B` raw / `72,698 B` (`71.0 KB`) gzipped**; **`24.7 FPS` (`40.5 ms`)** on `4T` workers |

## Showcase Gallery (`1280×720`)

| `v0.3.0` — Real `glslangValidator -V` 4-Wide SIMD SPIR-V VM | `v0.3.0` — Unmodified Khronos Vulkan C App (`vkCmdDrawIndexed`) |
|---|---|
| ![SPIR-V SIMD4 VM](docs/v0.3_spirv_simd4.png) | ![real_vk_app](docs/real_vk_app.png) |

| `v0.4.0` — `106,528`-Tri Hyper-Reactor Cathedral (`8×8` Hi-Z) | `v0.5.0` — Multi-Core WebAssembly SIMD128 (`71.0 KB` gzip, `4T`) |
|---|---|
| ![100K Stress Scene](docs/v0.4_stress_100k.png) | ![Multi-Core Wasm Demo](docs/v0.5_wasm_multicore.png) |

| 4-Pass Breakdown (PBR / Wireframe / Normals / Z-Depth) | 8-Core `32×32` Super-Tile Heatmap |
|---|---|
| ![4-Pass Breakdown](docs/hero_passes.png) | ![8-Core Heatmap](docs/hero_heatmap.png) |

## Quick Start

Requires [Blood `0.0.19`](https://github.com/anomalyco/blood), plus Khronos tools (`vulkaninfo`, `glslangValidator`, `spirv-val`, `libvulkan`) for the ICD targets.

```sh
make check        # type-check & effect-check Blood package
make test         # 15/15 release tests (zero-alloc budget, determinism, Hi-Z, SPIR-V SIMD4, shadows, FXAA)
make vulkaninfo   # build ICD & verify discovery via official Khronos vulkaninfo
make vk-app       # compile & run unmodified C Vulkan 1.4 app (VBO+IBO + vert/frag SPIR-V)
make bench        # 1-vs-8-core Reactor bench + apples-to-apples Blood SIMD vs Clang NEON
make bench-100k   # 1-vs-8-core 106,528-tri Hyper-Reactor Cathedral stress bench
make still        # render docs/hero_*.png frames (1280×720)
make wasm         # sync shared OS-free modules & rebuild web/dist/brooom.wasm
```

## Headless Cloud Batch Rendering (Cloud Sandboxes & CPU Servers)

Works on any headless Linux CPU server or cloud sandbox (for example: Docker, Firecracker microVMs, Fly.io, or CI runners):

```sh
./target/brooom render-batch <frames> <out_dir> [width] [height] [reactor|stress100k]
# Example: 120-frame 1080p Hyper-Reactor sequence on CPU only
./target/brooom render-batch 120 target/frames 1920 1080 stress100k
```

## Verified Benchmarks (Apple M1 Pro, `v0.4.0`–`v0.5.0`)

### 1280×720 Reactor Core (`6,231 / 12,744` tris, `705 / 920` active tiles)

| Pass | Time / frame | Throughput |
|---|---:|---:|
| **1-thread rasterizer** | `139.62 ms` | `7.16 FPS` |
| **8-workers rasterizer** | **`34.35 ms`** | **`29.11 FPS` (`4.06×` speedup)** |
| **8-workers `SPIR-V SIMD4 VM`** (`180`-inst GLSL 450) | **`44.44 ms`** | **`22.50 FPS`** |
| **HDR Bloom (`320×180` Gaussian)** | **`3.33 ms`** | — |
| **FXAA (parallel 5-tap edge AA)** | **`5.44 ms`** | — |
| **Hot-loop heap allocations** | **`0`** | enforced by `@budget(max_heap_allocs: 0)` |

### 1280×720 Hyper-Reactor Cathedral (`52,217 / 106,528` tris, `815 / 920` active tiles)

| Pass | Time / frame | Throughput | Hi-Z Culled |
|---|---:|---:|---:|
| **1-thread rasterizer** | `230.76 ms` | `4.33 FPS` | — |
| **8-workers rasterizer** | **`84.27 ms`** | **`11.87 FPS` (`2.74×`)** | **`22,188`** |

### Apples-to-Apples: 4-Wide SIMD Blood vs Clang `-O3 -mcpu=native` NEON

Same `32×32` tile, `64` overlapping triangles, edge equations, barycentrics, Z-test, and 4-wide SIMD 3-`sqrt` sRGB packing (single thread):

| Implementation | Time / tile | Throughput | Checksum |
|---|---:|---:|---:|
| **C NEON (`clang -O3 -mcpu=native`)** | `75.81 us` | `13.51 MPix/s` | `4385754142006` |
| **Blood `std.simd.f32x4` (`0 unsafe`)** | `89.30 us` | `11.47 MPix/s` | `4385754142006` |

## Interactive Multi-Core WebAssembly Demo

`web/dist/brooom.wasm` is **`207,929 B` (`203.1 KB` raw / `72,698 B` = `71.0 KB` gzipped)** and runs across `1 / 2 / 4 / 8` Web Workers with zero external JS dependencies and zero COOP/COEP headers:

```sh
python3 -m http.server 8000 -d web/dist
```

Controls: drag to orbit · scroll to zoom · keys `1–4` switch `PBR+SHADOW` / `4-PASS` / `HEATMAP` / `SPIR-V SIMD4` · toggle `SHADOW`, `FXAA`, `BLOOM`, `1T–8T`, and `REACTOR (12K)` / `HYPER-ARRAY (100K)`.

## License

Licensed under the [Apache License, Version 2.0](LICENSE). Copyright 2026 Febi Agil.

Vendored Khronos C headers in `include/vulkan/` and `include/vk_video/` are Copyright The Khronos Group Inc. (Apache-2.0 OR MIT).
