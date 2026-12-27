# BROOOM

**Pure-Blood CPU Software Vulkan 1.4 ICD & 4-wide SIMD rasterizer** — inspired by [Google VROOOM](https://github.com/google/vrooom), built for deterministic headless rendering on CPU machines without a GPU.

- **Official Khronos `vulkaninfo` 1.4.370** discovers `BROOOM (Software Vulkan 1.4, Blood 0.0.19)` with zero warnings.
- **100% unmodified standard Vulkan 1.4 C app** ([examples/real_vk_app.c](examples/real_vk_app.c)) linked *only* against `libvulkan` loads real `glslangValidator -V` `.spv` shaders and renders `1280×720` via `vkCreateGraphicsPipelines` → `vkCmdDraw` → `vkQueueSubmit` → `vkMapMemory`.
- **True 4-wide `std.simd.f32x4` rasterizer + 8-core `PoolTasks` super-tile scheduler** — `16.33 ms` (`61.2 FPS`) @ `1280×720` (`6,162/12,744` tris, `705/920` active `32×32` tiles) with **`0` hot-loop heap allocations** (`@budget(max_heap_allocs: 0)`).
- **`0` `std.Unsafe` in Blood code**, bit-exact identical checksum (`4385754142006`) vs hand-written ARM NEON C (`clang -O3 -mcpu=native`).
- **`41.8 KB` gzipped WebAssembly SIMD128 browser demo** ([web/dist/index.html](web/dist/index.html) + [web/dist/brooom.wasm](web/dist/brooom.wasm)).

![BROOOM Reactor Core — 1280×720 PBR, planar reflections & HDR bloom](docs/hero_studio.png)

## Visual Breakdown

| 4-Pass (PBR / Wireframe / Normals / Depth) | 8-Core `32×32` Super-Tile Heatmap |
|---|---|
| ![4-Pass Breakdown](docs/hero_passes.png) | ![8-Core Heatmap](docs/hero_heatmap.png) |

| Real `glslangValidator -V` SPIR-V VM | Unmodified Khronos Vulkan C App |
|---|---|
| ![SPIR-V VM](docs/hero_spirv.png) | ![real_vk_app](docs/real_vk_app.png) |

## Quick Start

Requires [Blood `0.0.19`](https://github.com/anomalyco/blood), plus Khronos tools (`vulkaninfo`, `glslangValidator`, `spirv-val`, `libvulkan`) for the ICD targets.

```sh
make check        # type-check & effect-check Blood package
make test         # 7/7 release tests (zero-alloc SIMD budget + 1-vs-8-core determinism)
make vulkaninfo   # build ICD & verify discovery via official Khronos vulkaninfo
make vk-app       # compile & run unmodified C Vulkan 1.4 app against libvulkan only
make bench        # native 1-vs-8-core bench + apples-to-apples Blood vs Clang NEON
make still        # render docs/hero_*.png frames (1280×720)
make wasm         # rebuild web/dist/brooom.wasm (requires llvm@22 + lld@22 on macOS)
```

## Official Khronos `vulkaninfo` Discovery

```text
$ make vulkaninfo
GPU0:
	apiVersion         = 1.4.0
	driverVersion      = 4096
	vendorID           = 0x1ae0
	deviceID           = 0xb100
	deviceType         = PHYSICAL_DEVICE_TYPE_CPU
	deviceName         = BROOOM (Software Vulkan 1.4, Blood 0.0.19)
```

```text
$ make vk-app
[real_vk_app] Selected GPU: BROOOM (Software Vulkan 1.4, Blood 0.0.19) (Vulkan 1.4.0)
[real_vk_app] OOM guard vkAllocateMemory(1 GiB): rc=-1 (expected -1 VK_ERROR_OUT_OF_HOST_MEMORY)
[real_vk_app] Loaded & validated real SPIR-V (2128 bytes) via vkCreateShaderModule
[real_vk_app] Rendered 1280x720 via official libvulkan.1.dylib -> target/real_vk_app.ppm
```

## Verified Benchmarks (Apple M1 Pro)

### 1280×720 Reactor Core (`6,162 / 12,744` tris, `705 / 920` active `32×32` tiles)

| Pass | Time / frame | Throughput |
|---|---:|---:|
| **1-thread rasterizer** | `52.01 ms` | `19.2 FPS` |
| **8-workers rasterizer** | **`16.33 ms`** | **`61.2 FPS` (`3.18×` speedup)** |
| **HDR Bloom (`320×180` 2-pass Gaussian)** | **`3.34 ms`** | — |
| **Hot-loop heap allocations** | **`0`** | enforced by `@budget(max_heap_allocs: 0)` |

### Apples-to-Apples: 4-Wide SIMD Blood vs Clang `-O3 -mcpu=native` NEON

Same `32×32` tile, `64` overlapping triangles, edge equations, barycentrics, Z-test, and 4-wide SIMD 3-`sqrt` sRGB packing (single thread):

| Implementation | Time / tile | Throughput | Checksum |
|---|---:|---:|---:|
| **C NEON (`clang -O3 -mcpu=native`)** | `77.52 us` | `13.21 MPix/s` | `4385754142006` |
| **Blood `std.simd.f32x4` (`0 unsafe`)** | `99.94 us` | `10.25 MPix/s` | `4385754142006` |

## Interactive WebAssembly SIMD128 Demo

`web/dist/brooom.wasm` is **`108,849 B` (`106.3 KB` raw / `41.8 KB` gzipped)** and renders the full `6,226`-tri Reactor Core interactively with zero external JS dependencies:

```sh
python3 -m http.server 8000 -d web/dist
```

Controls: drag to orbit · scroll to zoom · keys `1–4` switch `PBR + BLOOM` / `4-PASS` / `HEATMAP` / `SPIR-V VM`.

## License

Licensed under the [Apache License, Version 2.0](LICENSE). Copyright 2026 Febi Agil.

Vendored Khronos C headers in `include/vulkan/` and `include/vk_video/` are Copyright The Khronos Group Inc. (Apache-2.0 OR MIT).
