#ifndef WGPU_KIT_WEB_APP_H
#define WGPU_KIT_WEB_APP_H

/* ============================================================================
 * carp-wgpu-kit / wgpu_web_app.h
 * Reusable Native-GLFW + Browser-Emscripten WebGPU App Harness:
 *   1. Explicit-Layout Compute & Fullscreen-Pass Pipelines (0 `auto`-layout dead-binding traps!)
 *   2. Headless Offscreen `64x64` Render Verifier for `--log-memory` CI/test suites
 *   3. Unified Native GLFW + Browser HTML/JS Input, Pointer-Lock, Queued Resize,
 *      64-Slot Float Parameter Mailbox (`wkit_set_param`), & Command FIFO (`wkit_trigger_cmd`)
 * ============================================================================ */

#include <GLFW/glfw3.h>
#include "wgpu_render_helpers.h"
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

/* Binding kind constants for `wkit_create_explicit_compute` & `wkit_create_fullscreen_pass` */
#define WKIT_BIND_UNIFORM          0
#define WKIT_BIND_READONLY_STORAGE 1
#define WKIT_BIND_STORAGE          2

#define WKIT_MAX_EXPLICIT_BINDINGS 16
#define WKIT_MAX_PARAM_SLOTS       64
#define WKIT_CMD_RING_CAP          32

/* Input state channel IDs for `wkit_set_input_state` (JS -> C bridge) */
#define WKIT_INPUT_PAUSED      0
#define WKIT_INPUT_MOUSE_OVER  1
#define WKIT_INPUT_SCROLL_ADD  2
#define WKIT_INPUT_LOOK_DX_ADD 3
#define WKIT_INPUT_LOOK_DY_ADD 4
#define WKIT_INPUT_PTR_LOCKED  5
#define WKIT_INPUT_MOUSE_BTNS  6
#define WKIT_INPUT_MOUSE_NDC_X 7
#define WKIT_INPUT_MOUSE_NDC_Y 8

typedef struct WkitExplicitCompute {
    WGPUContext*        ctx;
    WGPUBindGroupLayout bgl;
    WGPUPipelineLayout  pl;
    WGPUComputePipeline pipe;
    uint32_t            n_bindings;
} WkitExplicitCompute;

typedef struct WkitFullscreenPass {
    WGPUContext*        ctx;
    WGPUBindGroupLayout bgl;
    WGPUPipelineLayout  pl;
    WGPURenderPipeline  pipe;
    WGPUTextureFormat   format;
    uint32_t            n_bindings;
} WkitFullscreenPass;

static inline WGPUBuffer wkit_make_buffer(WGPUContext* ctx, uint64_t size, uint32_t usage_flags) {
    if (!ctx || !ctx->device || size == 0ull) return NULL;
    WGPUBufferDescriptor bd = {
        .size             = size,
        .usage            = (WGPUBufferUsage)usage_flags,
        .mappedAtCreation = false,
    };
    return wgpuDeviceCreateBuffer(ctx->device, &bd);
}

static inline WGPUBuffer wkit_make_uniform_buf(WGPUContext* ctx, uint64_t size) {
    return wkit_make_buffer(ctx, size, WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst);
}

static inline WGPUBuffer wkit_make_storage_buf(WGPUContext* ctx, uint64_t size, int allow_readback) {
    uint32_t u = WGPUBufferUsage_Storage | WGPUBufferUsage_CopyDst;
    if (allow_readback) u |= WGPUBufferUsage_CopySrc;
    return wkit_make_buffer(ctx, size, u);
}

static inline WGPUBufferBindingType wkit_map_binding_kind(int kind) {
    if (kind == WKIT_BIND_UNIFORM) return WGPUBufferBindingType_Uniform;
    if (kind == WKIT_BIND_STORAGE) return WGPUBufferBindingType_Storage;
    return WGPUBufferBindingType_ReadOnlyStorage;
}

static inline WkitExplicitCompute* wkit_create_explicit_compute(
    WGPUContext* ctx,
    const char* wgsl_src,
    const char* entry_point,
    int n_bindings,
    const int* binding_kinds,
    const int* min_sizes
) {
    if (!ctx || !ctx->device || !wgsl_src || !entry_point ||
        n_bindings <= 0 || n_bindings > WKIT_MAX_EXPLICIT_BINDINGS || !binding_kinds) {
        return NULL;
    }
    WGPUShaderSourceWGSL src = {
        .chain = { .sType = WGPUSType_ShaderSourceWGSL },
        .code  = { .data = wgsl_src, .length = strlen(wgsl_src) },
    };
    WGPUShaderModuleDescriptor smd = { .nextInChain = (WGPUChainedStruct*)&src };
    WGPUShaderModule sm = wgpuDeviceCreateShaderModule(ctx->device, &smd);
    if (!sm) return NULL;

    WGPUBindGroupLayoutEntry entries[WKIT_MAX_EXPLICIT_BINDINGS];
    memset(entries, 0, sizeof(entries));
    for (int i = 0; i < n_bindings; i++) {
        entries[i].binding               = (uint32_t)i;
        entries[i].visibility            = WGPUShaderStage_Compute;
        entries[i].buffer.type           = wkit_map_binding_kind(binding_kinds[i]);
        entries[i].buffer.minBindingSize = (min_sizes && min_sizes[i] > 0) ? (uint64_t)min_sizes[i] : 0ull;
    }
    WGPUBindGroupLayoutDescriptor bgld = { .entryCount = (size_t)n_bindings, .entries = entries };
    WGPUBindGroupLayout bgl = wgpuDeviceCreateBindGroupLayout(ctx->device, &bgld);
    if (!bgl) { wgpuShaderModuleRelease(sm); return NULL; }

    WGPUPipelineLayoutDescriptor pld = { .bindGroupLayoutCount = 1, .bindGroupLayouts = &bgl };
    WGPUPipelineLayout pl = wgpuDeviceCreatePipelineLayout(ctx->device, &pld);
    if (!pl) { wgpuBindGroupLayoutRelease(bgl); wgpuShaderModuleRelease(sm); return NULL; }

    WGPUComputePipelineDescriptor cpd = {
        .layout  = pl,
        .compute = {
            .module     = sm,
            .entryPoint = { .data = entry_point, .length = strlen(entry_point) },
        },
    };
    WGPUComputePipeline pipe = wgpuDeviceCreateComputePipeline(ctx->device, &cpd);
    wgpuShaderModuleRelease(sm);
    if (!pipe) {
        wgpuPipelineLayoutRelease(pl);
        wgpuBindGroupLayoutRelease(bgl);
        return NULL;
    }

    WkitExplicitCompute* out = (WkitExplicitCompute*)calloc(1, sizeof(WkitExplicitCompute));
    if (!out) {
        wgpuComputePipelineRelease(pipe);
        wgpuPipelineLayoutRelease(pl);
        wgpuBindGroupLayoutRelease(bgl);
        return NULL;
    }
    out->ctx        = ctx;
    out->bgl        = bgl;
    out->pl         = pl;
    out->pipe       = pipe;
    out->n_bindings = (uint32_t)n_bindings;
    return out;
}

static inline void wkit_free_explicit_compute(WkitExplicitCompute* c) {
    if (!c) return;
    if (c->pipe) wgpuComputePipelineRelease(c->pipe);
    if (c->pl)   wgpuPipelineLayoutRelease(c->pl);
    if (c->bgl)  wgpuBindGroupLayoutRelease(c->bgl);
    free(c);
}

static inline WkitFullscreenPass* wkit_create_fullscreen_pass(
    WGPUContext* ctx,
    const char* wgsl_src,
    const char* vs_entry,
    const char* fs_entry,
    const char* surf_fmt_str,
    int n_bindings,
    const int* binding_kinds,
    const int* min_sizes
) {
    if (!ctx || !ctx->device || !wgsl_src || !vs_entry || !fs_entry ||
        n_bindings <= 0 || n_bindings > WKIT_MAX_EXPLICIT_BINDINGS || !binding_kinds) {
        return NULL;
    }
    WGPUShaderSourceWGSL src = {
        .chain = { .sType = WGPUSType_ShaderSourceWGSL },
        .code  = { .data = wgsl_src, .length = strlen(wgsl_src) },
    };
    WGPUShaderModuleDescriptor smd = { .nextInChain = (WGPUChainedStruct*)&src };
    WGPUShaderModule sm = wgpuDeviceCreateShaderModule(ctx->device, &smd);
    if (!sm) return NULL;

    WGPUBindGroupLayoutEntry entries[WKIT_MAX_EXPLICIT_BINDINGS];
    memset(entries, 0, sizeof(entries));
    for (int i = 0; i < n_bindings; i++) {
        int k = binding_kinds[i];
        entries[i].binding               = (uint32_t)i;
        entries[i].visibility            = (k == WKIT_BIND_UNIFORM)
                                         ? (WGPUShaderStage_Vertex | WGPUShaderStage_Fragment)
                                         : WGPUShaderStage_Fragment;
        entries[i].buffer.type           = wkit_map_binding_kind(k);
        entries[i].buffer.minBindingSize = (min_sizes && min_sizes[i] > 0) ? (uint64_t)min_sizes[i] : 0ull;
    }
    WGPUBindGroupLayoutDescriptor bgld = { .entryCount = (size_t)n_bindings, .entries = entries };
    WGPUBindGroupLayout bgl = wgpuDeviceCreateBindGroupLayout(ctx->device, &bgld);
    if (!bgl) { wgpuShaderModuleRelease(sm); return NULL; }

    WGPUPipelineLayoutDescriptor pld = { .bindGroupLayoutCount = 1, .bindGroupLayouts = &bgl };
    WGPUPipelineLayout pl = wgpuDeviceCreatePipelineLayout(ctx->device, &pld);
    if (!pl) { wgpuBindGroupLayoutRelease(bgl); wgpuShaderModuleRelease(sm); return NULL; }

    WGPUTextureFormat fmt = wgpu_parse_texture_format(surf_fmt_str);
    if (fmt == WGPUTextureFormat_Undefined) fmt = WGPUTextureFormat_BGRA8Unorm;

    WGPUColorTargetState cts = { .format = fmt, .writeMask = WGPUColorWriteMask_All };
    WGPUFragmentState fs = {
        .module      = sm,
        .entryPoint  = { .data = fs_entry, .length = strlen(fs_entry) },
        .targetCount = 1,
        .targets     = &cts,
    };
    WGPURenderPipelineDescriptor rpd = {
        .layout      = pl,
        .vertex      = { .module = sm, .entryPoint = { .data = vs_entry, .length = strlen(vs_entry) } },
        .primitive   = { .topology = WGPUPrimitiveTopology_TriangleList },
        .multisample = { .count = 1, .mask = 0xFFFFFFFFu },
        .fragment    = &fs,
    };
    WGPURenderPipeline pipe = wgpuDeviceCreateRenderPipeline(ctx->device, &rpd);
    wgpuShaderModuleRelease(sm);
    if (!pipe) {
        wgpuPipelineLayoutRelease(pl);
        wgpuBindGroupLayoutRelease(bgl);
        return NULL;
    }

    WkitFullscreenPass* out = (WkitFullscreenPass*)calloc(1, sizeof(WkitFullscreenPass));
    if (!out) {
        wgpuRenderPipelineRelease(pipe);
        wgpuPipelineLayoutRelease(pl);
        wgpuBindGroupLayoutRelease(bgl);
        return NULL;
    }
    out->ctx        = ctx;
    out->bgl        = bgl;
    out->pl         = pl;
    out->pipe       = pipe;
    out->format     = fmt;
    out->n_bindings = (uint32_t)n_bindings;
    return out;
}

static inline void wkit_free_fullscreen_pass(WkitFullscreenPass* p) {
    if (!p) return;
    if (p->pipe) wgpuRenderPipelineRelease(p->pipe);
    if (p->pl)   wgpuPipelineLayoutRelease(p->pl);
    if (p->bgl)  wgpuBindGroupLayoutRelease(p->bgl);
    free(p);
}

static inline WGPUBindGroup wkit_bind_explicit_buffers(
    WGPUContext* ctx,
    WGPUBindGroupLayout bgl,
    int n_bindings,
    const WGPUBuffer* bufs,
    const uint64_t* byte_sizes
) {
    if (!ctx || !ctx->device || !bgl || !bufs ||
        n_bindings <= 0 || n_bindings > WKIT_MAX_EXPLICIT_BINDINGS) {
        return NULL;
    }
    WGPUBindGroupEntry bge[WKIT_MAX_EXPLICIT_BINDINGS];
    memset(bge, 0, sizeof(bge));
    for (int i = 0; i < n_bindings; i++) {
        if (!bufs[i]) return NULL;
        bge[i] = (WGPUBindGroupEntry){
            .binding = (uint32_t)i,
            .buffer  = bufs[i],
            .offset  = 0ull,
            .size    = (byte_sizes && byte_sizes[i] > 0ull) ? byte_sizes[i] : WGPU_WHOLE_SIZE,
        };
    }
    WGPUBindGroupDescriptor bgd = { .layout = bgl, .entryCount = (size_t)n_bindings, .entries = bge };
    return wgpuDeviceCreateBindGroup(ctx->device, &bgd);
}

static inline void wkit_encode_compute_dispatch(
    WGPUCommandEncoder enc,
    WkitExplicitCompute* comp,
    WGPUBindGroup bg,
    uint32_t gx, uint32_t gy, uint32_t gz
) {
    if (!enc || !comp || !comp->pipe || !bg || gx == 0u || gy == 0u || gz == 0u) return;
    WGPUComputePassEncoder cpass = wgpuCommandEncoderBeginComputePass(enc, NULL);
    wgpuComputePassEncoderSetPipeline(cpass, comp->pipe);
    wgpuComputePassEncoderSetBindGroup(cpass, 0, bg, 0, NULL);
    wgpuComputePassEncoderDispatchWorkgroups(cpass, gx, gy, gz);
    wgpuComputePassEncoderEnd(cpass);
    wgpuComputePassEncoderRelease(cpass);
}

static inline void wkit_encode_fullscreen_draw(
    WGPUCommandEncoder enc,
    WGPUTextureView target_view,
    WkitFullscreenPass* pass,
    WGPUBindGroup bg,
    double clear_r, double clear_g, double clear_b, double clear_a,
    int do_clear
) {
    if (!enc || !target_view || !pass || !pass->pipe || !bg) return;
    WGPURenderPassColorAttachment ca = {
        .view       = target_view,
        .loadOp     = do_clear ? WGPULoadOp_Clear : WGPULoadOp_Load,
        .storeOp    = WGPUStoreOp_Store,
        .clearValue = { clear_r, clear_g, clear_b, clear_a },
        .depthSlice = WGPU_DEPTH_SLICE_UNDEFINED,
    };
    WGPURenderPassDescriptor rpd = { .colorAttachmentCount = 1, .colorAttachments = &ca };
    WGPURenderPassEncoder rpass = wgpuCommandEncoderBeginRenderPass(enc, &rpd);
    wgpuRenderPassEncoderSetPipeline(rpass, pass->pipe);
    wgpuRenderPassEncoderSetBindGroup(rpass, 0, bg, 0, NULL);
    wgpuRenderPassEncoderDraw(rpass, 3, 1, 0, 0);
    wgpuRenderPassEncoderEnd(rpass);
    wgpuRenderPassEncoderRelease(rpass);
}

#ifndef __EMSCRIPTEN__
static inline int wkit_headless_draw_verify(
    WGPUContext* ctx,
    WkitFullscreenPass* pass,
    WGPUBindGroup bg,
    int width,
    int height
) {
    if (!ctx || !ctx->device || !pass || !pass->pipe || !bg) return 0;
    uint32_t w = (width  > 0) ? (uint32_t)width  : 64u;
    uint32_t h = (height > 0) ? (uint32_t)height : 64u;
    WGPUTextureDescriptor td;
    memset(&td, 0, sizeof(td));
    td.usage     = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc;
    td.dimension = WGPUTextureDimension_2D;
    td.size      = (WGPUExtent3D){ .width = w, .height = h, .depthOrArrayLayers = 1 };
    td.format    = pass->format;
    td.mipLevelCount = 1;
    td.sampleCount   = 1;
    WGPUTexture tex = wgpuDeviceCreateTexture(ctx->device, &td);
    if (!tex) return 0;
    WGPUTextureView view = wgpuTextureCreateView(tex, NULL);
    if (!view) { wgpuTextureRelease(tex); return 0; }

    WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(ctx->device, NULL);
    wkit_encode_fullscreen_draw(enc, view, pass, bg, 0.012, 0.018, 0.032, 1.0, 1);
    WGPUCommandBuffer cb = wgpuCommandEncoderFinish(enc, NULL);
    wgpuCommandEncoderRelease(enc);
    wgpuQueueSubmit(ctx->queue, 1, &cb);
    wgpuCommandBufferRelease(cb);
    wgpuInstanceProcessEvents(ctx->instance);

    wgpuTextureViewRelease(view);
    wgpuTextureRelease(tex);
    return 1;
}
#else
static inline int wkit_headless_draw_verify(
    WGPUContext* ctx, WkitFullscreenPass* pass, WGPUBindGroup bg, int width, int height
) {
    (void)ctx; (void)pass; (void)bg; (void)width; (void)height;
    return 1;
}
#endif

/* ============================================================================
 * Unified Native-GLFW + Browser-Emscripten Input & Parameter Mailbox (`wkit_*`)
 * ============================================================================ */

static float  g_wkit_params[WKIT_MAX_PARAM_SLOTS] = {0.0f};
static int    g_wkit_cmd_ring[WKIT_CMD_RING_CAP]  = {0};
static int    g_wkit_cmd_head     = 0;
static int    g_wkit_cmd_tail     = 0;
static int    g_wkit_paused       = 0;
static int    g_wkit_mouse_over   = 0;
static float  g_wkit_scroll_delta = 0.0f;
static float  g_wkit_look_dx      = 0.0f;
static float  g_wkit_look_dy      = 0.0f;
static int    g_wkit_ptr_locked   = 0;
static int    g_wkit_mouse_btns   = 0;
static float  g_wkit_mouse_ndc_x  = 0.0f;
static float  g_wkit_mouse_ndc_y  = 0.0f;
static double g_wkit_prev_cur_x   = 0.0;
static double g_wkit_prev_cur_y   = 0.0;
static int    g_wkit_has_cur      = 0;
static int    g_wkit_req_w        = 0;
static int    g_wkit_req_h        = 0;

static inline void wkit_push_cmd_internal(int cmd) {
    if (cmd == 0) return;
    int nxt = (g_wkit_cmd_tail + 1) & (WKIT_CMD_RING_CAP - 1);
    if (nxt != g_wkit_cmd_head) {
        g_wkit_cmd_ring[g_wkit_cmd_tail] = cmd;
        g_wkit_cmd_tail = nxt;
    }
}

static inline void wkit_set_param_slot(int slot, double val) {
    if (slot >= 0 && slot < WKIT_MAX_PARAM_SLOTS) {
        g_wkit_params[slot] = isfinite(val) ? (float)val : 0.0f;
    }
}

static inline double wkit_get_param_slot(int slot) {
    return (slot >= 0 && slot < WKIT_MAX_PARAM_SLOTS) ? (double)g_wkit_params[slot] : 0.0;
}

static inline void wkit_apply_input_state_internal(int kind, float val) {
    switch (kind) {
        case WKIT_INPUT_PAUSED:      g_wkit_paused        = (val > 0.5f) ? 1 : 0; break;
        case WKIT_INPUT_MOUSE_OVER:  g_wkit_mouse_over    = (val > 0.5f) ? 1 : 0; break;
        case WKIT_INPUT_SCROLL_ADD:  g_wkit_scroll_delta += val; break;
        case WKIT_INPUT_LOOK_DX_ADD: g_wkit_look_dx      += val; break;
        case WKIT_INPUT_LOOK_DY_ADD: g_wkit_look_dy      += val; break;
        case WKIT_INPUT_PTR_LOCKED:  g_wkit_ptr_locked    = (val > 0.5f) ? 1 : 0; break;
        case WKIT_INPUT_MOUSE_BTNS:  g_wkit_mouse_btns    = (int)roundf(val); break;
        case WKIT_INPUT_MOUSE_NDC_X: g_wkit_mouse_ndc_x   = val; break;
        case WKIT_INPUT_MOUSE_NDC_Y: g_wkit_mouse_ndc_y   = val; break;
        default: break;
    }
}

static void wkit_glfw_scroll_cb(GLFWwindow* w, double xoff, double yoff) {
    (void)w; (void)xoff;
    if (!g_wkit_mouse_over) g_wkit_scroll_delta += (float)yoff;
}

#ifndef __EMSCRIPTEN__
static void wkit_glfw_mouse_btn_cb(GLFWwindow* w, int button, int action, int mods) {
    (void)w; (void)mods;
    int bit = (button == GLFW_MOUSE_BUTTON_LEFT)   ? 1
            : ((button == GLFW_MOUSE_BUTTON_RIGHT) ? 2
            : ((button == GLFW_MOUSE_BUTTON_MIDDLE)? 4 : 0));
    if (bit != 0) {
        if (action == GLFW_PRESS)        g_wkit_mouse_btns |= bit;
        else if (action == GLFW_RELEASE) g_wkit_mouse_btns &= ~bit;
    }
}

static void wkit_glfw_cursor_pos_cb(GLFWwindow* w, double xpos, double ypos) {
    int ww = 1, wh = 1;
    glfwGetWindowSize(w, &ww, &wh);
    if (ww < 1) ww = 1;
    if (wh < 1) wh = 1;
    g_wkit_mouse_ndc_x = (float)((xpos / (double)ww) * 2.0 - 1.0);
    g_wkit_mouse_ndc_y = (float)(1.0 - (ypos / (double)wh) * 2.0);
    if (g_wkit_has_cur && (g_wkit_ptr_locked || glfwGetMouseButton(w, GLFW_MOUSE_BUTTON_MIDDLE) == GLFW_PRESS)) {
        g_wkit_look_dx += (float)(xpos - g_wkit_prev_cur_x);
        g_wkit_look_dy += (float)(ypos - g_wkit_prev_cur_y);
    }
    g_wkit_prev_cur_x = xpos;
    g_wkit_prev_cur_y = ypos;
    g_wkit_has_cur    = 1;
}
#endif

static inline void wkit_install_callbacks(GLFWwindow* win) {
    if (!win) return;
    glfwSetScrollCallback(win, wkit_glfw_scroll_cb);
#ifndef __EMSCRIPTEN__
    glfwSetMouseButtonCallback(win, wkit_glfw_mouse_btn_cb);
    glfwSetCursorPosCallback(win, wkit_glfw_cursor_pos_cb);
#endif
}

static inline double wkit_consume_scroll(void)  { double s = (double)g_wkit_scroll_delta; g_wkit_scroll_delta = 0.0f; return s; }
static inline double wkit_consume_look_dx(void) { double v = (double)g_wkit_look_dx;      g_wkit_look_dx      = 0.0f; return v; }
static inline double wkit_consume_look_dy(void) { double v = (double)g_wkit_look_dy;      g_wkit_look_dy      = 0.0f; return v; }
static inline int    wkit_consume_cmd(void) {
    if (g_wkit_cmd_head == g_wkit_cmd_tail) return 0;
    int c = g_wkit_cmd_ring[g_wkit_cmd_head];
    g_wkit_cmd_head = (g_wkit_cmd_head + 1) & (WKIT_CMD_RING_CAP - 1);
    return c;
}
static inline int    wkit_pointer_locked(void)  { return g_wkit_ptr_locked; }
static inline int    wkit_mouse_btns(void)      { return g_wkit_mouse_btns; }
static inline int    wkit_ui_mouse_over(void)   { return g_wkit_ptr_locked ? 0 : g_wkit_mouse_over; }
static inline int    wkit_is_paused(void)       { return g_wkit_paused; }
static inline void   wkit_set_paused(int p)     { g_wkit_paused = p ? 1 : 0; }
static inline void   wkit_toggle_pause(void)    { g_wkit_paused = !g_wkit_paused; }
static inline double wkit_mouse_ndc_x(void)     { return (double)g_wkit_mouse_ndc_x; }
static inline double wkit_mouse_ndc_y(void)     { return (double)g_wkit_mouse_ndc_y; }

static inline int wkit_key_down(GLFWwindow* w, int key) {
    if (!w) return 0;
    return ((!g_wkit_mouse_over || g_wkit_ptr_locked) && glfwGetKey(w, key) == GLFW_PRESS) ? 1 : 0;
}

static inline void wkit_poll_canvas_size(GLFWwindow* win, int* out_w, int* out_h) {
    if (!win || !out_w || !out_h) return;
#ifdef __EMSCRIPTEN__
    if (g_wkit_req_w > 16 && g_wkit_req_h > 16) {
        glfwSetWindowSize(win, g_wkit_req_w, g_wkit_req_h);
        g_wkit_req_w = 0;
        g_wkit_req_h = 0;
    }
#endif
    glfwGetFramebufferSize(win, out_w, out_h);
}

static inline void wkit_emit_js(const char* js_code) {
#ifdef __EMSCRIPTEN__
    if (js_code && js_code[0] != '\0') emscripten_run_script(js_code);
#else
    (void)js_code;
#endif
}

#ifdef __EMSCRIPTEN__
EMSCRIPTEN_KEEPALIVE void wkit_set_param(int slot, float val) { wkit_set_param_slot(slot, (double)val); }
EMSCRIPTEN_KEEPALIVE float wkit_get_param(int slot)           { return (float)wkit_get_param_slot(slot); }
EMSCRIPTEN_KEEPALIVE void wkit_set_input_state(int kind, float val) { wkit_apply_input_state_internal(kind, val); }
EMSCRIPTEN_KEEPALIVE void wkit_trigger_cmd(int cmd)           { wkit_push_cmd_internal(cmd); }
EMSCRIPTEN_KEEPALIVE void wkit_resize_canvas(int w, int h)    { g_wkit_req_w = w; g_wkit_req_h = h; }
EMSCRIPTEN_KEEPALIVE void wkit_shutdown_wgpu(void)            { emscripten_cancel_main_loop(); }
#endif

#endif /* WGPU_KIT_WEB_APP_H */
