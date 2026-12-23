# carp-wgpu-kit

Game-agnostic WebGPU + GLFW + Emscripten application harness, explicit-layout fullscreen/compute pipeline builders, HTML/JS parameter & input bridge, GPU command-encoder batcher, 3D overlay line renderer, and turnkey WASM builder for Carp:

- **`wgpu_engine.carp`**:
  - `Engine` (`create`, `handle-resize`, `begin-frame`, `end-frame`, `create-pipeline`, `create-uniform-buffer`, `update-uniform-buffer`, `create-bind-group`) + RAII `M-WGPUContext`, `M-GLFWWindow`, `M-WGPUSurface`.
  - Declarative `Builder` supporting up to 24 sequential bindings (`builder-add-buffer`, `builder-add-uniform-buffer`, `builder-add-vertex-buffer`, `builder-add-texture`, `builder-add-sampler`, `builder-build-compute`, `builder-build-render`, `builder-build-render-wrapper`).
  - Composable `RenderPass` (`begin`, `set-pipeline!`, `set-pipeline-wrapper!`, `set-bind-group!`, `set-vertex-buffer!`, `set-index-buffer-u32!`, `draw!`, `draw-indirect!`, `draw-indexed-indirect!`, `end!`).
- **`wgpu_web_app.carp` & `wgpu_web_app.h` (`WkitWGSL`, `WkitApp`, `WkitBridge`)**:
  - **Explicit-layout pipelines**: `WkitApp.create-explicit-compute` and `WkitApp.create-fullscreen-pass` + `WkitWGSL.fullscreen-vs-wgsl` (immunizes modular WGSL libraries against Dawn/Tint `auto`-layout dead-binding errors) + `WkitApp.verify-headless-draw!` for offscreen 64x64 GPU render smoke-tests in CI.
  - **Unified Native-GLFW + Browser HTML/JS Bridge (`WkitBridge`)**: 64-slot float parameter mailbox (`_wkit_set_param` / `WkitBridge.param`), 32-slot command FIFO (`_wkit_trigger_cmd` / `WkitBridge.consume-cmd`), queued Emscripten canvas resize (`_wkit_resize_canvas` + `WkitBridge.poll-canvas-size`), pointer-lock / UI-hover input gating, and `WkitBridge.aim-ray-dir`.
- **`build-wasm.sh`**: Turnkey `carp --generate-only` + `emcc/em++ --use-port=emdawnwebgpu` WebAssembly builder auto-discovering sibling `carp-*` headers.
- **`gpu_batcher.carp` (`GPUBatcher`)**: Single-submit command encoder batching for compute dispatches and 3D `rgba16float` buffer↔texture copies.
- **`line_pass.carp` (`LinePass`)**: Immediate-mode 3D GPU debug/overlay line renderer.
- **`input.carp` & `glfw_backend.carp`**: Allocation-free flat-array `InputManager` + Emscripten-aware `GLFWBackend`.

## Usage

```clojure
(load "../carp-wgpu-kit/wgpu_kit.carp")
```

## Verification

```bash
CARP_DIR=/home/sqrew/Desktop/Carp-fork carp -x --log-memory test/wgpu_kit_test.carp
```
