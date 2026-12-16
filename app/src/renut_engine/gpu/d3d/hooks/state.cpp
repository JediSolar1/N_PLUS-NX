/**
 * @file    gpu/d3d/hooks/state.cpp
 * @brief   N&B's D3D state calls, hooked with the native ports (d3d_native.h).
 *
 * The render and sampler state setters are the ones N&B's state tables name
 * (D3D::InitializeApiState puts them into every device's dispatch table,
 * which the game's inline SetRenderState / SetSamplerState call through).
 * The rest are D3DDevice_Set* and the CDevice internals that write the ring.
 */
#include "renut_engine/gpu/ssasr_host50.h"  // ssasr-nx (2026-11-26, batch 4)
#include <rex/latched_switch.h>  // port 459
#include <cstring>

#include <rex/hook.h>

#include "renut_engine/gpu/banjo_renut_select.h"
#include <rex/types.h>

#include "renut_engine/gpu/d3d/d3d_native.h"
#include "renut_engine/gpu/guest/guest_memory.h"
#include "renut_engine/gpu/banjo_renut_tuning.h"  // blur-nx (2026-11-10, port 76; its key 213): OcclusionQueriesOn
#include "renut_engine/gpu/log.h"
#include "renut_engine/gpu/render/surfaces.h"  // blur-nx (2026-11-10, port 76; its key 215): NoteSurfaceHeader
#include "renut_engine/gpu/backend/queued.h"  // dmc_devil-nx: FlushDeferredVertices (D3DDevice_EndIndexedVertices_hook)
// Port 395 (Gears-NX): real occlusion queries (renut_occlusion_real)
#include "renut_engine/gpu/backend/backend.h"
#include "renut_engine/gpu/banjo_renut_record.h"  // record::ReportCounter
#include "renut_engine/gpu/backend/render_thread.h"
#include "renut_engine/gpu/backend/video.h"
#include "renut_engine/gpu/guest/command_buffers.h"
#include <atomic>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <plume_render_interface.h>
#if defined(PLUME_DEKO3D)
#include <plume_deko3d.h>
#endif
#include <algorithm>
#include <bit>
#include <chrono>

#include <rex/cvar.h>
#include "renut_engine/gpu/occlusion_count_rule.h"  // port 550 (tested)

// katamari-nx (2026-11-24, the collection screen's columns 2 and 4): the game's viewport and scissor calls as given,
// and what the device holds after each, for a short window.
REXCVAR_DEFINE_INT32(katamari_diag_viewport_log_s, 0, "Katamari/Debug",
                     "Diagnostic: this many seconds after the first SetViewport, log the next "
                     "katamari_diag_viewport_log_count SetViewport / SetScissorRect calls with their arguments and the "
                     "device's viewport and window scissor after each ([vplog]; 0 = off)");
REXCVAR_DEFINE_INT32(katamari_diag_viewport_log_count, 400, "Katamari/Debug",
                     "Diagnostic: how many calls katamari_diag_viewport_log_s logs");
// dmc_devil-nx (527367bb, its D3DDevice_EndVertices_hook; BUGLOG DMC-02): see D3DDevice_EndIndexedVertices_hook.
REXCVAR_DEFINE_BOOL(dmc_end_vertices_flush, true, "Banjo/Enhancements",
                    "dmc_devil-nx: the end of a Begin*Vertices draw (EndIndexedVertices, or XDK 21119's called "
                    "EndVertices, where a port binds the same body) queues the device's deferred draw at once, with "
                    "its vertices and indices as the game has written them, as an ordinary draw is queued at its call "
                    "(on the 360 the inline data is complete in the ring at End). Exact: the device's next hook "
                    "copied the same bytes. "
                    "Inert until a port binds the hook. false: the ring pointer restored only, as before")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

using namespace renut::gpu;

namespace {

// Whether this call is in katamari_diag_viewport_log_s's window (game thread only): from that second for 15 s, calls
// that pass 'wanted' (the full-screen ones are thousands a frame), at most katamari_diag_viewport_log_count.
bool ViewportLogOn(bool wanted = true) {
  static const int32_t at = REXCVAR_GET(katamari_diag_viewport_log_s);
  if (at <= 0) [[likely]]
    return false;
  static const auto start = std::chrono::steady_clock::now();
  static int32_t left = REXCVAR_GET(katamari_diag_viewport_log_count);
  const auto since = std::chrono::steady_clock::now() - start;
  if (!wanted || left <= 0 || since < std::chrono::seconds(at) || since > std::chrono::seconds(at + 15))
    return false;
  --left;
  return true;
}

void ViewportLogAfter(const char *what, u32 device) {
  const native::Device d = native::DeviceAt(device);
  if (!d)
    return;
  const auto f = [&](u32 o) { return std::bit_cast<float>(d.W(o)); };
  const u32 tl = d.W(native::off::WindowScissorTL), br = d.W(native::off::WindowScissorBR);
  RGPU_INFO("[vplog]   after {}: viewport {} {} {} {} | scissor rect {} {} {} {} test {} | window {},{} - {},{} | "
            "vport x {} + {} y {} + {}",
            what, f(0x3160), f(0x3164), f(0x3168), f(0x316C), i32(d.W(0x317C)), i32(d.W(0x3180)), i32(d.W(0x3184)),
            i32(d.W(0x3188)), d.W(0x2E48), tl & 0x7FFF, (tl >> 16) & 0x7FFF, br & 0x7FFF, (br >> 16) & 0x7FFF,
            f(0x2908), f(0x290C), f(0x2910), f(0x2914));
}

template <u32 State>
void SetRenderStateHook(u32 device, u32 value) {
  // ssasr-nx (2026-11-26, batch 4 #11): the state's function at compile time; pgr4-nx (A/B 610): the item from the
  // setter line
  const native::SetterHot &h = native::g_setter_hot;
  if (h.on ? h.fixed_states : ::ssasr::host50::On(11)) {
    native::SetRenderStateFixed<State>(native::DeviceAt(device), value);
    return;
  }
  native::SetRenderState(native::DeviceAt(device), State, value);
}

template <u32 State>
void SetSamplerStateHook(u32 device, u32 sampler, u32 value) {
  const native::SetterHot &h = native::g_setter_hot;  // pgr4-nx (A/B 610)
  if (h.on ? h.fixed_samplers : ::ssasr::host50::On(10)) {  // ssasr-nx (2026-11-26, batch 4 #10)
    native::SetSamplerStateFixed<State>(native::DeviceAt(device), sampler, value);
    return;
  }
  native::SetSamplerState(native::DeviceAt(device), sampler, State, value);
}

template <u32 State>
u32 GetRenderStateHook(u32 device) {
  return native::GetRenderState(native::DeviceAt(device), State);
}

template <u32 State>
u32 GetSamplerStateHook(u32 device, u32 sampler) {
  return native::GetSamplerState(native::DeviceAt(device), sampler, State);
}

// The device's AddRef of a resource it hands out (D3DResource_AddRef,
// resource.cpp).
u32 AddRefResource(u32 resource) {
  return native::AddRefResource(resource);
}

// D3DSurface *GetRenderTarget(D3DDevice*, DWORD Index) [0x82636ED0]
u32 D3DDevice_GetRenderTarget_hook(u32 device, u32 index) {
  const native::Device d = native::DeviceAt(device);
  const u32 surface = d && index < 4 ? d.W(native::off::RenderTargets + index * 4) : 0;
  if (surface)
    AddRefResource(surface);
  return surface;
}

// D3DSurface *GetDepthStencilSurface(D3DDevice*) [0x82636F10]
u32 D3DDevice_GetDepthStencilSurface_hook(u32 device) {
  const native::Device d = native::DeviceAt(device);
  const u32 surface = d ? d.W(native::off::DepthStencil) : 0;
  if (surface)
    AddRefResource(surface);
  return surface;
}

// D3DVertexBuffer *GetStreamSource(D3DDevice*, UINT StreamNumber,
//     UINT *pOffsetInBytes, UINT *pStride) [0x82636E40]: the offset is the
// stream's fetch constant address less the buffer's.
u32 D3DDevice_GetStreamSource_hook(u32 device, u32 stream, mapped_u32 offset, mapped_u32 stride) {
  const native::Device d = native::DeviceAt(device);
  if (!d || stream >= 16)
    return 0;
  const u32 buffer = d.W(native::off::StreamSources + stream * 4);
  u32 bytes = 0;
  if (buffer) {
    const u32 fetch = d.W(native::off::TextureFetch + (95 - stream) * 8);
    bytes = fetch - native::GpuAddress(GuestPtr<const be_u32>(buffer)[6]);
    AddRefResource(buffer);
  }
  if (offset)
    *offset = bytes;
  if (stride)
    *stride = u32(d.B(native::off::StreamStrides + stream)) << 2;
  return buffer;
}

// void D3DDevice_GetViewport(D3DDevice*, D3DVIEWPORT9*) [0x82244B18]
void D3DDevice_GetViewport_hook(u32 device, mapped_u32 viewport) {
  const native::Device d = native::DeviceAt(device);
  if (!d || !viewport)
    return;
  for (u32 i = 0; i < 4; ++i)  // fctidz, the low word
    viewport[i] = u32(native::TruncateToI64(d.F(d3d::kDeviceOffsetViewport + i * 4)));  // dmc_devil-nx: d3d.h's (katamari-nx: 0x3170->0x3160)
  viewport[4] = d.W(d3d::kDeviceOffsetViewport + 16);  // min z, 0x3170 (katamari-nx: 0x3180->0x3170)
  viewport[5] = d.W(d3d::kDeviceOffsetViewport + 20);  // max z, 0x3174 (katamari-nx: 0x3184->0x3174)
}

// void D3DDevice_SetClipPlane(D3DDevice*, DWORD Index, const float *pPlane) [0x826370E8]
void D3DDevice_SetClipPlane_hook(u32 device, u32 index, mapped_u32 plane) {
  native::Device d = native::DeviceAt(device);
  if (!d || !plane || index >= 6)
    return;
  for (u32 i = 0; i < 4; ++i)
    d.SetW(0x2820 + index * 16 + i * 4, plane[i]);
  d.Dirty(4, u64(1) << (54 - index));
}

// void D3DDevice_SetVertexFetchConstant(D3DDevice*, UINT VertexFetchRegister,
//     D3DVertexBuffer*, UINT Offset) [0x82637138]: a vertex fetch slot of the
// 3 in a fetch constant, made a vertex fetch constant first.
void D3DDevice_SetVertexFetchConstant_hook(u32 device, u32 reg, u32 vertex_buffer, u32 offset) {
  native::Device d = native::DeviceAt(device);
  const auto *vb = vertex_buffer ? GuestPtr<const be_u32>(vertex_buffer) : nullptr;
  if (!d || !vb || reg > 0x5F)
    return;
  const u32 slot = (0x5F - reg) / 3;
  const u32 part = (0x5F - reg) - slot * 3;
  const u32 constant = native::off::TextureFetch + slot * 24;
  const u32 type = d.W(constant) & 3;
  if (type == 0 || type == 2)
    std::memset(d.bytes + constant, 0, 24);
  d.TouchRange(constant, 24);  // banjo-nx (2026-10-26, banjo_renut_tags)
  d.SetW(constant, native::Insert(d.W(constant), 1, 0, 2));
  d.Dirty(3, u64(1) << (31 - slot));
  d.SetW(constant + part * 8, native::GpuAddress(u32(vb[6]) + offset));
  d.SetW(constant + part * 8 + 4, native::Insert(u32(vb[7]) - offset, 1, 28, 2));
}

// The boolean and integer shader constants (D3DDevice_Set{Vertex,Pixel}
// ShaderConstant{B,I}): bits from 0x2780 (vertex) / 0x2790 (pixel), a word
// of x, y, z bytes each from 0x27A0 / 0x27E0.
void SetShaderConstantsB(u32 device, u32 base, u32 start, mapped_u32 data, u32 count) {
  native::Device d = native::DeviceAt(device);
  if (!d || !data)
    return;
  // pgr4-nx (2026-12-10, the main game thread's host code): each word's bits gathered and set once (SetW's
  // compare-on-set and mark once a word, not once a bool). The same words, the same marks.
  for (u32 i = 0; i < count;) {
    const u32 first = start & 31;
    const u32 n = std::min<u32>(32 - first, count - i);
    u32 mask = 0, bits = 0;
    for (u32 k = 0; k < n; ++k) {
      mask |= 1u << (first + k);
      bits |= (u32(data[i + k]) & 1) << (first + k);
    }
    const u32 word = base + (start >> 5) * 4;
    d.SetW(word, (d.W(word) & ~mask) | bits);
    i += n;
    start += n;
  }
  d.Dirty(4, u64(1) << 56);
}

void SetShaderConstantsI(u32 device, u32 base, u32 start, mapped_u32 data, u32 count) {
  native::Device d = native::DeviceAt(device);
  if (!d || !data)
    return;
  for (u32 i = 0; i < count; ++i) {
    const u32 x = u32(data[i * 4]) & 0xFF, y = u32(data[i * 4 + 1]) & 0xFF;
    const u32 z = u32(data[i * 4 + 2]) & 0xFF;
    d.SetW(base + (start + i) * 4, (z << 16) | (y << 8) | x);
  }
  d.Dirty(4, u64(1) << 56);
}

// void D3DDevice_SetVertexShaderConstantB(D3DDevice*, UINT StartRegister,
//     const BOOL*, UINT BoolCount) [0x821F0B40], and the others alike.
void D3DDevice_SetVertexShaderConstantB_hook(u32 device, u32 start, mapped_u32 data, u32 count) {
  SetShaderConstantsB(device, 0x2780, start, data, count);
}
void D3DDevice_SetPixelShaderConstantB_hook(u32 device, u32 start, mapped_u32 data, u32 count) {
  SetShaderConstantsB(device, 0x2790, start, data, count);
}
void D3DDevice_SetVertexShaderConstantI_hook(u32 device, u32 start, mapped_u32 data, u32 count) {
  SetShaderConstantsI(device, 0x27A0, start, data, count);
}
void D3DDevice_SetPixelShaderConstantI_hook(u32 device, u32 start, mapped_u32 data, u32 count) {
  SetShaderConstantsI(device, 0x27E0, start, data, count);
}

// void D3DDevice_EndIndexedVertices(D3DDevice*) [0x8263ED90]: the inline end
// of BeginIndexedVertices, back to the ring pointer it saved.
// dmc_devil-nx (527367bb): XDK 21119 ends both Begin*Vertices forms with a called D3DDevice_EndVertices (DmC's
// sub_8253A390, "D3DDevice_EndVertices / EndIndexedVertices"); a port at such an XDK binds this body there:
//   BANJO_RENUT_HOOK(sub_<its address>, D3DDevice_EndIndexedVertices_hook);
// The saved ring pointer is d3d.h's kDeviceOffsetVerticesRingEnd (0x3474 here, the literal before), the one
// BeginVertices / BeginIndexedVertices store, so a port's remap of d3d.h moves both.
void D3DDevice_EndIndexedVertices_hook(u32 device) {
  native::Device d = native::DeviceAt(device);
  if (d)
    d.SetW(native::off::Ring, d.W(d3d::kDeviceOffsetVerticesRingEnd));  // katamari-nx: 0x3484->0x3474
  // dmc_devil-nx (dmc_end_vertices_flush): the draw's data is complete here; queued now rather than at the device's
  // next hook (the same bytes: the game writes a Begin*Vertices draw's data only between Begin and End).
  static std::atomic<int8_t> flush_latch{0};  // port 459: latched without a guard
  const bool flush = ::rex::LatchedFlag(flush_latch, [&] { return bool(REXCVAR_GET(dmc_end_vertices_flush)); });
  if (flush && d)
    FlushDeferredVertices(device);
}

// void D3DDevice_SetTexture(D3DDevice*, DWORD Sampler, D3DBaseTexture*,
//     UINT64 PendingMask3) [0x821FE558]; the mask is the sampler's fetch
// constant bit, which the port derives from Sampler.
void D3DDevice_SetTexture_hook(u32 device, u32 sampler, u32 texture) {
  namespace h50 = ::ssasr::host50;
  if (h50::CensusOn()) [[unlikely]] {  // ssasr-nx (2026-11-26, batch 4 #50, #8): its time, and whether it changed anything
    const native::Device d = native::DeviceAt(device);
    const uint64_t before = d ? native::g_touch[d.slot].chunks : 0;
    if (d)
      native::g_touch[d.slot].chunks = 0;
    const uint64_t t0 = h50::Ticks();
    native::SetTexture(d, sampler, texture);
    h50::Add(h50::kTextureTicks, h50::Ticks() - t0);
    h50::Add(h50::kTextureCalls);
    if (d) {
      if (!native::g_touch[d.slot].chunks)
        h50::Add(h50::kTextureSame);
      native::g_touch[d.slot].chunks |= before;
    }
    return;
  }
  native::SetTexture(native::DeviceAt(device), sampler, texture);
}

// void D3DDevice_SetStreamSource(D3DDevice*, UINT StreamNumber, D3DVertexBuffer*,
//     UINT OffsetInBytes, UINT Stride, UINT64 PendingMask3) [0x821F9438]
void D3DDevice_SetStreamSource_hook(u32 device, u32 stream, u32 vertex_buffer, u32 offset,
                                    u32 stride) {
  namespace h50 = ::ssasr::host50;
  if (h50::CensusOn()) [[unlikely]] {  // ssasr-nx (2026-11-26, batch 4 #50, #12)
    const native::Device d = native::DeviceAt(device);
    const uint64_t before = d ? native::g_touch[d.slot].chunks : 0;
    if (d)
      native::g_touch[d.slot].chunks = 0;
    const uint64_t t0 = h50::Ticks();
    native::SetStreamSource(d, stream, vertex_buffer, offset, stride);
    h50::Add(h50::kStreamTicks, h50::Ticks() - t0);
    h50::Add(h50::kStreamCalls);
    if (d) {
      if (!native::g_touch[d.slot].chunks)
        h50::Add(h50::kStreamSame);
      native::g_touch[d.slot].chunks |= before;
    }
    return;
  }
  native::SetStreamSource(native::DeviceAt(device), stream, vertex_buffer, offset, stride);
}

// void D3DDevice_SetIndices(D3DDevice*, D3DIndexBuffer*) [0x821DE438]
void D3DDevice_SetIndices_hook(u32 device, u32 index_buffer) {
  native::SetIndices(native::DeviceAt(device), index_buffer);
}

// void D3DDevice_SetVertexDeclaration(D3DDevice*, D3DVertexDeclaration*) [0x821D5060]
void D3DDevice_SetVertexDeclaration_hook(u32 device, u32 declaration) {
  native::SetVertexDeclaration(native::DeviceAt(device), declaration);
}

// void D3DDevice_SetViewport(D3DDevice*, const D3DVIEWPORT9*) [0x821F2090]
void D3DDevice_SetViewport_hook(u32 device, u32 viewport) {
  static std::atomic<int8_t> vplog_latch{0};  // port 459: latched without a guard
  const bool vplog = ::rex::LatchedFlag(vplog_latch, [&] { return bool(REXCVAR_GET(katamari_diag_viewport_log_s) > 0); });
  const auto *v = vplog ? GuestPtr<const be_u32>(viewport) : nullptr;
  if (v && ViewportLogOn(u32(v[2]) <= 300 || u32(v[3]) <= 300)) [[unlikely]] {
      RGPU_INFO("[vplog] SetViewport(struct {:08X}): {} {} {} {} z {} {}", viewport, u32(v[0]), u32(v[1]), u32(v[2]),
                u32(v[3]), std::bit_cast<float>(u32(v[4])), std::bit_cast<float>(u32(v[5])));
    native::SetViewport(native::DeviceAt(device), viewport);
    ViewportLogAfter("SetViewport", device);
    return;
  }
  native::SetViewport(native::DeviceAt(device), viewport);
}

// void D3D::SetViewport(D3DDevice*, float X, float Y, float Width, float Height,
//     float MinZ, float MaxZ) [0x821F2110]
void D3D_SetViewport_hook(u32 device, float x, float y, float width, float height, float min_z,
                          float max_z) {
  static std::atomic<int8_t> vplog_latch{0};  // port 459: latched without a guard
  const bool vplog = ::rex::LatchedFlag(vplog_latch, [&] { return bool(REXCVAR_GET(katamari_diag_viewport_log_s) > 0); });
  if (vplog && ViewportLogOn(width <= 300.0f || height <= 300.0f)) [[unlikely]] {
    RGPU_INFO("[vplog] D3D::SetViewport(floats): {} {} {} {} z {} {}", x, y, width, height, min_z, max_z);
    native::SetViewport(native::DeviceAt(device), x, y, width, height, min_z, max_z);
    ViewportLogAfter("D3D::SetViewport", device);
    return;
  }
  native::SetViewport(native::DeviceAt(device), x, y, width, height, min_z, max_z);
}

// void D3DDevice_SetScissorRect(D3DDevice*, const RECT*) [0x821F2368]
void D3DDevice_SetScissorRect_hook(u32 device, mapped_u32 rect) {
  if (!rect)
    return;
  static std::atomic<int8_t> vplog_latch{0};  // port 459: latched without a guard
  const bool vplog = ::rex::LatchedFlag(vplog_latch, [&] { return bool(REXCVAR_GET(katamari_diag_viewport_log_s) > 0); });
  const bool log = vplog && ViewportLogOn(!(u32(rect[0]) == 0 && u32(rect[1]) == 0 &&
                                            ((u32(rect[2]) == 65535 && u32(rect[3]) == 65535) ||
                                             (u32(rect[2]) == 1280 && u32(rect[3]) == 720))));
  if (log) [[unlikely]]
    RGPU_INFO("[vplog] SetScissorRect: {} {} {} {}", i32(u32(rect[0])), i32(u32(rect[1])), i32(u32(rect[2])),
              i32(u32(rect[3])));
  native::SetScissorRect(native::DeviceAt(device), i32(u32(rect[0])), i32(u32(rect[1])),
                         i32(u32(rect[2])), i32(u32(rect[3])));
  if (log) [[unlikely]]
    ViewportLogAfter("SetScissorRect", device);
}

// void D3D::SetSurfaceClip(CDevice*, int, int, int, int) [0x821F2460]: the
// window scissor and per-tile clip packets, nothing else.
void D3D_SetSurfaceClip_hook(u32 /*device*/, u32, u32, u32, u32) {}

// void D3DDevice_SetRenderTarget(D3DDevice*, DWORD Index, D3DSurface*) [0x82248BD0]
void D3DDevice_SetRenderTarget_hook(u32 device, u32 index, u32 surface) {
  NoteSurfaceHeader(surface);  // blur-nx (2026-11-10, port 76; its key 215: blur_renut_stack_surface_headers)
  native::SetRenderTarget(native::DeviceAt(device), index, surface);
}

// void D3DDevice_SetDepthStencilSurface(D3DDevice*, D3DSurface*) [0x82248FB0]
void D3DDevice_SetDepthStencilSurface_hook(u32 device, u32 surface) {
  NoteSurfaceHeader(surface);  // blur-nx (2026-11-10, port 76; its key 215: blur_renut_stack_surface_headers)
  native::SetDepthStencilSurface(native::DeviceAt(device), surface);
}

// void D3D::SetSurfaceInfo(CDevice*, D3DSurface*) [0x82248F20]
void D3D_SetSurfaceInfo_hook(u32 device, u32 surface) {
  native::SetSurfaceInfo(native::DeviceAt(device), surface);
}

// void D3DDevice_SetPredication(D3DDevice*, DWORD PredicationMask) [0x821F9A48]
void D3DDevice_SetPredication_hook(u32 device, u32 mask) {
  native::SetPredication(native::DeviceAt(device), mask);
}

// void D3DDevice_SetCommandBufferPredication(D3DDevice*, DWORD TilePredication,
//     DWORD RunPredication) [0x826411C0]
void D3DDevice_SetCommandBufferPredication_hook(u32 device, u32 tile_predication,
                                                u32 run_predication) {
  native::SetCommandBufferPredication(native::DeviceAt(device), tile_predication,
                                      run_predication);
}

// void D3DDevice_SetShaderGPRAllocation(D3DDevice*, DWORD Flags,
//     DWORD VertexShaderCount, DWORD PixelShaderCount) [0x821EFD38]
void D3DDevice_SetShaderGPRAllocation_hook(u32 device, u32 flags, u32 vertex_count,
                                           u32 pixel_count) {
  native::SetShaderGPRAllocation(native::DeviceAt(device), flags, vertex_count, pixel_count);
}

// void D3D::CleanupGprAllocationSetup(CDevice*) [0x82637208]
void D3D_CleanupGprAllocationSetup_hook(u32 device) {
  native::CleanupGprAllocationSetup(native::DeviceAt(device));
}

// void D3DDevice_SetScreenExtentQueryMode(D3DDevice*, D3DSCREENEXTENTQUERYMODE)
// [0x826414C0]
void D3DDevice_SetScreenExtentQueryMode_hook(u32 device, u32 mode) {
  native::SetScreenExtentQueryMode(native::DeviceAt(device), mode);
}

// void D3DDevice_UnsetAll(D3DDevice*) [0x82634C10]
void D3DDevice_UnsetAll_hook(u32 device) {
  native::UnsetAll(native::DeviceAt(device));
}

// void D3D::ResetAllState(CDevice*, BOOL) [0x82255C98]
void D3D_ResetAllState_hook(u32 device, u32 /*skip_packets*/) {
  native::ResetAllState(native::DeviceAt(device));
}

// void D3D::InvalidateConstants(D3DDevice*) [0x82634B90]
void D3D_InvalidateConstants_hook(u32 device) {
  native::InvalidateConstants(native::DeviceAt(device));
}

// void D3DDevice_BlockUntilIdle(D3DDevice*) [0x82640010] (IDA: the second
// D3D::InvalidateConstants): waits for the device's current fence (N&B calls
// it before releasing a device).
void D3DDevice_BlockUntilIdle_hook(u32 device) {
  native::InvalidateConstantsAndWait(native::DeviceAt(device));
}

} // namespace

// blur-nx (2026-11-10/11, port 76; its key 213: blur_renut_occlusion_queries): D3DQuery_GetData's answer. Renut runs no
// GPU packets, so the counts an occlusion query waits for never come: under Renut, Issue(END) leaves the sample blocks
// as they were (zeros, then whatever the memory held) and GetData said "not ready" to every query for ever, so whatever
// a game hides by a query was never drawn (Blur's light glows, the tail lights' red glow). AnswerOcclusionQuery, called
// before the game's own GetData runs, writes into every block of an issued occlusion query what the reference's GPU
// writes at the ZPASS event (the SDK's command_processor.cpp, ExecutePacketType3_EVENT_WRITE_ZPD): the block zeroed,
// Total_A and ZPass_A = 1000 samples passed (little-endian, as the GPU writes them), and clears the issue's fence word,
// which GetData compares with the GPU's read pointer: the counts are in.
// The query object as XDK 2.0.11164's GetData reads it (blur-nx, sub_8224CD70; D3DQuery_Issue is sub_8224CAE8, the two
// functions holding the 0xFFFFFEED sentinel): type 9 (occlusion) at +4, issued (bit 0x40) in the byte at +20, the fence
// at +24, up to 30 sample-block pointers from +28 and their number at +148, 64-byte blocks (END counts at +0, BEGIN at
// +32). A game at another XDK checks its own GetData against this before it registers it.
// Not hooked in the base: Beautiful Katamari's XDK 2.0.5632 image links no D3DQuery_Issue / GetData (no instruction or
// data word of it holds 0xFFFFFEED). A game whose image has GetData adds RENUT_D3DQUERY_GETDATA_HOOK(sub_<address>) to
// the hook list below (or calls AnswerOcclusionQuery from a GetData hook of its own), and runs post-codegen again
// (tools/post_codegen.py: direct_calls.py --redo) so GetData's callers go through the hooked entry.
namespace renut::gpu::native {
namespace {
constexpr u32 kQueryFakeSamples = 1000;  // the SDK's query_occlusion_fake_sample_count
u32 QueryBe(const u8 *p) { return u32(p[0]) << 24 | u32(p[1]) << 16 | u32(p[2]) << 8 | u32(p[3]); }
void QueryLe(u8 *p, u32 v) {
  p[0] = u8(v);
  p[1] = u8(v >> 8);
  p[2] = u8(v >> 16);
  p[3] = u8(v >> 24);
}
}  // namespace

// blur-nx (2026-11-11, port 76; its key 213): a query block's physical address as the game's GetData forms it from a
// pointer at query +28: (p & 0x1FFFFFFF) + (((p >> 20) + 0x200) & 0x1000), read through the 0xC0000000 mapping. A
// pointer in the 0xE0000000 range (Blur's blocks: E6D8DFC0) is a page further on (the console's 4 KB offset of that
// range). Answers written at the pointer's own page were never read: GetData read the sentinel there and said not ready.
u32 QueryBlockPhysical(u32 p) { return (p & 0x1FFFFFFFu) + ((((p >> 20) + 0x200u) & 0x1000u)); }

// Port 395 (Gears-NX, StevensND/Gears-NX 1.0.0, 2026-11-20; renut_occlusion_real, off): real occlusion queries. A game
// that culls by occlusion queries (Gears' UE3 culls nearly everything it draws by them) read "1000 samples passed" for
// every one, so nothing behind a wall was ever culled. With this on (deko3d), the game's D3DQuery_Issue (a port's
// RENUT_D3DQUERY_ISSUE_HOOK) puts a samples-passed report of the GPU (DkCounter_SamplesPassed) into the render
// thread's stream at BEGIN and END, in order with the draws, into a ring of report pairs; AnswerOcclusionQuery (the
// port's RENUT_D3DQUERY_GETDATA_HOOK, blur_renut_occlusion_queries on) answers END minus BEGIN once the GPU has written
// both (each report's timestamp word, zeroed when its pair is handed out, no longer 0), and 1000 until then, as before:
// never a wait (UE3 spins on GetData until it is ready, so a query the GPU has not run yet reads visible instead of
// stalling the game on the GPU). Gears' console: 442,000 -> 317,000-335,000 draws a 10 s, GPU 28.5 -> 24.1 ms, render
// thread 23.2 -> 16.4 ms, 23 -> 26-27 fps; a picture change only in that culled primitives are not drawn, as on the 360.
// The query object's layout (the type at +4, the issued state, the fence, the blocks and their count) is the XDK's:
// this file's is Blur's XDK; Gears' 2.0.3529 had to change AnswerOcclusionQuery's offsets (its docs/gears-notes.md).
REXCVAR_DEFINE_BOOL(renut_occlusion_real, false, "Banjo/Renut",
                    "deko3d, with blur_renut_occlusion_queries and a port's D3DQuery_Issue and GetData hooks: occlusion "
                    "queries answered with the GPU's real count of samples passed when it is in by the time the game "
                    "asks (visible until then): primitives behind walls culled as on the 360 (Gears-NX: 23 -> 26-27 "
                    "fps). false: every query reads 1000 samples passed, as before")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

namespace {
constexpr u32 kOcclusionPairs = 4096;  // ~100 queries a frame: a pair is handed out again ~40 frames later
// Port 550 (fnxf_xiii-2, renut_edram_stencil): report pairs of the renderer's own draws inside an open query, after the
// query pairs in the same pool (OcclusionExcludeBeginLocked); a query pair keeps up to kExclusionsPerPair of them.
constexpr u32 kExcludePairs = 64, kExclusionsPerPair = 4;
std::unique_ptr<plume::RenderQueryPool> g_occlusion_pool;           // render thread
std::atomic<const volatile uint64_t *> g_occlusion_words{nullptr};  // its memory (CPU uncached), 2 words a report
std::atomic<bool> g_occlusion_pool_asked{false};
std::mutex g_occlusion_mutex;
struct OcclusionPair {
  u32 pair = 0;
  bool ended = false;
  // pgr3-nx (2026-12-01, OcclusionLatest): the ended pairs this query object had before, newest first. A game that
  // issues the same query every frame and reads it before issuing it again (PGR3's sun glare) would never find its
  // newest pair in: under Renut the render thread and the GPU run a frame or two behind the game.
  u32 older[3] = {};
  u32 older_count = 0;
  uint64_t begun_ns = 0;  // pgr3-nx: when the newest pair's BEGIN was issued (steady clock), for OcclusionLatest
};
std::unordered_map<u32, OcclusionPair> g_occlusion_queries;  // by query object; g_occlusion_mutex
u32 g_occlusion_next = 0;
std::atomic<uint64_t> g_occlusion_counts[4];  // answered with a count above 0, with 0, not in yet, without a pair
// pgr3-nx (2026-12-01): host samples per guest sample of each pair's draws (the render thread's
// g_occlusion_draw_ratio at its END; 0: no draw between, taken as 1).
std::atomic<float> g_occlusion_ratio[kOcclusionPairs];
// Port 550: each query pair's exclusions (the renderer's own draws while it was open: indices into the exclusion pairs);
// g_occlusion_mutex. Render thread: the open pair and the next exclusion pair.
struct OcclusionExclusions {
  u32 slot[kExclusionsPerPair] = {};
  u32 count = 0;
};
OcclusionExclusions g_occlusion_excl[kOcclusionPairs];
u32 g_occlusion_open_pair = UINT32_MAX;
u32 g_occlusion_excl_next = 0;
int32_t g_occlusion_excl_pending = -1;  // the exclusion pair begun and not ended (-1: none)
}  // namespace
bool g_occlusion_query_open = false;  // render thread: between a BEGIN and its END (draw.cpp keeps such draws)
float g_occlusion_draw_ratio = 0.0f;  // render thread: render/draw.cpp's BindTargets, inside a query (pgr3-nx)

bool RealOcclusionOn() {
#if defined(PLUME_DEKO3D)
  static const bool on = REXCVAR_GET(renut_occlusion_real) && IsDeko3D() && banjo::renut_gpu::OcclusionQueriesOn();
  return on;
#else
  return false;
#endif
}

namespace {
void OcclusionReportLocked(u32 index) {
#if defined(PLUME_DEKO3D)
  VideoState &s = State();
  // Through the record wrapper: with the deko3d command stage (port 251) the list is the stage's proxy (plume's own call
  // on it aborted deko3d at the first query in Gears-NX).
  if (s.command_list && g_occlusion_pool)
    banjo::renut_gpu::record::ReportCounter(s.command_list, g_occlusion_pool.get(), index, 2);  // DkCounter_SamplesPassed
#else
  (void)index;
#endif
}
}  // namespace

// D3DQuery_Issue(query, flags), on the game's thread, after the game's own: BEGIN (flags bit 2) hands the query a pair
// and queues its first report, END (bit 1) its second; the draws between went into the stream in between (the deferred
// Begin*Vertices ones are flushed first).
void NoteOcclusionIssue(u32 query, u32 flags) {
  if (!RealOcclusionOn())
    return;
  const u8 *q = GuestPtr<u8>(query);
  if (!q || QueryBe(q + 4) != 9 || !(flags & 3))
    return;
  const u32 device_va = QueryBe(q);
  if (IsRecordingCommandBuffer(device_va))
    return;
  const volatile uint64_t *words = g_occlusion_words.load(std::memory_order_acquire);
  if (!words) {
    if (!g_occlusion_pool_asked.exchange(true)) {
      render_thread::Queue([] {
        VideoState &s = State();
        g_occlusion_pool = s.device ? s.device->createQueryPool((kOcclusionPairs + kExcludePairs) * 2) : nullptr;
#if defined(PLUME_DEKO3D)
        if (g_occlusion_pool)
          g_occlusion_words.store(plume::Deko3DQueryPoolWords(g_occlusion_pool.get()), std::memory_order_release);
#endif
        RGPU_INFO("[renut] occlusion queries: a ring of {} report pairs {} (renut_occlusion_real)", kOcclusionPairs,
                  g_occlusion_pool ? "made" : "NOT made");
      });
    }
    return;
  }
  FlushDeferredVertices(device_va);
  u32 index;
  {
    std::lock_guard lock(g_occlusion_mutex);
    if (flags & 2) {  // BEGIN
      const u32 pair = g_occlusion_next++ % kOcclusionPairs;
      auto *w = const_cast<uint64_t *>(words) + size_t(pair) * 4;  // both reports' value and timestamp words
      w[0] = w[1] = w[2] = w[3] = 0;
      OcclusionPair next{pair, false};
      next.begun_ns = uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                   std::chrono::steady_clock::now().time_since_epoch()).count());
      // pgr3-nx (2026-12-01): the query's earlier pairs kept, newest first (OcclusionLatest); OcclusionSamples (Gears)
      // reads only the newest, as before.
      if (const auto it = g_occlusion_queries.find(query); it != g_occlusion_queries.end()) {
        const OcclusionPair &was = it->second;
        if (was.ended)
          next.older[next.older_count++] = was.pair;
        for (u32 i = 0; i < was.older_count && next.older_count < 3; ++i)
          next.older[next.older_count++] = was.older[i];
      }
      g_occlusion_queries[query] = next;
      g_occlusion_excl[pair].count = 0;  // port 550: the pair's exclusions start again
      index = pair * 2;
    } else {  // END
      const auto it = g_occlusion_queries.find(query);
      if (it == g_occlusion_queries.end() || it->second.ended)
        return;
      it->second.ended = true;
      index = it->second.pair * 2 + 1;
    }
  }
  const bool begin = (flags & 2) != 0;
  render_thread::Queue([index, begin] {
    OcclusionReportLocked(index);
    // pgr3-nx (2026-12-01): the units of the pair's count, from the targets its draws went to (BindTargets).
    if (begin)
      g_occlusion_draw_ratio = 0.0f;
    else
      g_occlusion_ratio[index / 2].store(g_occlusion_draw_ratio, std::memory_order_release);
    g_occlusion_query_open = begin;
    g_occlusion_open_pair = begin ? index / 2 : UINT32_MAX;  // port 550: the pair the renderer's own draws are taken off
  });
}

// Port 550 (fnxf_xiii-2, renut_edram_stencil; gpu/occlusion_count_rule.h): the renderer's own samples inside a query
// pair (its exclusions' report pairs); false while any of them is not written yet.
bool PairOwnSamples(u32 pair, const volatile uint64_t *words, uint64_t &own) {
  own = 0;
  OcclusionExclusions excl;
  {
    std::lock_guard lock(g_occlusion_mutex);
    excl = g_occlusion_excl[pair % kOcclusionPairs];
  }
  for (u32 i = 0; i < excl.count && i < kExclusionsPerPair; ++i) {
    const volatile uint64_t *w = words + size_t(kOcclusionPairs + excl.slot[i] % kExcludePairs) * 4;
    if (!w[1] || !w[3])
      return false;
    own += OcclusionOwnSamples(w[0], w[2]);
  }
  return true;
}

// Port 550 (renut_edram_stencil, render/draw.cpp EdramStencilFromColourLocked): render thread, State().mutex held. The
// renderer's own draws between these two, while a game query is open, are kept out of its count: a pair of reports of
// their own around them, taken off the query's when it is answered. Nothing while no query is open.
void OcclusionExcludeBeginLocked() {
  g_occlusion_excl_pending = -1;
  if (!RealOcclusionOn() || !g_occlusion_query_open || g_occlusion_open_pair >= kOcclusionPairs)
    return;
  const volatile uint64_t *words = g_occlusion_words.load(std::memory_order_acquire);
  if (!words)
    return;
  const u32 e = g_occlusion_excl_next++ % kExcludePairs;
  auto *w = const_cast<uint64_t *>(words) + size_t(kOcclusionPairs + e) * 4;
  w[0] = w[1] = w[2] = w[3] = 0;
  OcclusionReportLocked((kOcclusionPairs + e) * 2);
  g_occlusion_excl_pending = int32_t(e);
}

void OcclusionExcludeEndLocked() {
  if (g_occlusion_excl_pending < 0)
    return;
  const u32 e = u32(g_occlusion_excl_pending);
  g_occlusion_excl_pending = -1;
  OcclusionReportLocked((kOcclusionPairs + e) * 2 + 1);
  if (g_occlusion_open_pair >= kOcclusionPairs)
    return;
  std::lock_guard lock(g_occlusion_mutex);
  OcclusionExclusions &x = g_occlusion_excl[g_occlusion_open_pair];
  if (x.count < kExclusionsPerPair) {
    x.slot[x.count++] = e;
  } else {
    static std::atomic<bool> told{false};
    if (!told.exchange(true))
      RGPU_INFO("[renut] occlusion queries: more than {} renderer draws in one query: the rest counted as the game's "
                "(renut_edram_stencil)", kExclusionsPerPair);
  }
}

// pgr3-nx (2026-12-01, the user: "please fix the sun glare"; renut_occlusion_real): the newest of a query object's
// pairs (its last BEGIN / END, then up to three before it) that the GPU has written both reports of, its count in
// guest samples (divided by g_occlusion_ratio: the render scale squared and the host's samples per pixel over the
// guest's). Unlike OcclusionSamples (Gears: the newest pair or visible), a game reading a query each frame before it
// issues it again gets a count a frame or two old.
// The answer (d3d_native.h OcclusionAnswer): kOcclusionIn with the count; kOcclusionPending while the query was issued
// under a second ago and no pair is in (a GetData hook answers "not ready", S_FALSE, as the console's D3D does while its
// GPU has not written the counts); kOcclusionNever for a query never issued (the console's GetData then sums blocks
// holding no counts: S_OK, 0 samples; PGR3's glare issues a query only after a GetData that said S_OK, so answering
// S_FALSE there stopped every glare query for good: Ryujinx run ryuglare4); kOcclusionStale when it has been pending
// for a second (a GPU that writes no reports: the hook answers as without real queries); kOcclusionOff.
int OcclusionLatest(u32 query, u32 &samples) {
  if (!RealOcclusionOn())
    return kOcclusionOff;
  const volatile uint64_t *words = g_occlusion_words.load(std::memory_order_acquire);
  if (!words)
    return kOcclusionNever;  // the pool is being made: its first query is issued after this answer
  u32 pairs[4];
  u32 count = 0;
  bool known = false;
  uint64_t begun_ns = 0;
  {
    std::lock_guard lock(g_occlusion_mutex);
    const auto it = g_occlusion_queries.find(query);
    if (it != g_occlusion_queries.end()) {
      known = true;
      begun_ns = it->second.begun_ns;
      if (it->second.ended)
        pairs[count++] = it->second.pair;
      for (u32 i = 0; i < it->second.older_count; ++i)
        pairs[count++] = it->second.older[i];
    }
  }
  bool in = false;
  for (u32 i = 0; i < count && !in; ++i) {
    const volatile uint64_t *w = words + size_t(pairs[i]) * 4;
    if (!w[1] || !w[3])
      continue;
    const uint64_t a = w[0], b = w[2];
    if (b < a)
      continue;
    uint64_t own = 0;  // port 550: the renderer's own draws inside it
    if (!PairOwnSamples(pairs[i], words, own))
      continue;
    float ratio = g_occlusion_ratio[pairs[i]].load(std::memory_order_acquire);
    if (!(ratio > 0.0f))
      ratio = 1.0f;
    samples = u32(std::min(double(OcclusionGameSamples(a, b, own)) / double(ratio) + 0.5, double(0xFFFFFFFFu)));
    g_occlusion_counts[samples ? 0 : 1].fetch_add(1, std::memory_order_relaxed);
    in = true;
  }
  int answer = kOcclusionIn;
  if (!in) {
    const uint64_t now_ns = uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                         std::chrono::steady_clock::now().time_since_epoch()).count());
    answer = !known ? kOcclusionNever : now_ns - begun_ns < 1'000'000'000ull ? kOcclusionPending : kOcclusionStale;
    g_occlusion_counts[answer == kOcclusionPending ? 2 : 3].fetch_add(1, std::memory_order_relaxed);
  }
  static std::atomic<uint32_t> calls{0};
  const uint32_t n = calls.fetch_add(1, std::memory_order_relaxed) + 1;
  if (n <= 4 || n % 2000 == 0)
    RGPU_INFO("[renut] occlusion queries (renut_occlusion_real, OcclusionLatest), so far: {} with the GPU's count ({} "
              "of them 0 samples), {} not in yet, {} never issued or stale; this one {:08X}: {}",
              g_occlusion_counts[0].load() + g_occlusion_counts[1].load(), g_occlusion_counts[1].load(),
              g_occlusion_counts[2].load(), g_occlusion_counts[3].load(), query,
              in ? fmt::format("{} samples", samples)
                 : std::string(answer == kOcclusionPending ? "not in yet"
                               : answer == kOcclusionNever ? "never issued" : "stale"));
  return answer;
}

// The samples GetData reads for an issued query: the GPU's count once both reports are in, else the fallback.
u32 OcclusionSamples(u32 query, u32 fallback) {
  if (!RealOcclusionOn())
    return fallback;
  const volatile uint64_t *words = g_occlusion_words.load(std::memory_order_acquire);
  u32 pair = 0;
  bool have = false;
  {
    std::lock_guard lock(g_occlusion_mutex);
    const auto it = g_occlusion_queries.find(query);
    if (it != g_occlusion_queries.end() && it->second.ended) {
      pair = it->second.pair;
      have = true;
    }
  }
  u32 samples = fallback;
  if (!have || !words) {
    g_occlusion_counts[3].fetch_add(1, std::memory_order_relaxed);
  } else {
    const volatile uint64_t *w = words + size_t(pair) * 4;
    uint64_t own = 0;  // port 550: the renderer's own draws inside it
    if (w[1] && w[3] && PairOwnSamples(pair, words, own)) {
      const uint64_t a = w[0], b = w[2];
      samples = b >= a ? u32(std::min<uint64_t>(OcclusionGameSamples(a, b, own), 0xFFFFFFFFull)) : fallback;
      g_occlusion_counts[samples ? 0 : 1].fetch_add(1, std::memory_order_relaxed);
    } else {
      g_occlusion_counts[2].fetch_add(1, std::memory_order_relaxed);
    }
  }
  static std::atomic<uint32_t> calls{0};
  if ((calls.fetch_add(1, std::memory_order_relaxed) + 1) % 5000 == 0)
    RGPU_INFO("[renut] occlusion queries (renut_occlusion_real), so far: {} answered with the GPU's count ({} of them 0 "
              "samples: culled), {} not in yet (visible), {} without a pair (visible)",
              g_occlusion_counts[0].load() + g_occlusion_counts[1].load(), g_occlusion_counts[1].load(),
              g_occlusion_counts[2].load(), g_occlusion_counts[3].load());
  return samples;
}

bool AnswerOcclusionQuery(u32 query) {
  if (!banjo::renut_gpu::OcclusionQueriesOn())
    return false;
  u8 *q = GuestPtr<u8>(query);
  if (!q || QueryBe(q + 4) != 9 || !(q[20] & 0x40))
    return false;
  const u32 blocks = std::min<u32>(QueryBe(q + 148), 30);
  // Port 395 (Gears-NX): the GPU's count in the first block and 0 in the rest with renut_occlusion_real; off, 1000 in
  // every block, as before.
  const bool real = RealOcclusionOn();
  u32 samples = real ? OcclusionSamples(query, kQueryFakeSamples) : kQueryFakeSamples;
  bool answered = false;
  for (u32 i = 0; i < blocks; ++i) {
    const u32 pointer = QueryBe(q + 28 + 4 * i);
    if (!pointer)
      continue;
    // Every issued query, not only blocks holding the sentinel (under Renut they hold zeros or leftover memory): the
    // reference's answer for every query is 1000 passed.
    u8 *block = GuestPhysicalPtr<u8>(QueryBlockPhysical(pointer));
    std::memset(block, 0, 64);
    QueryLe(block + 0, samples);   // Total_A
    QueryLe(block + 16, samples);  // ZPass_A
    if (real)
      samples = 0;  // port 395: the later blocks add nothing (the count is the first block's)
    answered = true;
  }
  if (answered) {
    std::memset(q + 24, 0, 4);
    static uint32_t logged = 0;
    if (logged++ < 4)
      RGPU_INFO("[renut] occlusion query {:08X}: {} block(s) answered with {} samples passed, as the reference's GPU "
                "does (blur_renut_occlusion_queries)", query, blocks, kQueryFakeSamples);
  }
  return answered;
}
}  // namespace renut::gpu::native

// blur-nx (2026-11-10/11, port 76; its key 213): D3DQuery_GetData(query, data, size, flags) at the game's own address:
// the answer above, then the game's GetData (its __imp__), whose result the game gets. Under the emulated renderer the
// game's GetData alone (BANJO_RENUT_HOOK). One line in the hook list: RENUT_D3DQUERY_GETDATA_HOOK(sub_8224CD70);
// (blur-nx's address; the base registers none, see AnswerOcclusionQuery).
#define RENUT_D3DQUERY_GETDATA_HOOK(subroutine)                                                                   \
  REX_IMPORT(__imp__##subroutine, renut_query_get_data_original_##subroutine, u32(u32, u32, u32, u32));          \
  static u32 renut_query_get_data_##subroutine(u32 query, u32 data, u32 size, u32 flags) {                        \
    ::renut::gpu::native::AnswerOcclusionQuery(query);                                                            \
    return renut_query_get_data_original_##subroutine(query, data, size, flags);                                  \
  }                                                                                                               \
  BANJO_RENUT_HOOK(subroutine, renut_query_get_data_##subroutine)

// Port 395 (Gears-NX; renut_occlusion_real): a port's D3DQuery_Issue (the device at query +0, flags bit 2 BEGIN, bit 1
// END), the game's own first, then the query's report into the render thread's stream. One line in the hook list:
// RENUT_D3DQUERY_ISSUE_HOOK(sub_82242AC0); (Gears' address; the base registers none).
#define RENUT_D3DQUERY_ISSUE_HOOK(subroutine)                                                                     \
  REX_IMPORT(__imp__##subroutine, renut_query_issue_original_##subroutine, void(u32, u32));                       \
  static void renut_query_issue_##subroutine(u32 query, u32 flags) {                                              \
    renut_query_issue_original_##subroutine(query, flags);                                                        \
    ::renut::gpu::native::NoteOcclusionIssue(query, flags);                                                       \
  }                                                                                                               \
  BANJO_RENUT_HOOK(subroutine, renut_query_issue_##subroutine)

// Port 629 (nier-nx dc28b744, 2026-12-08; LoLrD/nier-nx): the XDK's D3DDevice_GpuLoadShaderConstantF4Pointer(device,
// pixel, start, count, constant buffer, offset in vectors) loads a shader's float constants from a constant buffer by a
// LOAD_ALU_CONSTANT packet the game's own code writes into its ring, past every SetShaderConstantF: Renut never saw them
// (NieR's sky, many of its materials and every effect pass drew with the constants before). At the game's own address the
// constants are copied from the buffer (its data address at +24, as a vertex buffer's) into the device's m_Constants and
// their groups marked in m_Pending, as SetVertexShaderConstantF / SetPixelShaderConstantF do. Hardened: at most 256
// registers, the device, the buffer and its data checked. renut_gpu_load_shader_constants = false: the game's own
// function, as before. One line in the hook list: RENUT_GPU_LOAD_SHADER_CONSTANTS_HOOK(sub_8260C7D0); (NieR's address;
// the base registers none: Katamari does not call it).
REXCVAR_DEFINE_BOOL(renut_gpu_load_shader_constants, true, "Renut",
                    "A port's D3DDevice_GpuLoadShaderConstantF4Pointer (RENUT_GPU_LOAD_SHADER_CONSTANTS_HOOK) copies "
                    "the constants into the device as SetShaderConstantF does (nier-nx). false: the game's own "
                    "function, whose ring packet Renut does not read")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);
namespace renut::gpu::native {
bool GpuLoadShaderConstantsOn() {
  static const bool on = REXCVAR_GET(renut_gpu_load_shader_constants);
  return on;
}
void GpuLoadShaderConstantF4Pointer(u32 device_va, u32 pixel, u32 start, u32 count, u32 buffer_va, u32 offset) {
  auto *device = GuestPtr<d3d::Device>(device_va);
  const auto *buffer = GuestPtr<const be_u32>(buffer_va);
  if (!device || !buffer || !count || start >= 256)
    return;
  count = std::min(count, 256u - start);
  const u32 data_va = u32(buffer[6]) + offset * 16;
  const auto *data = GuestPtr<const u8>(data_va);
  if (!data)
    return;
  auto *registers = pixel ? device->m_Constants.PixelShaderF : device->m_Constants.VertexShaderF;
  std::memcpy(registers[start], data, size_t(count) * 16);
  uint64_t mask = 0;
  for (u32 group = start >> 2; group <= (start + count - 1) >> 2; ++group)
    mask |= uint64_t(1) << (63 - group);
  device->m_Pending[pixel ? 1 : 0] = uint64_t(device->m_Pending[pixel ? 1 : 0]) | mask;
  static uint32_t logged = 0;
  if (logged++ < 4)
    RGPU_INFO("[renut] GpuLoadShaderConstantF4Pointer: {} constants {}-{} from {:08X} (renut_gpu_load_shader_constants)",
              pixel ? "pixel" : "vertex", start, start + count - 1, data_va);
}
}  // namespace renut::gpu::native
#define RENUT_GPU_LOAD_SHADER_CONSTANTS_HOOK(subroutine)                                                           \
  REX_IMPORT(__imp__##subroutine, renut_gpu_load_constants_original_##subroutine,                                 \
             void(u32, u32, u32, u32, u32, u32));                                                                \
  static void renut_gpu_load_constants_##subroutine(u32 device, u32 pixel, u32 start, u32 count, u32 buffer,        \
                                                    u32 offset) {                                                   \
    if (::renut::gpu::native::GpuLoadShaderConstantsOn()) {                                                         \
      ::renut::gpu::native::GpuLoadShaderConstantF4Pointer(device, pixel, start, count, buffer, offset);            \
      return;                                                                                                       \
    }                                                                                                               \
    renut_gpu_load_constants_original_##subroutine(device, pixel, start, count, buffer, offset);                    \
  }                                                                                                                 \
  BANJO_RENUT_HOOK(subroutine, renut_gpu_load_constants_##subroutine)

// Render states, by their index in N&B's table (off_82E506F0).
BANJO_RENUT_HOOK(sub_8226E9A8, SetRenderStateHook<10>);  // D3DDevice_SetRenderState_ZEnable  // Katamari sub_824DC2F8; nplus-nx: render state 10 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226EA18, SetRenderStateHook<11>);  // D3DDevice_SetRenderState_ZFunc  // Katamari sub_824DC368; nplus-nx: render state 11 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226E9E8, SetRenderStateHook<12>);  // D3DDevice_SetRenderState_ZWriteEnable  // Katamari sub_824DC338; nplus-nx: render state 12 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226E210, SetRenderStateHook<13>);  // D3DDevice_SetRenderState_FillMode  // Katamari sub_824DBBD8; nplus-nx: render state 13 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226E1E0, SetRenderStateHook<14>);  // D3DDevice_SetRenderState_CullMode  // Katamari sub_824DBBA8; nplus-nx: render state 14 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226E2F0, SetRenderStateHook<15>);  // D3DDevice_SetRenderState_AlphaBlendEnable  // Katamari sub_824DBC40; nplus-nx: render state 15 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226E680, SetRenderStateHook<16>);  // D3DDevice_SetRenderState_SeparateAlphaBlendEnable  // Katamari sub_824DBFD0; nplus-nx: render state 16 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226E7B0, SetRenderStateHook<17>);  // D3DDevice_SetRenderState_BlendFactor  // Katamari sub_824DC100; nplus-nx: render state 17 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226E410, SetRenderStateHook<18>);  // D3DDevice_SetRenderState_SrcBlend  // Katamari sub_824DBD60; nplus-nx: render state 18 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226E4A0, SetRenderStateHook<19>);  // D3DDevice_SetRenderState_DestBlend  // Katamari sub_824DBDF0; nplus-nx: render state 19 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226E380, SetRenderStateHook<20>);  // D3DDevice_SetRenderState_BlendOp  // Katamari sub_824DBCD0; nplus-nx: render state 20 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226E5A0, SetRenderStateHook<21>);  // D3DDevice_SetRenderState_SrcBlendAlpha  // Katamari sub_824DBEF0; nplus-nx: render state 21 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226E610, SetRenderStateHook<22>);  // D3DDevice_SetRenderState_DestBlendAlpha  // Katamari sub_824DBF60; nplus-nx: render state 22 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226E530, SetRenderStateHook<23>);  // D3DDevice_SetRenderState_BlendOpAlpha  // Katamari sub_824DBE80; nplus-nx: render state 23 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226E240, SetRenderStateHook<24>);  // D3DDevice_SetRenderState_AlphaTestEnable  // Katamari sub_824DBC08; nplus-nx: render state 24 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226E718, SetRenderStateHook<25>);  // D3DDevice_SetRenderState_AlphaRef  // Katamari sub_824DC068; nplus-nx: render state 25 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226E780, SetRenderStateHook<26>);  // D3DDevice_SetRenderState_AlphaFunc  // Katamari sub_824DC0D0; nplus-nx: render state 26 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226EA50, SetRenderStateHook<27>);  // D3DDevice_SetRenderState_StencilEnable  // Katamari sub_824DC3A0; nplus-nx: render state 27 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226EA90, SetRenderStateHook<28>);  // D3DDevice_SetRenderState_TwoSidedStencilMode  // Katamari sub_824DC3E0; nplus-nx: render state 28 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226EAF8, SetRenderStateHook<29>);  // D3DDevice_SetRenderState_StencilFail  // Katamari sub_824DC448; nplus-nx: render state 29 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226EB30, SetRenderStateHook<30>);  // D3DDevice_SetRenderState_StencilZFail  // Katamari sub_824DC480; nplus-nx: render state 30 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226EB68, SetRenderStateHook<31>);  // D3DDevice_SetRenderState_StencilPass  // Katamari sub_824DC4B8; nplus-nx: render state 31 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226EAC8, SetRenderStateHook<32>);  // D3DDevice_SetRenderState_StencilFunc  // Katamari sub_824DC418; nplus-nx: render state 32 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226EC68, SetRenderStateHook<33>);  // D3DDevice_SetRenderState_StencilRef  // Katamari sub_824DC5B8; nplus-nx: render state 33 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226EC88, SetRenderStateHook<34>);  // D3DDevice_SetRenderState_StencilMask  // Katamari sub_824DC5D8; nplus-nx: render state 34 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226ECA8, SetRenderStateHook<35>);  // D3DDevice_SetRenderState_StencilWriteMask  // Katamari sub_824DC5F8; nplus-nx: render state 35 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226EBC8, SetRenderStateHook<36>);  // D3DDevice_SetRenderState_CCWStencilFail  // Katamari sub_824DC518; nplus-nx: render state 36 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226EC00, SetRenderStateHook<37>);  // D3DDevice_SetRenderState_CCWStencilZFail  // Katamari sub_824DC550; nplus-nx: render state 37 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226EC38, SetRenderStateHook<38>);  // D3DDevice_SetRenderState_CCWStencilPass  // Katamari sub_824DC588; nplus-nx: render state 38 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226EB98, SetRenderStateHook<39>);  // D3DDevice_SetRenderState_CCWStencilFunc  // Katamari sub_824DC4E8; nplus-nx: render state 39 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226ECC8, SetRenderStateHook<40>);  // D3DDevice_SetRenderState_CCWStencilRef  // Katamari sub_824DC618; nplus-nx: render state 40 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226ECE8, SetRenderStateHook<41>);  // D3DDevice_SetRenderState_CCWStencilMask  // Katamari sub_824DC638; nplus-nx: render state 41 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226ED08, SetRenderStateHook<42>);  // D3DDevice_SetRenderState_CCWStencilWriteMask  // Katamari sub_824DC658; nplus-nx: render state 42 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226ED28, SetRenderStateHook<43>);  // D3DDevice_SetRenderState_ClipPlaneEnable  // Katamari sub_824DC678; nplus-nx: render state 43 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226F068, SetRenderStateHook<44>);  // D3DDevice_SetRenderState_PointSize  // Katamari sub_824DC9A0; nplus-nx: render state 44 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226F0C8, SetRenderStateHook<45>);  // D3DDevice_SetRenderState_PointSizeMin  // Katamari sub_824DCA00; nplus-nx: render state 45 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226F058, SetRenderStateHook<46>);  // D3DDevice_SetRenderState_PointSpriteEnable  // Katamari sub_824DC990; nplus-nx: render state 46 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226F120, SetRenderStateHook<47>);  // D3DDevice_SetRenderState_PointSizeMax  // Katamari sub_824DCA58; nplus-nx: render state 47 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226EF08, SetRenderStateHook<48>);  // D3DDevice_SetRenderState_MultiSampleAntiAlias  // Katamari sub_824DC840; nplus-nx: render state 48 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226EF38, SetRenderStateHook<49>);  // D3DDevice_SetRenderState_MultiSampleMask  // Katamari sub_824DC870; nplus-nx: render state 49 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226ED78, SetRenderStateHook<50>);  // D3DDevice_SetRenderState_ScissorTestEnable  // Katamari sub_824DE720; nplus-nx: render state 50 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226ED90, SetRenderStateHook<51>);  // D3DDevice_SetRenderState_SlopeScaleDepthBias  // Katamari sub_824DC6D0; nplus-nx: render state 51 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226EE58, SetRenderStateHook<52>);  // D3DDevice_SetRenderState_DepthBias  // Katamari sub_824DC798; nplus-nx: render state 52 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226EF58, SetRenderStateHook<53>);  // D3DDevice_SetRenderState_ColorWriteEnable  // Katamari sub_824DC890; nplus-nx: render state 53 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226EF98, SetRenderStateHook<54>);  // D3DDevice_SetRenderState_ColorWriteEnable1  // Katamari sub_824DC8D0; nplus-nx: render state 54 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226EFD8, SetRenderStateHook<55>);  // D3DDevice_SetRenderState_ColorWriteEnable2  // Katamari sub_824DC910; nplus-nx: render state 55 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226F018, SetRenderStateHook<56>);  // D3DDevice_SetRenderState_ColorWriteEnable3  // Katamari sub_824DC950; nplus-nx: render state 56 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226FA10, SetRenderStateHook<57>);  // D3DDevice_SetRenderState_TessellationMode  // Katamari sub_824DD190; nplus-nx: render state 57 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226F9A0, SetRenderStateHook<58>);  // D3DDevice_SetRenderState_MinTessellationLevel  // Katamari sub_824DD120; nplus-nx: render state 58 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226F9D8, SetRenderStateHook<59>);  // D3DDevice_SetRenderState_MaxTessellationLevel  // Katamari sub_824DD158; nplus-nx: render state 59 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226F1F8, SetRenderStateHook<60>);  // D3DDevice_SetRenderState_Wrap0  // Katamari sub_824DCAB0; nplus-nx: render state 60 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226F218, SetRenderStateHook<61>);  // D3DDevice_SetRenderState_Wrap1  // Katamari sub_824DCAD0; nplus-nx: render state 61 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226F240, SetRenderStateHook<62>);  // D3DDevice_SetRenderState_Wrap2  // Katamari sub_824DCAF8; nplus-nx: render state 62 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226F268, SetRenderStateHook<63>);  // D3DDevice_SetRenderState_Wrap3  // Katamari sub_824DCB20; nplus-nx: render state 63 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226F290, SetRenderStateHook<64>);  // D3DDevice_SetRenderState_Wrap4  // Katamari sub_824DCB48; nplus-nx: render state 64 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226F2B8, SetRenderStateHook<65>);  // D3DDevice_SetRenderState_Wrap5  // Katamari sub_824DCB70; nplus-nx: render state 65 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226F2E0, SetRenderStateHook<66>);  // D3DDevice_SetRenderState_Wrap6  // Katamari sub_824DCB98; nplus-nx: render state 66 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226F308, SetRenderStateHook<67>);  // D3DDevice_SetRenderState_Wrap7  // Katamari sub_824DCBC0; nplus-nx: render state 67 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226F328, SetRenderStateHook<68>);  // D3DDevice_SetRenderState_Wrap8  // Katamari sub_824DCBE0; nplus-nx: render state 68 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226F348, SetRenderStateHook<69>);  // D3DDevice_SetRenderState_Wrap9  // Katamari sub_824DCC00; nplus-nx: render state 69 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226F370, SetRenderStateHook<70>);  // D3DDevice_SetRenderState_Wrap10  // Katamari sub_824DCC28; nplus-nx: render state 70 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226F398, SetRenderStateHook<71>);  // D3DDevice_SetRenderState_Wrap11  // Katamari sub_824DCC50; nplus-nx: render state 71 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226F3C0, SetRenderStateHook<72>);  // D3DDevice_SetRenderState_Wrap12  // Katamari sub_824DCC78; nplus-nx: render state 72 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226F3E8, SetRenderStateHook<73>);  // D3DDevice_SetRenderState_Wrap13  // Katamari sub_824DCCA0; nplus-nx: render state 73 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226F410, SetRenderStateHook<74>);  // D3DDevice_SetRenderState_Wrap14  // Katamari sub_824DCCC8; nplus-nx: render state 74 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226F438, SetRenderStateHook<75>);  // D3DDevice_SetRenderState_Wrap15  // Katamari sub_824DCCF0; nplus-nx: render state 75 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226F558, SetRenderStateHook<76>);  // D3DDevice_SetRenderState_ViewportEnable  // Katamari sub_824DCE10; nplus-nx: render state 76 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226F6E0, SetRenderStateHook<77>);  // D3DDevice_SetRenderState_HighPrecisionBlendEnable  // Katamari sub_824DCE60; nplus-nx: render state 77 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226F790, SetRenderStateHook<78>);  // D3DDevice_SetRenderState_HighPrecisionBlendEnable1  // Katamari sub_824DCF10; nplus-nx: render state 78 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226F840, SetRenderStateHook<79>);  // D3DDevice_SetRenderState_HighPrecisionBlendEnable2  // Katamari sub_824DCFC0; nplus-nx: render state 79 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226F8F0, SetRenderStateHook<80>);  // D3DDevice_SetRenderState_HighPrecisionBlendEnable3  // Katamari sub_824DD070; nplus-nx: render state 80 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226FA48, SetRenderStateHook<81>);  // D3DDevice_SetRenderState_HalfPixelOffset  // Katamari sub_824DD1C8; nplus-nx: render state 81 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226FA80, SetRenderStateHook<82>);  // D3DDevice_SetRenderState_PrimitiveResetEnable  // Katamari sub_824DD200; nplus-nx: render state 82 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226FAB0, SetRenderStateHook<83>);  // D3DDevice_SetRenderState_PrimitiveResetIndex  // Katamari sub_824DD230; nplus-nx: render state 83 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226FAD8, SetRenderStateHook<84>);  // D3DDevice_SetRenderState_AlphaToMaskEnable  // Katamari sub_824DD258; nplus-nx: render state 84 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226FB08, SetRenderStateHook<85>);  // D3DDevice_SetRenderState_AlphaToMaskOffsets  // Katamari sub_824DD288; nplus-nx: render state 85 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226FB40, SetRenderStateHook<86>);  // D3DDevice_SetRenderState_GuardBand_X  // Katamari sub_824DD2C0; nplus-nx: render state 86 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226FB70, SetRenderStateHook<87>);  // D3DDevice_SetRenderState_GuardBand_Y  // Katamari sub_824DD2F0; nplus-nx: render state 87 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226FBA0, SetRenderStateHook<88>);  // D3DDevice_SetRenderState_DiscardBand_X  // Katamari sub_824DD320; nplus-nx: render state 88 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226FBC8, SetRenderStateHook<89>);  // D3DDevice_SetRenderState_DiscardBand_Y  // Katamari sub_824DD348; nplus-nx: render state 89 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226FC90, SetRenderStateHook<90>);  // D3DDevice_SetRenderState_HiStencilEnable  // Katamari sub_824DD410; nplus-nx: render state 90 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226FCC0, SetRenderStateHook<91>);  // D3DDevice_SetRenderState_HiStencilWriteEnable  // Katamari sub_824DD440; nplus-nx: render state 91 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226FCF0, SetRenderStateHook<92>);  // D3DDevice_SetRenderState_HiStencilFunc  // Katamari sub_824DD470; nplus-nx: render state 92 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226FD20, SetRenderStateHook<93>);  // D3DDevice_SetRenderState_HiStencilRef  // Katamari sub_824DD4A0; nplus-nx: render state 93 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226FD40, SetRenderStateHook<94>);  // D3DDevice_SetRenderState_PresentInterval  // Katamari sub_824DD4C0; nplus-nx: render state 94 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226FD50, SetRenderStateHook<95>);  // D3DDevice_SetRenderState_PresentImmediateThreshold  // Katamari sub_824DD4D0; nplus-nx: render state 95 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226FBF8, SetRenderStateHook<96>);  // D3DDevice_SetRenderState_HiZEnable  // Katamari sub_824DD378; nplus-nx: render state 96 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226FC28, SetRenderStateHook<97>);  // D3DDevice_SetRenderState_HiZWriteEnable  // Katamari sub_824DD3A8; nplus-nx: render state 97 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226E8D0, SetRenderStateHook<98>);  // D3DDevice_SetRenderState_LastPixel  // Katamari sub_824DC220; nplus-nx: render state 98 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226E908, SetRenderStateHook<99>);  // D3DDevice_SetRenderState_LineWidth  // Katamari sub_824DC258; nplus-nx: render state 99 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226E978, SetRenderStateHook<100>);  // D3DDevice_SetRenderState_Buffer2Frames  // Katamari sub_824DC2C8; nplus-nx: render state 100 setter (N+ table)

// Sampler states, by their index in N&B's table (off_82E50BD0).
BANJO_RENUT_HOOK(sub_822704B0, SetSamplerStateHook<0>);  // D3DDevice_SetSamplerState_AddressU  // Katamari sub_824DDC30; nplus-nx: sampler state 0 setter (N+ table)
BANJO_RENUT_HOOK(sub_82270500, SetSamplerStateHook<1>);  // D3DDevice_SetSamplerState_AddressV  // Katamari sub_824DDC80; nplus-nx: sampler state 1 setter (N+ table)
BANJO_RENUT_HOOK(sub_82270550, SetSamplerStateHook<2>);  // D3DDevice_SetSamplerState_AddressW  // Katamari sub_824DDCD0; nplus-nx: sampler state 2 setter (N+ table)
BANJO_RENUT_HOOK(sub_82270440, SetSamplerStateHook<3>);  // D3DDevice_SetSamplerState_BorderColor  // Katamari sub_824DDBC0; nplus-nx: sampler state 3 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226FF00, SetSamplerStateHook<4>);  // D3DDevice_SetSamplerState_MagFilter  // Katamari sub_824DD680; nplus-nx: sampler state 4 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226FD70, SetSamplerStateHook<5>);  // D3DDevice_SetSamplerState_MinFilter  // Katamari sub_824DD4F0; nplus-nx: sampler state 5 setter (N+ table)
BANJO_RENUT_HOOK(sub_82270090, SetSamplerStateHook<6>);  // D3DDevice_SetSamplerState_MipFilter  // Katamari sub_824DD810; nplus-nx: sampler state 6 setter (N+ table)
BANJO_RENUT_HOOK(sub_822702A0, SetSamplerStateHook<7>);  // D3DDevice_SetSamplerState_MipMapLodBias  // Katamari sub_824DDA20; nplus-nx: sampler state 7 setter (N+ table)
BANJO_RENUT_HOOK(sub_82270340, SetSamplerStateHook<8>);  // D3DDevice_SetSamplerState_MaxMipLevel  // Katamari sub_824DDAC0; nplus-nx: sampler state 8 setter (N+ table)
BANJO_RENUT_HOOK(sub_82270180, SetSamplerStateHook<9>);  // D3DDevice_SetSamplerState_MaxAnisotropy  // Katamari sub_824DD900; nplus-nx: sampler state 9 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226FFF8, SetSamplerStateHook<10>);  // D3DDevice_SetSamplerState_MagFilterZ  // Katamari sub_824DD778; nplus-nx: sampler state 10 setter (N+ table)
BANJO_RENUT_HOOK(sub_8226FE68, SetSamplerStateHook<11>);  // D3DDevice_SetSamplerState_MinFilterZ  // Katamari sub_824DD5E8; nplus-nx: sampler state 11 setter (N+ table)
BANJO_RENUT_HOOK(sub_822700E8, SetSamplerStateHook<12>);  // D3DDevice_SetSamplerState_SeparateZFilterEnable  // Katamari sub_824DD868; nplus-nx: sampler state 12 setter (N+ table)
BANJO_RENUT_HOOK(sub_822703C0, SetSamplerStateHook<13>);  // D3DDevice_SetSamplerState_MinMipLevel  // Katamari sub_824DDB40; nplus-nx: sampler state 13 setter (N+ table)
BANJO_RENUT_HOOK(sub_822705A0, SetSamplerStateHook<14>);  // D3DDevice_SetSamplerState_TrilinearThreshold  // Katamari sub_824DDD20; nplus-nx: sampler state 14 setter (N+ table)
BANJO_RENUT_HOOK(sub_822701F8, SetSamplerStateHook<15>);  // D3DDevice_SetSamplerState_AnisotropyBias  // Katamari sub_824DD978; nplus-nx: sampler state 15 setter (N+ table)
BANJO_RENUT_HOOK(sub_822705F8, SetSamplerStateHook<16>);  // D3DDevice_SetSamplerState_HGradientExpBias  // Katamari sub_824DDD78; nplus-nx: sampler state 16 setter (N+ table)
BANJO_RENUT_HOOK(sub_82270650, SetSamplerStateHook<17>);  // D3DDevice_SetSamplerState_VGradientExpBias  // Katamari sub_824DDDD0; nplus-nx: sampler state 17 setter (N+ table)
BANJO_RENUT_HOOK(sub_822706A8, SetSamplerStateHook<18>);  // D3DDevice_SetSamplerState_WhiteBorderColorW  // Katamari sub_824DDE28; nplus-nx: sampler state 18 setter (N+ table)
BANJO_RENUT_HOOK(sub_82270700, SetSamplerStateHook<19>);  // D3DDevice_SetSamplerState_PointBorderEnable  // Katamari sub_824DDE80; nplus-nx: sampler state 19 setter (N+ table)

BANJO_RENUT_HOOK(sub_8227DDB0, D3DDevice_SetTexture_hook);  // D3DDevice_SetTexture  // Katamari sub_824D2640; nplus-nx: code: (device, sampler, texture) r3-r5; reads the slot's dirty masks +0x2EA6 / +0x2EC0
BANJO_RENUT_UNHOOKED_HOOK(sub_824A3D40, D3DDevice_SetTexture_hook);  // D3DDevice_SetTexture_Inline  // Katamari sub_824A3D40; nplus-nx: not in the N+ map
BANJO_RENUT_HOOK(sub_82270940, D3DDevice_SetStreamSource_hook);  // D3DDevice_SetStreamSource  // Katamari sub_824DDFE0; nplus-nx: code: (device, stream, buffer, offset, stride) r3-r7; stride byte at +0x30E8
BANJO_RENUT_HOOK(sub_82270AE8, D3DDevice_SetIndices_hook);  // D3DDevice_SetIndices  // Katamari sub_824DE188; nplus-nx: code: stores +0x308C (kDeviceOffsetIndexBuffer)
BANJO_RENUT_HOOK(sub_82261AC0, D3DDevice_SetVertexDeclaration_hook);  // D3DDevice_SetVertexDeclaration  // Katamari sub_824D4B48; nplus-nx: size
BANJO_RENUT_UNHOOKED_HOOK(sub_824DE730, D3DDevice_SetViewport_hook);  // D3DDevice_SetViewport  // Katamari sub_824DE730; nplus-nx: not in the N+ map
BANJO_RENUT_HOOK(sub_8226DF68, D3D_SetViewport_hook);  // D3D_SetViewport  // Katamari sub_824DE4B8; nplus-nx: sig 5632; stores the viewport +0x3160.. (kDeviceOffsetViewport)
BANJO_RENUT_HOOK(sub_82270760, D3DDevice_SetScissorRect_hook);  // D3DDevice_SetScissorRect  // Katamari sub_824DDEE0; nplus-nx: code: (device, rect) r3 r4; reads the viewport +0x3160; bo 0.60
BANJO_RENUT_HOOK(sub_8226DC50, D3D_SetSurfaceClip_hook);  // D3D_SetSurfaceClip  // Katamari sub_824DB8C8; nplus-nx: size
BANJO_RENUT_HOOK(sub_82270BB8, D3DDevice_SetRenderTarget_hook);  // D3DDevice_SetRenderTarget  // Katamari sub_824DE868; nplus-nx: code: (device, index, surface) r3-r5; reads +0x3090.. (kDeviceOffsetRenderTargets)
BANJO_RENUT_HOOK(sub_82270F20, D3DDevice_SetDepthStencilSurface_hook);  // D3DDevice_SetDepthStencilSurface  // Katamari sub_824DEBD0; nplus-nx: code: (device, surface) r3 r4; stores +0x30A0 (kDeviceOffsetDepthStencil)
BANJO_RENUT_UNHOOKED_HOOK(sub_824DE7D0, D3D_SetSurfaceInfo_hook);  // D3D_SetSurfaceInfo  // Katamari sub_824DE7D0; nplus-nx: not in the N+ map
BANJO_RENUT_UNHOOKED_HOOK(sub_824EFA58, D3DDevice_SetPredication_hook);  // D3DDevice_SetPredication  // Katamari sub_824EFA58; nplus-nx: LTCG: reads only r3 (the mask is a constant); only the D3D's own tiling calls it, and tiling is hooked
BANJO_RENUT_UNHOOKED_HOOK_SHARED(sub_826411C0, D3DDevice_SetCommandBufferPredication_hook);  // D3DDevice_SetCommandBufferPredication  // Katamari sub_826411C0; nplus-nx: not in the N+ map
BANJO_RENUT_UNHOOKED_HOOK(sub_824D4CD8, D3DDevice_SetShaderGPRAllocation_hook);  // D3DDevice_SetShaderGPRAllocation  // Katamari sub_824D4CD8; nplus-nx: not in the N+ map
BANJO_RENUT_UNHOOKED_HOOK(sub_824D3FE0, D3D_CleanupGprAllocationSetup_hook);  // D3D_CleanupGprAllocationSetup  // Katamari sub_824D3FE0; nplus-nx: not in the N+ map
BANJO_RENUT_HOOK(sub_82280D90, D3DDevice_SetScreenExtentQueryMode_hook);  // D3DDevice_SetScreenExtentQueryMode  // Katamari sub_824E67C8; nplus-nx: sig
BANJO_RENUT_UNHOOKED_HOOK(sub_824D0488, D3DDevice_UnsetAll_hook);  // D3DDevice_UnsetAll  // Katamari sub_824D0488; nplus-nx: not in the N+ map
BANJO_RENUT_UNHOOKED_HOOK(sub_824DE3C0, D3D_ResetAllState_hook);  // D3D_ResetAllState  // Katamari sub_824DE3C0; nplus-nx: not in the N+ map
BANJO_RENUT_UNHOOKED_HOOK_SHARED(sub_82634B90, D3D_InvalidateConstants_hook);  // D3D_InvalidateConstants  // Katamari sub_82634B90; nplus-nx: not in the N+ map
BANJO_RENUT_HOOK(sub_822783B0, D3DDevice_BlockUntilIdle_hook);  // D3DDevice_BlockUntilIdle  // Katamari sub_824E0518; nplus-nx: size 30/29; code: KickOff when full, a fence packet (1480 = 0x5C8), BlockOnFence, then spins on +0x2AF8
// Through a thunk (j_D3DDevice_SetRenderTarget 0x82636EC8).
BANJO_RENUT_UNHOOKED_HOOK(sub_82636EC8, D3DDevice_SetRenderTarget_hook);  // D3DDevice_SetRenderTarget_Thunk  // Katamari sub_82636EC8; nplus-nx: not in the N+ map
BANJO_RENUT_UNHOOKED_HOOK(sub_82636ED0, D3DDevice_GetRenderTarget_hook);  // D3DDevice_GetRenderTarget  // Katamari sub_82636ED0; nplus-nx: not in the N+ map
BANJO_RENUT_UNHOOKED_HOOK(sub_82636F10, D3DDevice_GetDepthStencilSurface_hook);  // D3DDevice_GetDepthStencilSurface  // Katamari sub_82636F10; nplus-nx: not in the N+ map
BANJO_RENUT_UNHOOKED_HOOK(sub_82636E40, D3DDevice_GetStreamSource_hook);  // D3DDevice_GetStreamSource  // Katamari sub_82636E40; nplus-nx: not in the N+ map
BANJO_RENUT_UNHOOKED_HOOK(sub_82244B18, D3DDevice_GetViewport_hook);  // D3DDevice_GetViewport  // Katamari sub_82244B18; nplus-nx: not in the N+ map
BANJO_RENUT_UNHOOKED_HOOK(sub_826370E8, D3DDevice_SetClipPlane_hook);  // D3DDevice_SetClipPlane  // Katamari sub_826370E8; nplus-nx: not in the N+ map
BANJO_RENUT_UNHOOKED_HOOK(sub_82637138, D3DDevice_SetVertexFetchConstant_hook);  // D3DDevice_SetVertexFetchConstant  // Katamari sub_82637138; nplus-nx: not in the N+ map
BANJO_RENUT_HOOK(sub_82260E80, D3DDevice_SetVertexShaderConstantB_hook);  // D3DDevice_SetVertexShaderConstantB  // Katamari sub_824D4470; nplus-nx: size 23 of the pair {82260E80, 82260EE0}, Katamari's order (vertex first); bo 0.78
BANJO_RENUT_HOOK(sub_82260EE0, D3DDevice_SetPixelShaderConstantB_hook);  // D3DDevice_SetPixelShaderConstantB  // Katamari sub_824D44D0; nplus-nx: size 23, after the vertex form
BANJO_RENUT_UNHOOKED_HOOK(sub_826374B0, D3DDevice_SetVertexShaderConstantI_hook);  // D3DDevice_SetVertexShaderConstantI  // Katamari sub_826374B0; nplus-nx: not in the N+ map
BANJO_RENUT_UNHOOKED_HOOK(sub_82637500, D3DDevice_SetPixelShaderConstantI_hook);  // D3DDevice_SetPixelShaderConstantI  // Katamari sub_82637500; nplus-nx: not in the N+ map
BANJO_RENUT_UNHOOKED_HOOK(sub_8263ED90, D3DDevice_EndIndexedVertices_hook);  // D3DDevice_EndIndexedVertices  // Katamari sub_8263ED90; nplus-nx: not in the N+ map

// Render state getters, by their index in N&B's table (off_82E506F0, field 0).
BANJO_RENUT_HOOK(sub_8226E9E0, GetRenderStateHook<10>);  // D3DDevice_GetRenderState_ZEnable  // Katamari sub_824DC330; nplus-nx: render state 10 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226EA40, GetRenderStateHook<11>);  // D3DDevice_GetRenderState_ZFunc  // Katamari sub_824DC390; nplus-nx: render state 11 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226EA08, GetRenderStateHook<12>);  // D3DDevice_GetRenderState_ZWriteEnable  // Katamari sub_824DC358; nplus-nx: render state 12 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226E230, GetRenderStateHook<13>);  // D3DDevice_GetRenderState_FillMode  // Katamari sub_824DBBF8; nplus-nx: render state 13 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226E200, GetRenderStateHook<14>);  // D3DDevice_GetRenderState_CullMode  // Katamari sub_824DBBC8; nplus-nx: render state 14 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226E370, GetRenderStateHook<15>);  // D3DDevice_GetRenderState_AlphaBlendEnable  // Katamari sub_824DBCC0; nplus-nx: render state 15 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226E708, GetRenderStateHook<16>);  // D3DDevice_GetRenderState_SeparateAlphaBlendEnable  // Katamari sub_824DC058; nplus-nx: render state 16 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226E850, GetRenderStateHook<17>);  // D3DDevice_GetRenderState_BlendFactor  // Katamari sub_824DC1A0; nplus-nx: render state 17 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226E490, GetRenderStateHook<18>);  // D3DDevice_GetRenderState_SrcBlend  // Katamari sub_824DBDE0; nplus-nx: render state 18 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226E520, GetRenderStateHook<19>);  // D3DDevice_GetRenderState_DestBlend  // Katamari sub_824DBE70; nplus-nx: render state 19 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226E400, GetRenderStateHook<20>);  // D3DDevice_GetRenderState_BlendOp  // Katamari sub_824DBD50; nplus-nx: render state 20 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226E600, GetRenderStateHook<21>);  // D3DDevice_GetRenderState_SrcBlendAlpha  // Katamari sub_824DBF50; nplus-nx: render state 21 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226E670, GetRenderStateHook<22>);  // D3DDevice_GetRenderState_DestBlendAlpha  // Katamari sub_824DBFC0; nplus-nx: render state 22 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226E590, GetRenderStateHook<23>);  // D3DDevice_GetRenderState_BlendOpAlpha  // Katamari sub_824DBEE0; nplus-nx: render state 23 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226E268, GetRenderStateHook<24>);  // D3DDevice_GetRenderState_AlphaTestEnable  // Katamari sub_824DBC30; nplus-nx: render state 24 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226E750, GetRenderStateHook<25>);  // D3DDevice_GetRenderState_AlphaRef  // Katamari sub_824DC0A0; nplus-nx: render state 25 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226E7A0, GetRenderStateHook<26>);  // D3DDevice_GetRenderState_AlphaFunc  // Katamari sub_824DC0F0; nplus-nx: render state 26 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226EA88, GetRenderStateHook<27>);  // D3DDevice_GetRenderState_StencilEnable  // Katamari sub_824DC3D8; nplus-nx: render state 27 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226EAB8, GetRenderStateHook<28>);  // D3DDevice_GetRenderState_TwoSidedStencilMode  // Katamari sub_824DC408; nplus-nx: render state 28 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226EB20, GetRenderStateHook<29>);  // D3DDevice_GetRenderState_StencilFail  // Katamari sub_824DC470; nplus-nx: render state 29 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226EB58, GetRenderStateHook<30>);  // D3DDevice_GetRenderState_StencilZFail  // Katamari sub_824DC4A8; nplus-nx: render state 30 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226EB88, GetRenderStateHook<31>);  // D3DDevice_GetRenderState_StencilPass  // Katamari sub_824DC4D8; nplus-nx: render state 31 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226EAE8, GetRenderStateHook<32>);  // D3DDevice_GetRenderState_StencilFunc  // Katamari sub_824DC438; nplus-nx: render state 32 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226EC80, GetRenderStateHook<33>);  // D3DDevice_GetRenderState_StencilRef  // Katamari sub_824DC5D0; nplus-nx: render state 33 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226ECA0, GetRenderStateHook<34>);  // D3DDevice_GetRenderState_StencilMask  // Katamari sub_824DC5F0; nplus-nx: render state 34 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226ECC0, GetRenderStateHook<35>);  // D3DDevice_GetRenderState_StencilWriteMask  // Katamari sub_824DC610; nplus-nx: render state 35 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226EBF0, GetRenderStateHook<36>);  // D3DDevice_GetRenderState_CCWStencilFail  // Katamari sub_824DC540; nplus-nx: render state 36 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226EC28, GetRenderStateHook<37>);  // D3DDevice_GetRenderState_CCWStencilZFail  // Katamari sub_824DC578; nplus-nx: render state 37 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226EC58, GetRenderStateHook<38>);  // D3DDevice_GetRenderState_CCWStencilPass  // Katamari sub_824DC5A8; nplus-nx: render state 38 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226EBB8, GetRenderStateHook<39>);  // D3DDevice_GetRenderState_CCWStencilFunc  // Katamari sub_824DC508; nplus-nx: render state 39 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226ECE0, GetRenderStateHook<40>);  // D3DDevice_GetRenderState_CCWStencilRef  // Katamari sub_824DC630; nplus-nx: render state 40 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226ED00, GetRenderStateHook<41>);  // D3DDevice_GetRenderState_CCWStencilMask  // Katamari sub_824DC650; nplus-nx: render state 41 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226ED20, GetRenderStateHook<42>);  // D3DDevice_GetRenderState_CCWStencilWriteMask  // Katamari sub_824DC670; nplus-nx: render state 42 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226ED68, GetRenderStateHook<43>);  // D3DDevice_GetRenderState_ClipPlaneEnable  // Katamari sub_824DC6B8; nplus-nx: render state 43 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226F0B8, GetRenderStateHook<44>);  // D3DDevice_GetRenderState_PointSize  // Katamari sub_824DC9F0; nplus-nx: render state 44 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226F110, GetRenderStateHook<45>);  // D3DDevice_GetRenderState_PointSizeMin  // Katamari sub_824DCA48; nplus-nx: render state 45 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226F060, GetRenderStateHook<46>);  // D3DDevice_GetRenderState_PointSpriteEnable  // Katamari sub_824DC998; nplus-nx: render state 46 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226F168, GetRenderStateHook<47>);  // D3DDevice_GetRenderState_PointSizeMax  // Katamari sub_824DCAA0; nplus-nx: render state 47 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226EF28, GetRenderStateHook<48>);  // D3DDevice_GetRenderState_MultiSampleAntiAlias  // Katamari sub_824DC860; nplus-nx: render state 48 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226EF50, GetRenderStateHook<49>);  // D3DDevice_GetRenderState_MultiSampleMask  // Katamari sub_824DC888; nplus-nx: render state 49 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226ED88, GetRenderStateHook<50>);  // D3DDevice_GetRenderState_ScissorTestEnable  // Katamari sub_824DC6C8; nplus-nx: render state 50 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226EE38, GetRenderStateHook<51>);  // D3DDevice_GetRenderState_SlopeScaleDepthBias  // Katamari sub_824DC778; nplus-nx: render state 51 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226EEF8, GetRenderStateHook<52>);  // D3DDevice_GetRenderState_DepthBias  // Katamari sub_824DC830; nplus-nx: render state 52 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226EF90, GetRenderStateHook<53>);  // D3DDevice_GetRenderState_ColorWriteEnable  // Katamari sub_824DC8C8; nplus-nx: render state 53 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226EFD0, GetRenderStateHook<54>);  // D3DDevice_GetRenderState_ColorWriteEnable1  // Katamari sub_824DC908; nplus-nx: render state 54 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226F010, GetRenderStateHook<55>);  // D3DDevice_GetRenderState_ColorWriteEnable2  // Katamari sub_824DC948; nplus-nx: render state 55 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226F050, GetRenderStateHook<56>);  // D3DDevice_GetRenderState_ColorWriteEnable3  // Katamari sub_824DC988; nplus-nx: render state 56 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226FA38, GetRenderStateHook<57>);  // D3DDevice_GetRenderState_TessellationMode  // Katamari sub_824DD1B8; nplus-nx: render state 57 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226F9C8, GetRenderStateHook<58>);  // D3DDevice_GetRenderState_MinTessellationLevel  // Katamari sub_824DD148; nplus-nx: render state 58 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226FA00, GetRenderStateHook<59>);  // D3DDevice_GetRenderState_MaxTessellationLevel  // Katamari sub_824DD180; nplus-nx: render state 59 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226F458, GetRenderStateHook<60>);  // D3DDevice_GetRenderState_Wrap0  // Katamari sub_824DCD10; nplus-nx: render state 60 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226F468, GetRenderStateHook<61>);  // D3DDevice_GetRenderState_Wrap1  // Katamari sub_824DCD20; nplus-nx: render state 61 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226F478, GetRenderStateHook<62>);  // D3DDevice_GetRenderState_Wrap2  // Katamari sub_824DCD30; nplus-nx: render state 62 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226F488, GetRenderStateHook<63>);  // D3DDevice_GetRenderState_Wrap3  // Katamari sub_824DCD40; nplus-nx: render state 63 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226F498, GetRenderStateHook<64>);  // D3DDevice_GetRenderState_Wrap4  // Katamari sub_824DCD50; nplus-nx: render state 64 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226F4A8, GetRenderStateHook<65>);  // D3DDevice_GetRenderState_Wrap5  // Katamari sub_824DCD60; nplus-nx: render state 65 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226F4B8, GetRenderStateHook<66>);  // D3DDevice_GetRenderState_Wrap6  // Katamari sub_824DCD70; nplus-nx: render state 66 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226F4C8, GetRenderStateHook<67>);  // D3DDevice_GetRenderState_Wrap7  // Katamari sub_824DCD80; nplus-nx: render state 67 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226F4D8, GetRenderStateHook<68>);  // D3DDevice_GetRenderState_Wrap8  // Katamari sub_824DCD90; nplus-nx: render state 68 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226F4E8, GetRenderStateHook<69>);  // D3DDevice_GetRenderState_Wrap9  // Katamari sub_824DCDA0; nplus-nx: render state 69 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226F4F8, GetRenderStateHook<70>);  // D3DDevice_GetRenderState_Wrap10  // Katamari sub_824DCDB0; nplus-nx: render state 70 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226F508, GetRenderStateHook<71>);  // D3DDevice_GetRenderState_Wrap11  // Katamari sub_824DCDC0; nplus-nx: render state 71 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226F518, GetRenderStateHook<72>);  // D3DDevice_GetRenderState_Wrap12  // Katamari sub_824DCDD0; nplus-nx: render state 72 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226F528, GetRenderStateHook<73>);  // D3DDevice_GetRenderState_Wrap13  // Katamari sub_824DCDE0; nplus-nx: render state 73 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226F538, GetRenderStateHook<74>);  // D3DDevice_GetRenderState_Wrap14  // Katamari sub_824DCDF0; nplus-nx: render state 74 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226F548, GetRenderStateHook<75>);  // D3DDevice_GetRenderState_Wrap15  // Katamari sub_824DCE00; nplus-nx: render state 75 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226F598, GetRenderStateHook<76>);  // D3DDevice_GetRenderState_ViewportEnable  // Katamari sub_824DCE50; nplus-nx: render state 76 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226F788, GetRenderStateHook<77>);  // D3DDevice_GetRenderState_HighPrecisionBlendEnable  // Katamari sub_824DCF08; nplus-nx: render state 77 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226F838, GetRenderStateHook<78>);  // D3DDevice_GetRenderState_HighPrecisionBlendEnable1  // Katamari sub_824DCFB8; nplus-nx: render state 78 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226F8E8, GetRenderStateHook<79>);  // D3DDevice_GetRenderState_HighPrecisionBlendEnable2  // Katamari sub_824DD068; nplus-nx: render state 79 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226F998, GetRenderStateHook<80>);  // D3DDevice_GetRenderState_HighPrecisionBlendEnable3  // Katamari sub_824DD118; nplus-nx: render state 80 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226FA70, GetRenderStateHook<81>);  // D3DDevice_GetRenderState_HalfPixelOffset  // Katamari sub_824DD1F0; nplus-nx: render state 81 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226FAA0, GetRenderStateHook<82>);  // D3DDevice_GetRenderState_PrimitiveResetEnable  // Katamari sub_824DD220; nplus-nx: render state 82 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226FAD0, GetRenderStateHook<83>);  // D3DDevice_GetRenderState_PrimitiveResetIndex  // Katamari sub_824DD250; nplus-nx: render state 83 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226FAF8, GetRenderStateHook<84>);  // D3DDevice_GetRenderState_AlphaToMaskEnable  // Katamari sub_824DD278; nplus-nx: render state 84 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226FB28, GetRenderStateHook<85>);  // D3DDevice_GetRenderState_AlphaToMaskOffsets  // Katamari sub_824DD2A8; nplus-nx: render state 85 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226FB68, GetRenderStateHook<86>);  // D3DDevice_GetRenderState_GuardBand_X  // Katamari sub_824DD2E8; nplus-nx: render state 86 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226FB98, GetRenderStateHook<87>);  // D3DDevice_GetRenderState_GuardBand_Y  // Katamari sub_824DD318; nplus-nx: render state 87 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226FBC0, GetRenderStateHook<88>);  // D3DDevice_GetRenderState_DiscardBand_X  // Katamari sub_824DD340; nplus-nx: render state 88 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226FBF0, GetRenderStateHook<89>);  // D3DDevice_GetRenderState_DiscardBand_Y  // Katamari sub_824DD370; nplus-nx: render state 89 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226FCB0, GetRenderStateHook<90>);  // D3DDevice_GetRenderState_HiStencilEnable  // Katamari sub_824DD430; nplus-nx: render state 90 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226FCE0, GetRenderStateHook<91>);  // D3DDevice_GetRenderState_HiStencilWriteEnable  // Katamari sub_824DD460; nplus-nx: render state 91 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226FD10, GetRenderStateHook<92>);  // D3DDevice_GetRenderState_HiStencilFunc  // Katamari sub_824DD490; nplus-nx: render state 92 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226FD38, GetRenderStateHook<93>);  // D3DDevice_GetRenderState_HiStencilRef  // Katamari sub_824DD4B8; nplus-nx: render state 93 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226FD48, GetRenderStateHook<94>);  // D3DDevice_GetRenderState_PresentInterval  // Katamari sub_824DD4C8; nplus-nx: render state 94 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226FD60, GetRenderStateHook<95>);  // D3DDevice_GetRenderState_PresentImmediateThreshold  // Katamari sub_824DD4E0; nplus-nx: render state 95 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226FC18, GetRenderStateHook<96>);  // D3DDevice_GetRenderState_HiZEnable  // Katamari sub_824DD398; nplus-nx: render state 96 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226FC80, GetRenderStateHook<97>);  // D3DDevice_GetRenderState_HiZWriteEnable  // Katamari sub_824DD400; nplus-nx: render state 97 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226E8F8, GetRenderStateHook<98>);  // D3DDevice_GetRenderState_LastPixel  // Katamari sub_824DC248; nplus-nx: render state 98 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226E948, GetRenderStateHook<99>);  // D3DDevice_GetRenderState_LineWidth  // Katamari sub_824DC298; nplus-nx: render state 99 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226E998, GetRenderStateHook<100>);  // D3DDevice_GetRenderState_Buffer2Frames  // Katamari sub_824DC2E8; nplus-nx: render state 100 getter (N+ table)

// Sampler state getters (off_82E50BD0, field 0).
BANJO_RENUT_HOOK(sub_822704E8, GetSamplerStateHook<0>);  // D3DDevice_GetSamplerState_AddressU  // Katamari sub_824DDC68; nplus-nx: sampler state 0 getter (N+ table)
BANJO_RENUT_HOOK(sub_82270538, GetSamplerStateHook<1>);  // D3DDevice_GetSamplerState_AddressV  // Katamari sub_824DDCB8; nplus-nx: sampler state 1 getter (N+ table)
BANJO_RENUT_HOOK(sub_82270588, GetSamplerStateHook<2>);  // D3DDevice_GetSamplerState_AddressW  // Katamari sub_824DDD08; nplus-nx: sampler state 2 getter (N+ table)
BANJO_RENUT_HOOK(sub_82270490, GetSamplerStateHook<3>);  // D3DDevice_GetSamplerState_BorderColor  // Katamari sub_824DDC10; nplus-nx: sampler state 3 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226FFC0, GetSamplerStateHook<4>);  // D3DDevice_GetSamplerState_MagFilter  // Katamari sub_824DD740; nplus-nx: sampler state 4 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226FE30, GetSamplerStateHook<5>);  // D3DDevice_GetSamplerState_MinFilter  // Katamari sub_824DD5B0; nplus-nx: sampler state 5 getter (N+ table)
BANJO_RENUT_HOOK(sub_822700D0, GetSamplerStateHook<6>);  // D3DDevice_GetSamplerState_MipFilter  // Katamari sub_824DD850; nplus-nx: sampler state 6 getter (N+ table)
BANJO_RENUT_HOOK(sub_82270300, GetSamplerStateHook<7>);  // D3DDevice_GetSamplerState_MipMapLodBias  // Katamari sub_824DDA80; nplus-nx: sampler state 7 getter (N+ table)
BANJO_RENUT_HOOK(sub_822703B0, GetSamplerStateHook<8>);  // D3DDevice_GetSamplerState_MaxMipLevel  // Katamari sub_824DDB30; nplus-nx: sampler state 8 getter (N+ table)
BANJO_RENUT_HOOK(sub_822701E8, GetSamplerStateHook<9>);  // D3DDevice_GetSamplerState_MaxAnisotropy  // Katamari sub_824DD968; nplus-nx: sampler state 9 getter (N+ table)
BANJO_RENUT_HOOK(sub_82270080, GetSamplerStateHook<10>);  // D3DDevice_GetSamplerState_MagFilterZ  // Katamari sub_824DD800; nplus-nx: sampler state 10 getter (N+ table)
BANJO_RENUT_HOOK(sub_8226FEF0, GetSamplerStateHook<11>);  // D3DDevice_GetSamplerState_MinFilterZ  // Katamari sub_824DD670; nplus-nx: sampler state 11 getter (N+ table)
BANJO_RENUT_HOOK(sub_82270170, GetSamplerStateHook<12>);  // D3DDevice_GetSamplerState_SeparateZFilterEnable  // Katamari sub_824DD8F0; nplus-nx: sampler state 12 getter (N+ table)
BANJO_RENUT_HOOK(sub_82270430, GetSamplerStateHook<13>);  // D3DDevice_GetSamplerState_MinMipLevel  // Katamari sub_824DDBB0; nplus-nx: sampler state 13 getter (N+ table)
BANJO_RENUT_HOOK(sub_822705E0, GetSamplerStateHook<14>);  // D3DDevice_GetSamplerState_TrilinearThreshold  // Katamari sub_824DDD60; nplus-nx: sampler state 14 getter (N+ table)
BANJO_RENUT_HOOK(sub_82270258, GetSamplerStateHook<15>);  // D3DDevice_GetSamplerState_AnisotropyBias  // Katamari sub_824DD9D8; nplus-nx: sampler state 15 getter (N+ table)
BANJO_RENUT_HOOK(sub_82270638, GetSamplerStateHook<16>);  // D3DDevice_GetSamplerState_HGradientExpBias  // Katamari sub_824DDDB8; nplus-nx: sampler state 16 getter (N+ table)
BANJO_RENUT_HOOK(sub_82270690, GetSamplerStateHook<17>);  // D3DDevice_GetSamplerState_VGradientExpBias  // Katamari sub_824DDE10; nplus-nx: sampler state 17 getter (N+ table)
BANJO_RENUT_HOOK(sub_822706E8, GetSamplerStateHook<18>);  // D3DDevice_GetSamplerState_WhiteBorderColorW  // Katamari sub_824DDE68; nplus-nx: sampler state 18 getter (N+ table)
BANJO_RENUT_HOOK(sub_82270748, GetSamplerStateHook<19>);  // D3DDevice_GetSamplerState_PointBorderEnable  // Katamari sub_824DDEC8; nplus-nx: sampler state 19 getter (N+ table)
