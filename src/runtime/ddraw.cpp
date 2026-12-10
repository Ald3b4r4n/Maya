// Maya - DirectDraw for Septerra Core
//
// Septerra Core draws everything itself into 16-bit (RGB565) surfaces and uses
// DirectDraw only to own them, copy between them (Blt) and show the back buffer
// (Flip). Here the surfaces are plain pixel buffers in guest memory and a finished
// frame goes to the frontend through host::present().
//
// Follows the behaviour of WinApi-ddraw.c from SR-Septerra by Roman Pauer (MIT).
#include "runtime/host.h"
#include "runtime/runtime.h"
#include "x86/cpu.h"
#include <cstdio>
#include <cstring>

#include "Game-Memory.h"
#include "WinApi-ddraw.h"

#define E_NOINTERFACE ((uint32_t)0x80004002L)
#define E_POINTER ((uint32_t)0x80004003L)
#define E_OUTOFMEMORY ((uint32_t)0x8007000EL)
#define E_INVALIDARG ((uint32_t)0x80070057L)
#define DD_OK 0
#define MAKE_DDHRESULT(code) ((uint32_t)((1u << 31) | (0x876u << 16) | (code)))
#define DDERR_OUTOFMEMORY E_OUTOFMEMORY
#define DDERR_INVALIDPARAMS E_INVALIDARG
#define DDERR_OUTOFVIDEOMEMORY MAKE_DDHRESULT(380)
#define DDERR_SURFACEBUSY MAKE_DDHRESULT(430)
#define DDERR_UNSUPPORTEDMODE MAKE_DDHRESULT(590)
#define DDERR_UNSUPPORTED ((uint32_t)0x80004001L)

#define DDSCAPS_BACKBUFFER 0x00000004u
#define DDSCAPS_COMPLEX 0x00000008u
#define DDSCAPS_FLIP 0x00000010u
#define DDSCAPS_OFFSCREENPLAIN 0x00000040u
#define DDSCAPS_PRIMARYSURFACE 0x00000200u
#define DDSCAPS_SYSTEMMEMORY 0x00000800u
#define DDSCAPS_VIDEOMEMORY 0x00004000u
#define DDSD_CAPS 0x00000001u
#define DDSD_HEIGHT 0x00000002u
#define DDSD_WIDTH 0x00000004u
#define DDSD_PITCH 0x00000008u
#define DDSD_BACKBUFFERCOUNT 0x00000020u
#define DDSD_LPSURFACE 0x00000800u
#define DDSD_PIXELFORMAT 0x00001000u
#define DDSD_REFRESHRATE 0x00040000u
#define DDPF_RGB 0x00000040u
#define DDBLT_ASYNC 0x00000200u
#define DDBLT_COLORFILL 0x00000400u
#define DDBLT_KEYSRCOVERRIDE 0x00010000u
#define DDBLT_ROP 0x00020000u
#define DDBLT_WAIT 0x01000000u
#define SRCCOPY 0x00CC0020u

struct IDirectDraw_c {
    PTR32(void) lpVtbl;
    uint32_t RefCount;
};

struct IDirectDrawSurface_c {
    PTR32(void) lpVtbl;
    uint32_t RefCount;
    int w, h, pitch;            // pitch in bytes
    uint16_t* pixels;           // guest memory
    int primary, backbuffer;
    IDirectDrawSurface_c* back; // primary: its back buffer
};

namespace {

struct rect { int32_t left, top, right, bottom; };

struct ddpixelformat {
    uint32_t dwSize, dwFlags, dwFourCC, dwRGBBitCount, dwRBitMask, dwGBitMask, dwBBitMask, dwRGBAlphaBitMask;
};
struct ddsurfacedesc {
    uint32_t dwSize, dwFlags, dwHeight, dwWidth;
    int32_t lPitch;
    uint32_t dwBackBufferCount, dwRefreshRate, dwAlphaBitDepth, dwReserved;
    uint32_t lpSurface;
    uint32_t ck[8];
    ddpixelformat ddpfPixelFormat;
    uint32_t ddsCaps;
};
static_assert(sizeof(ddsurfacedesc) == 108, "DDSURFACEDESC is 108 bytes");

struct ddbltfx {
    uint32_t dwSize, dwDDFX, dwROP, dwDDROP, dwRotationAngle, dwZBufferOpCode, dwZBufferLow, dwZBufferHigh;
    uint32_t dwZBufferBaseDest, dwZDestConstBitDepth, dwZDestConst, dwZSrcConstBitDepth, dwZSrcConst;
    uint32_t dwAlphaEdgeBlendBitDepth, dwAlphaEdgeBlend, dwReserved, dwAlphaDestConstBitDepth, dwAlphaDestConst;
    uint32_t dwAlphaSrcConstBitDepth, dwAlphaSrcConst, dwFillColor;
    uint32_t ckDestLow, ckDestHigh, ckSrcLow, ckSrcHigh;
};

uint32_t g_ddraw_vtbl = 0, g_surface_vtbl = 0;

IDirectDrawSurface_c* new_surface(int w, int h) {
    auto* s = static_cast<IDirectDrawSurface_c*>(x86_malloc(sizeof(IDirectDrawSurface_c)));
    if (!s) return nullptr;
    std::memset(static_cast<void*>(s), 0, sizeof(*s));
    s->lpVtbl = (void*)(uintptr_t)g_surface_vtbl;
    s->RefCount = 1;
    s->w = w;
    s->h = h;
    s->pitch = (w * 2 + 3) & ~3;
    s->pixels = static_cast<uint16_t*>(x86_malloc((uint32_t)(s->pitch * h + 32)));
    if (!s->pixels) { x86_free(s); return nullptr; }
    std::memset(s->pixels, 0, (size_t)s->pitch * h);
    return s;
}

void free_surface(IDirectDrawSurface_c* s) {
    if (!s) return;
    if (s->pixels) x86_free(s->pixels);
    x86_free(s);
}

IDirectDrawSurface_c* pixels_of(IDirectDrawSurface_c* s) { return s->primary ? s->back : s; }

void present(IDirectDrawSurface_c* s) {
    IDirectDrawSurface_c* b = pixels_of(s);
    host::present(b->pixels, b->pitch, b->w, b->h);
    host::on_frame_game_thread();
    host::checkpoint();
}

// Clips a copy of (sw x sh) from (sx, sy) to (dx, dy) against both surfaces.
bool clip(int& sx, int& sy, int& dx, int& dy, int& w, int& h, int sw, int sh, int dw, int dh) {
    if (sx < 0) { dx -= sx; w += sx; sx = 0; }
    if (sy < 0) { dy -= sy; h += sy; sy = 0; }
    if (dx < 0) { sx -= dx; w += dx; dx = 0; }
    if (dy < 0) { sy -= dy; h += dy; dy = 0; }
    if (sx + w > sw) w = sw - sx;
    if (sy + h > sh) h = sh - sy;
    if (dx + w > dw) w = dw - dx;
    if (dy + h > dh) h = dh - dy;
    return w > 0 && h > 0;
}

void fill(IDirectDrawSurface_c* d, const rect* r, uint16_t color) {
    int x0 = 0, y0 = 0, x1 = d->w, y1 = d->h;
    if (r) { x0 = r->left; y0 = r->top; x1 = r->right; y1 = r->bottom; }
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > d->w) x1 = d->w;
    if (y1 > d->h) y1 = d->h;
    for (int y = y0; y < y1; y++) {
        uint16_t* p = reinterpret_cast<uint16_t*>(reinterpret_cast<uint8_t*>(d->pixels) + (size_t)y * d->pitch);
        for (int x = x0; x < x1; x++) p[x] = color;
    }
}

}  // namespace

namespace runtime {
void ddraw_set_vtables(uint32_t ddraw, uint32_t surface) {
    g_ddraw_vtbl = ddraw;
    g_surface_vtbl = surface;
}
}  // namespace runtime

extern "C" {

uint32_t CCALL DirectDrawCreate_c(void* lpGUID, PTR32(struct IDirectDraw_c)* lplpDD, void* pUnkOuter) {
    if (lpGUID || pUnkOuter || !lplpDD) return DDERR_INVALIDPARAMS;
    auto* dd = static_cast<IDirectDraw_c*>(x86_malloc(sizeof(IDirectDraw_c)));
    if (!dd) return DDERR_OUTOFMEMORY;
    dd->lpVtbl = (void*)(uintptr_t)g_ddraw_vtbl;
    dd->RefCount = 1;
    *lplpDD = dd;
    return DD_OK;
}

uint32_t CCALL IDirectDraw_QueryInterface_c(struct IDirectDraw_c*, void*, PTR32(void)* ppvObj) {
    return ppvObj ? E_NOINTERFACE : E_POINTER;
}
uint32_t CCALL IDirectDraw_AddRef_c(struct IDirectDraw_c* t) { return t ? ++t->RefCount : 0; }
uint32_t CCALL IDirectDraw_Release_c(struct IDirectDraw_c* t) {
    if (!t) return 0;
    if (--t->RefCount == 0) { x86_free(t); return 0; }
    return t->RefCount;
}
uint32_t CCALL IDirectDraw_Compact_c(struct IDirectDraw_c*) { return DD_OK; }
uint32_t CCALL IDirectDraw_CreateClipper_c(struct IDirectDraw_c*, uint32_t, PTR32(void)*, void*) { return DDERR_UNSUPPORTED; }
uint32_t CCALL IDirectDraw_CreatePalette_c(struct IDirectDraw_c*, uint32_t, void*, PTR32(void)*, void*) { return DDERR_UNSUPPORTED; }

uint32_t CCALL IDirectDraw_CreateSurface_c(struct IDirectDraw_c* t, struct _ddsurfacedesc* desc_, PTR32(struct IDirectDrawSurface_c)* out, void* pUnkOuter) {
    auto* desc = reinterpret_cast<ddsurfacedesc*>(desc_);
    if (!t || !desc || !out || pUnkOuter) return DDERR_INVALIDPARAMS;
    if (desc->dwSize != 108 || !(desc->dwFlags & DDSD_CAPS)) return DDERR_INVALIDPARAMS;
    if (desc->ddsCaps & DDSCAPS_PRIMARYSURFACE) {
        auto* p = static_cast<IDirectDrawSurface_c*>(x86_malloc(sizeof(IDirectDrawSurface_c)));
        if (!p) return DDERR_OUTOFMEMORY;
        std::memset(static_cast<void*>(p), 0, sizeof(*p));
        p->lpVtbl = (void*)(uintptr_t)g_surface_vtbl;
        p->RefCount = 1;
        p->primary = 1;
        p->w = host::kGameW;
        p->h = host::kGameH;
        p->back = new_surface(host::kGameW, host::kGameH);
        if (!p->back) { x86_free(p); return DDERR_OUTOFVIDEOMEMORY; }
        p->back->backbuffer = 1;
        p->pitch = p->back->pitch;
        *out = p;
        return DD_OK;
    }
    if ((desc->dwFlags & (DDSD_WIDTH | DDSD_HEIGHT)) != (DDSD_WIDTH | DDSD_HEIGHT)) return DDERR_INVALIDPARAMS;
    if ((desc->dwFlags & DDSD_PIXELFORMAT) && desc->ddpfPixelFormat.dwRGBBitCount != 16) {
        std::fprintf(stderr, "ddraw: %u-bit surface requested\n", desc->ddpfPixelFormat.dwRGBBitCount);
        return DDERR_UNSUPPORTEDMODE;
    }
    auto* s = new_surface((int)desc->dwWidth, (int)desc->dwHeight);
    if (!s) return DDERR_OUTOFVIDEOMEMORY;
    *out = s;
    return DD_OK;
}

uint32_t CCALL IDirectDraw_DuplicateSurface_c(struct IDirectDraw_c*, struct IDirectDrawSurface_c*, PTR32(struct IDirectDrawSurface_c)*) { return DDERR_UNSUPPORTED; }
uint32_t CCALL IDirectDraw_EnumDisplayModes_c(struct IDirectDraw_c*, uint32_t, void*, void*, void*) { return DDERR_UNSUPPORTED; }
uint32_t CCALL IDirectDraw_EnumSurfaces_c(struct IDirectDraw_c*, uint32_t, void*, void*, void*) { return DDERR_UNSUPPORTED; }
uint32_t CCALL IDirectDraw_FlipToGDISurface_c(struct IDirectDraw_c*) { return DD_OK; }
uint32_t CCALL IDirectDraw_GetCaps_c(struct IDirectDraw_c*, void*, void*) { return DDERR_UNSUPPORTED; }
uint32_t CCALL IDirectDraw_GetDisplayMode_c(struct IDirectDraw_c*, void*) { return DDERR_UNSUPPORTED; }
uint32_t CCALL IDirectDraw_GetFourCCCodes_c(struct IDirectDraw_c*, uint32_t*, uint32_t*) { return DDERR_UNSUPPORTED; }
uint32_t CCALL IDirectDraw_GetGDISurface_c(struct IDirectDraw_c*, PTR32(struct IDirectDrawSurface_c)*) { return DDERR_UNSUPPORTED; }
uint32_t CCALL IDirectDraw_GetMonitorFrequency_c(struct IDirectDraw_c*, uint32_t* f) { if (f) *f = 60; return DD_OK; }
uint32_t CCALL IDirectDraw_GetScanLine_c(struct IDirectDraw_c*, uint32_t* l) { if (l) *l = 0; return DD_OK; }
uint32_t CCALL IDirectDraw_GetVerticalBlankStatus_c(struct IDirectDraw_c*, uint32_t* b) { if (b) *b = 1; return DD_OK; }
uint32_t CCALL IDirectDraw_Initialize_c(struct IDirectDraw_c*, void*) { return DD_OK; }
uint32_t CCALL IDirectDraw_RestoreDisplayMode_c(struct IDirectDraw_c*) { return DD_OK; }
uint32_t CCALL IDirectDraw_SetCooperativeLevel_c(struct IDirectDraw_c* t, void*, uint32_t) { return t ? DD_OK : DDERR_INVALIDPARAMS; }
uint32_t CCALL IDirectDraw_SetDisplayMode_c(struct IDirectDraw_c* t, uint32_t w, uint32_t h, uint32_t bpp) {
    if (!t) return DDERR_INVALIDPARAMS;
    if (bpp != 16 || w != (uint32_t)host::kGameW || h != (uint32_t)host::kGameH) return DDERR_UNSUPPORTEDMODE;
    // Septerra Core waits for the focus before it starts
    host::Event e;
    e.type = host::EV_FOCUS;
    e.down = true;
    host::push_event(e);
    return DD_OK;
}
uint32_t CCALL IDirectDraw_WaitForVerticalBlank_c(struct IDirectDraw_c*, uint32_t, void*) { return DD_OK; }

// ------------------------------------------------------------------ surfaces

uint32_t CCALL IDirectDrawSurface_QueryInterface_c(struct IDirectDrawSurface_c*, void*, PTR32(void)* ppvObj) {
    return ppvObj ? E_NOINTERFACE : E_POINTER;
}
uint32_t CCALL IDirectDrawSurface_AddRef_c(struct IDirectDrawSurface_c* t) { return t ? ++t->RefCount : 0; }
uint32_t CCALL IDirectDrawSurface_Release_c(struct IDirectDrawSurface_c* t) {
    if (!t) return 0;
    if (--t->RefCount) return t->RefCount;
    if (t->primary) { free_surface(t->back); x86_free(t); }
    else if (!t->backbuffer) free_surface(t);
    return 0;
}
uint32_t CCALL IDirectDrawSurface_AddAttachedSurface_c(struct IDirectDrawSurface_c*, struct IDirectDrawSurface_c*) { return DDERR_UNSUPPORTED; }
uint32_t CCALL IDirectDrawSurface_AddOverlayDirtyRect_c(struct IDirectDrawSurface_c*, void*) { return DDERR_UNSUPPORTED; }

uint32_t CCALL IDirectDrawSurface_Blt_c(struct IDirectDrawSurface_c* t, struct _rect* dr_, struct IDirectDrawSurface_c* src,
                                        struct _rect* sr_, uint32_t flags, struct _ddbltfx* fx_) {
    auto* dr = reinterpret_cast<rect*>(dr_);
    auto* sr = reinterpret_cast<rect*>(sr_);
    auto* fx = reinterpret_cast<ddbltfx*>(fx_);
    if (!t) return DDERR_INVALIDPARAMS;
    IDirectDrawSurface_c* d = pixels_of(t);
    if (flags & DDBLT_COLORFILL) {
        if (!fx) return DDERR_INVALIDPARAMS;
        fill(d, dr, (uint16_t)fx->dwFillColor);
        if (t->primary) present(t);
        return DD_OK;
    }
    if (!src) return DDERR_INVALIDPARAMS;
    if (src->primary) return DDERR_SURFACEBUSY;
    bool key = (flags & DDBLT_KEYSRCOVERRIDE) && fx;
    uint16_t ck = key ? (uint16_t)fx->ckSrcLow : 0;

    int sx = 0, sy = 0, w = src->w, h = src->h;
    int dx = 0, dy = 0;
    bool fill_first = false;
    if (sr) { sx = sr->left; sy = sr->top; w = sr->right - sr->left; h = sr->bottom - sr->top; }
    if (dr) {
        dx = dr->left; dy = dr->top;
        int dw = dr->right - dr->left, dh = dr->bottom - dr->top;
        if (sr) {
            if (w > dw) w = dw;
            if (h > dh) h = dh;
            if (dw > w || dh > h) fill_first = true;
        } else {
            w = dw; h = dh;
            if (dw > src->w || dh > src->h) fill_first = true;
        }
        if (fill_first && !key) fill(d, dr, 0);
    }
    if (clip(sx, sy, dx, dy, w, h, src->w, src->h, d->w, d->h)) {
        // A surface copied onto itself (the game scrolls its background this way): when
        // the picture moves down, copy the rows bottom up, and when it moves right on the
        // same rows, copy the pixels right to left, so no row is read after it was written.
        const bool same = src->pixels == d->pixels;
        const bool up = same && dy > sy;
        const bool rtl = same && dy == sy && dx > sx;
        for (int k = 0; k < h; k++) {
            const int y = up ? h - 1 - k : k;
            const uint16_t* s = reinterpret_cast<const uint16_t*>(reinterpret_cast<const uint8_t*>(src->pixels) + (size_t)(sy + y) * src->pitch) + sx;
            uint16_t* p = reinterpret_cast<uint16_t*>(reinterpret_cast<uint8_t*>(d->pixels) + (size_t)(dy + y) * d->pitch) + dx;
            if (!key) std::memmove(p, s, (size_t)w * 2);
            else if (rtl) { for (int x = w - 1; x >= 0; x--) if (s[x] != ck) p[x] = s[x]; }
            else for (int x = 0; x < w; x++) if (s[x] != ck) p[x] = s[x];
        }
    }
    runtime::draw_overlays(d->backbuffer || t->primary, d->pixels, d->pitch, d->w, d->h);
    if (t->primary) present(t);
    return DD_OK;
}

uint32_t CCALL IDirectDrawSurface_BltBatch_c(struct IDirectDrawSurface_c*, void*, uint32_t, uint32_t) { return DDERR_UNSUPPORTED; }
uint32_t CCALL IDirectDrawSurface_BltFast_c(struct IDirectDrawSurface_c*, uint32_t, uint32_t, struct IDirectDrawSurface_c*, void*, uint32_t) { return DDERR_UNSUPPORTED; }
uint32_t CCALL IDirectDrawSurface_DeleteAttachedSurface_c(struct IDirectDrawSurface_c*, uint32_t, struct IDirectDrawSurface_c*) { return DDERR_UNSUPPORTED; }
uint32_t CCALL IDirectDrawSurface_EnumAttachedSurfaces_c(struct IDirectDrawSurface_c*, void*, void*) { return DDERR_UNSUPPORTED; }
uint32_t CCALL IDirectDrawSurface_EnumOverlayZOrders_c(struct IDirectDrawSurface_c*, uint32_t, void*, void*) { return DDERR_UNSUPPORTED; }

uint32_t CCALL IDirectDrawSurface_Flip_c(struct IDirectDrawSurface_c* t, struct IDirectDrawSurface_c* over, uint32_t) {
    if (!t || !t->primary || over) return DDERR_INVALIDPARAMS;
    present(t);
    return DD_OK;
}

uint32_t CCALL IDirectDrawSurface_GetAttachedSurface_c(struct IDirectDrawSurface_c* t, struct _ddscaps2* caps, PTR32(struct IDirectDrawSurface_c)* out) {
    if (!t || !caps || !out || !t->primary) return DDERR_INVALIDPARAMS;
    if (*reinterpret_cast<uint32_t*>(caps) != DDSCAPS_BACKBUFFER) return DDERR_INVALIDPARAMS;
    t->back->RefCount++;
    *out = t->back;
    return DD_OK;
}
uint32_t CCALL IDirectDrawSurface_GetBltStatus_c(struct IDirectDrawSurface_c*, uint32_t) { return DD_OK; }
uint32_t CCALL IDirectDrawSurface_GetCaps_c(struct IDirectDrawSurface_c*, void*) { return DDERR_UNSUPPORTED; }
uint32_t CCALL IDirectDrawSurface_GetClipper_c(struct IDirectDrawSurface_c*, PTR32(void)*) { return DDERR_UNSUPPORTED; }
uint32_t CCALL IDirectDrawSurface_GetColorKey_c(struct IDirectDrawSurface_c*, uint32_t, void*) { return DDERR_UNSUPPORTED; }
// The game draws its copyright line on screenshots through a DC; there is none.
uint32_t CCALL IDirectDrawSurface_GetDC_c(struct IDirectDrawSurface_c* t, PTR32(void)* dc) { return (t && dc) ? DDERR_SURFACEBUSY : DDERR_INVALIDPARAMS; }
uint32_t CCALL IDirectDrawSurface_GetFlipStatus_c(struct IDirectDrawSurface_c*, uint32_t) { return DD_OK; }
uint32_t CCALL IDirectDrawSurface_GetOverlayPosition_c(struct IDirectDrawSurface_c*, int32_t*, int32_t*) { return DDERR_UNSUPPORTED; }
uint32_t CCALL IDirectDrawSurface_GetPalette_c(struct IDirectDrawSurface_c*, PTR32(void)*) { return DDERR_UNSUPPORTED; }
uint32_t CCALL IDirectDrawSurface_GetPixelFormat_c(struct IDirectDrawSurface_c* t, void* pf_) {
    auto* pf = static_cast<ddpixelformat*>(pf_);
    if (!t || !pf) return DDERR_INVALIDPARAMS;
    pf->dwSize = 32; pf->dwFlags = DDPF_RGB; pf->dwFourCC = 0; pf->dwRGBBitCount = 16;
    pf->dwRBitMask = 0xF800; pf->dwGBitMask = 0x07E0; pf->dwBBitMask = 0x001F; pf->dwRGBAlphaBitMask = 0;
    return DD_OK;
}

static uint32_t describe(IDirectDrawSurface_c* t, ddsurfacedesc* d) {
    if (d->dwSize != 108) return DDERR_INVALIDPARAMS;
    IDirectDrawSurface_c* s = pixels_of(t);
    d->dwFlags = DDSD_CAPS | DDSD_HEIGHT | DDSD_WIDTH | DDSD_PITCH | DDSD_BACKBUFFERCOUNT | DDSD_REFRESHRATE | DDSD_PIXELFORMAT | DDSD_LPSURFACE;
    d->dwHeight = (uint32_t)s->h;
    d->dwWidth = (uint32_t)s->w;
    d->lPitch = s->pitch;
    d->dwBackBufferCount = t->primary ? 1 : 0;
    d->dwRefreshRate = 60;
    d->ddsCaps = t->primary ? (DDSCAPS_PRIMARYSURFACE | DDSCAPS_VIDEOMEMORY)
               : (t->backbuffer ? (DDSCAPS_BACKBUFFER | DDSCAPS_VIDEOMEMORY) : (DDSCAPS_OFFSCREENPLAIN | DDSCAPS_SYSTEMMEMORY));
    d->ddpfPixelFormat.dwSize = 32;
    d->ddpfPixelFormat.dwFlags = DDPF_RGB;
    d->ddpfPixelFormat.dwRGBBitCount = 16;
    d->ddpfPixelFormat.dwRBitMask = 0xF800;
    d->ddpfPixelFormat.dwGBitMask = 0x07E0;
    d->ddpfPixelFormat.dwBBitMask = 0x001F;
    d->ddpfPixelFormat.dwRGBAlphaBitMask = 0;
    d->lpSurface = x86::gaddr(s->pixels);
    return DD_OK;
}

uint32_t CCALL IDirectDrawSurface_GetSurfaceDesc_c(struct IDirectDrawSurface_c* t, struct _ddsurfacedesc* d) {
    if (!t || !d) return DDERR_INVALIDPARAMS;
    return describe(t, reinterpret_cast<ddsurfacedesc*>(d));
}
uint32_t CCALL IDirectDrawSurface_Initialize_c(struct IDirectDrawSurface_c*, struct IDirectDraw_c*, void*) { return DD_OK; }
uint32_t CCALL IDirectDrawSurface_IsLost_c(struct IDirectDrawSurface_c* t) { return t ? DD_OK : DDERR_INVALIDPARAMS; }
uint32_t CCALL IDirectDrawSurface_Lock_c(struct IDirectDrawSurface_c* t, void* r, struct _ddsurfacedesc* d, uint32_t, void*) {
    if (!t) return DDERR_INVALIDPARAMS;
    if (r) { std::fprintf(stderr, "ddraw: Lock with a rectangle\n"); return DDERR_INVALIDPARAMS; }
    if (d) return describe(t, reinterpret_cast<ddsurfacedesc*>(d));
    return DD_OK;
}
uint32_t CCALL IDirectDrawSurface_ReleaseDC_c(struct IDirectDrawSurface_c*, void*) { return DD_OK; }
uint32_t CCALL IDirectDrawSurface_Restore_c(struct IDirectDrawSurface_c*) { return DD_OK; }
uint32_t CCALL IDirectDrawSurface_SetClipper_c(struct IDirectDrawSurface_c*, void*) { return DD_OK; }
uint32_t CCALL IDirectDrawSurface_SetColorKey_c(struct IDirectDrawSurface_c*, uint32_t, void*) { return DD_OK; }
uint32_t CCALL IDirectDrawSurface_SetOverlayPosition_c(struct IDirectDrawSurface_c*, int32_t, int32_t) { return DDERR_UNSUPPORTED; }
uint32_t CCALL IDirectDrawSurface_SetPalette_c(struct IDirectDrawSurface_c*, void*) { return DDERR_UNSUPPORTED; }
uint32_t CCALL IDirectDrawSurface_Unlock_c(struct IDirectDrawSurface_c* t, void*) {
    if (!t) return DDERR_INVALIDPARAMS;
    if (t->primary) present(t);  // drawn straight onto the screen (loading screens)
    return DD_OK;
}
uint32_t CCALL IDirectDrawSurface_UpdateOverlay_c(struct IDirectDrawSurface_c*, void*, struct IDirectDrawSurface_c*, void*, uint32_t, void*) { return DDERR_UNSUPPORTED; }
uint32_t CCALL IDirectDrawSurface_UpdateOverlayDisplay_c(struct IDirectDrawSurface_c*, uint32_t) { return DDERR_UNSUPPORTED; }
uint32_t CCALL IDirectDrawSurface_UpdateOverlayZOrder_c(struct IDirectDrawSurface_c*, uint32_t, struct IDirectDrawSurface_c*) { return DDERR_UNSUPPORTED; }

}  // extern "C"
