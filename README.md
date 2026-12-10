# carp-wgpu-kit

Game-agnostic WebGPU + GLFW + Emscripten application harness, declarative `BindGroup` builder, composable `RenderPass` encoder, GPU command-encoder batcher, 3D overlay line renderer, and zero-`Map` flat-array input backend for Carp:

- **`wgpu_engine.carp`**:
  - `Engine` (`create`, `handle-resize`, `begin-frame`, `end-frame`, `create-pipeline`, `create-uniform-buffer`, `update-uniform-buffer`, `create-bind-group`) + RAII `M-WGPUContext`, `M-GLFWWindow`, `M-WGPUSurface`.
  - Declarative `Builder` supporting up to 24 sequential bindings (`builder-add-buffer`, `builder-add-uniform-buffer`, `builder-add-vertex-buffer`, `builder-add-texture`, `builder-add-sampler`, `builder-build-compute`, `builder-build-render`, `builder-build-render-wrapper`)—eliminating bespoke C `WGPUBindGroupEntry` templates.
  - Composable `RenderPass` (`begin`, `set-pipeline!`, `set-pipeline-wrapper!`, `set-bind-group!`, `set-vertex-buffer!`, `set-index-buffer-u32!`, `draw!`, `draw-indirect!`, `draw-indexed-indirect!`, `end!`) for multi-stage hybrid render passes without bespoke C wrappers.
- **`gpu_batcher.carp` (`GPUBatcher`)**: Single-submit command encoder batching for compute dispatches and 3D `rgba16float` buffer↔texture copies.
- **`line_pass.carp` (`LinePass`)**: Immediate-mode 3D GPU debug/overlay line renderer.
- **`input.carp` & `glfw_backend.carp`**: Allocation-free flat-array `InputManager` + Emscripten-aware `GLFWBackend`.

## Usage

```clojure
(load "../carp-wgpu-kit/wgpu_kit.carp")
```
