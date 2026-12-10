// Maya - USER32 for Septerra Core: the window, its message queue, mouse and keys.
//
// There is no real window: the frontend owns it and sends input as host events,
// which become the Windows messages the game's window procedure expects.
// Follows the behaviour of WinApi-user32.c from SR-Septerra by Roman Pauer (MIT).
#include "runtime/host.h"
#include "runtime/runtime.h"
#include "x86/cpu.h"
#include "WinApi.h"
#include "WinApi-user32.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

#define PSEUDO_HANDLE_MAIN_WINDOW ((void*)1ul)

#define WM_NULL 0x0000
#define WM_SETFOCUS 0x0007
#define WM_KILLFOCUS 0x0008
#define WM_QUIT 0x0012
#define WM_KEYDOWN 0x0100
#define WM_KEYUP 0x0101
#define WM_SYSCOMMAND 0x0112
#define WM_TIMER 0x0113
#define WM_MOUSEMOVE 0x0200
#define WM_LBUTTONDOWN 0x0201
#define WM_LBUTTONUP 0x0202
#define WM_LBUTTONDBLCLK 0x0203
#define WM_RBUTTONDOWN 0x0204
#define WM_RBUTTONUP 0x0205
#define WM_RBUTTONDBLCLK 0x0206
#define WM_MBUTTONDOWN 0x0207
#define WM_MBUTTONUP 0x0208
#define WM_MBUTTONDBLCLK 0x0209
#define WM_USER 0x0400
#define WM_APP 0x8000
#define SC_CLOSE 0xF060
#define MK_LBUTTON 0x0001
#define MK_RBUTTON 0x0002
#define MK_SHIFT 0x0004
#define MK_CONTROL 0x0008
#define MK_MBUTTON 0x0010
#define SM_CXSCREEN 0
#define SM_CYSCREEN 1
#define SM_SWAPBUTTON 23
#define VK_SHIFT 0x10
#define VK_CONTROL 0x11
#define VK_CAPITAL 0x14
#define MB_TYPEMASK 0x0000000Fu

namespace {

struct point { uint32_t x, y; };
struct rect { int32_t left, top, right, bottom; };
struct msg {
    PTR32(void) hwnd;
    uint32_t message;
    uint32_t wParam;
    int32_t lParam;
    uint32_t time;
    point pt;
};
struct wndclassa {
    uint32_t style;
    PTR32(void) lpfnWndProc;
    int32_t cbClsExtra, cbWndExtra;
    PTR32(void) hInstance, hIcon, hCursor, hbrBackground;
    PTR32(const char) lpszMenuName, lpszClassName;
};

uint32_t g_wndproc = 0;
int g_cursor_visibility = 0;
uint32_t g_message_time = 0;
bool g_quit_posted = false;
int g_quit_code = 0;

// double clicks
uint32_t g_last_click_time[3] = {};
int g_last_click_x[3] = {}, g_last_click_y[3] = {};
bool g_last_click_valid[3] = {};

uint32_t mouse_flags() {
    uint32_t w = 0;
    if (host::key_down(0x01)) w |= MK_LBUTTON;
    if (host::key_down(0x02)) w |= MK_RBUTTON;
    if (host::key_down(0x04)) w |= MK_MBUTTON;
    if (host::key_down(VK_SHIFT)) w |= MK_SHIFT;
    if (host::key_down(VK_CONTROL)) w |= MK_CONTROL;
    return w;
}

// Turns a host event into a message. `remove`: the message is taken off the queue,
// so state such as double-click detection advances.
void translate(msg* m, const host::Event& e, bool remove) {
    std::memset(static_cast<void*>(m), 0, sizeof(*m));
    m->hwnd = PSEUDO_HANDLE_MAIN_WINDOW;
    m->time = host::ticks_ms();
    int mx, my;
    host::mouse_pos(mx, my);
    m->pt.x = (uint32_t)mx;
    m->pt.y = (uint32_t)my;
    switch (e.type) {
    case host::EV_MOUSE_MOVE:
        m->message = WM_MOUSEMOVE;
        m->wParam = mouse_flags();
        m->lParam = (e.x & 0xFFFF) | ((e.y & 0xFFFF) << 16);
        break;
    case host::EV_MOUSE_BUTTON: {
        int b = e.button < 0 || e.button > 2 ? 0 : e.button;
        bool dbl = false;
        if (e.down) {
            uint32_t now = host::ticks_ms();
            if (g_last_click_valid[b] && now - g_last_click_time[b] <= 500 &&
                std::abs(e.x - g_last_click_x[b]) <= 10 && std::abs(e.y - g_last_click_y[b]) <= 10) {
                dbl = true;
                if (remove) g_last_click_valid[b] = false;
            } else if (remove) {
                g_last_click_valid[b] = true;
                g_last_click_time[b] = now;
                g_last_click_x[b] = e.x;
                g_last_click_y[b] = e.y;
            }
        }
        static const uint32_t down[3] = {WM_LBUTTONDOWN, WM_RBUTTONDOWN, WM_MBUTTONDOWN};
        static const uint32_t up[3] = {WM_LBUTTONUP, WM_RBUTTONUP, WM_MBUTTONUP};
        static const uint32_t dblm[3] = {WM_LBUTTONDBLCLK, WM_RBUTTONDBLCLK, WM_MBUTTONDBLCLK};
        m->message = e.down ? (dbl ? dblm[b] : down[b]) : up[b];
        m->wParam = mouse_flags();
        m->lParam = (e.x & 0xFFFF) | ((e.y & 0xFFFF) << 16);
        break;
    }
    case host::EV_KEY:
        m->message = e.down ? WM_KEYDOWN : WM_KEYUP;
        m->wParam = (uint32_t)e.vkey;
        m->lParam = (int32_t)((uint32_t)e.scancode << 16);
        if (!e.down) m->lParam |= (int32_t)(1u | (1u << 30) | (1u << 31));
        else m->lParam |= 1;
        break;
    case host::EV_FOCUS:
        m->message = e.down ? WM_SETFOCUS : WM_KILLFOCUS;
        break;
    case host::EV_QUIT:
        m->message = WM_SYSCOMMAND;
        m->wParam = SC_CLOSE;
        break;
    case host::EV_APP:
        m->message = WM_APP + (uint32_t)e.code;
        break;
    default:
        m->message = WM_NULL;
        break;
    }
}

bool next_message(msg* m, bool remove, bool wait) {
    if (g_quit_posted) {
        if (m) {
            std::memset(static_cast<void*>(m), 0, sizeof(*m));
            m->hwnd = PSEUDO_HANDLE_MAIN_WINDOW;
            m->message = WM_QUIT;
            m->wParam = (uint32_t)g_quit_code;
        }
        if (remove) g_quit_posted = false;
        return true;
    }
    host::Event e;
    if (!host::pop_event(e, remove, wait)) return false;
    if (m) translate(m, e, remove);
    return true;
}

}  // namespace

extern "C" {

uint32_t CCALL AdjustWindowRectEx_c(void*, uint32_t, uint32_t, uint32_t) { return 1; }
uint32_t CCALL ClipCursor_c(const void*) { return 1; }

void* CCALL CreateWindowExA_c(uint32_t, const char*, const char*, uint32_t, int32_t, int32_t, int32_t, int32_t,
                              void*, void*, void*, void*) {
    return PSEUDO_HANDLE_MAIN_WINDOW;
}

uint32_t CCALL DefWindowProcA_c(void*, uint32_t, uint32_t, uint32_t) { return 0; }
uint32_t CCALL DestroyWindow_c(void*) { return 1; }

uint32_t CCALL DispatchMessageA_c(void* lpMsg) {
    if (!lpMsg) return 0;
    msg* m = static_cast<msg*>(lpMsg);
    if (m->message == WM_QUIT && !g_wndproc) host::game_exit((int)m->wParam);
    if (!g_wndproc) return 0;
    uint32_t args[4] = {x86::gaddr((void*)m->hwnd), m->message, m->wParam, (uint32_t)m->lParam};
    return x86::call(x86::this_cpu(), g_wndproc, 4, args);
}

int16_t CCALL GetAsyncKeyState_c(int32_t vKey) { return host::key_down(vKey) ? (int16_t)0x8000 : 0; }
int16_t CCALL GetKeyState_c(int32_t vKey) {
    if (vKey == VK_CAPITAL) return 0;
    return host::key_down(vKey) ? (int16_t)0x8000 : 0;
}

uint32_t CCALL GetCursorPos_c(void* lpPoint) {
    if (!lpPoint) return 0;
    int x, y;
    host::mouse_pos(x, y);
    static_cast<point*>(lpPoint)->x = (uint32_t)x;
    static_cast<point*>(lpPoint)->y = (uint32_t)y;
    return 1;
}

uint32_t CCALL GetMessageA_c(void* lpMsg, void*, uint32_t, uint32_t) {
    if (!lpMsg) { Winapi_SetLastError(ERROR_INVALID_PARAMETER); return (uint32_t)-1; }
    host::checkpoint();
    next_message(static_cast<msg*>(lpMsg), true, true);
    g_message_time = host::ticks_ms();
    return static_cast<msg*>(lpMsg)->message == WM_QUIT ? 0 : 1;
}

uint32_t CCALL GetMessagePos_c(void) {
    int x, y;
    host::mouse_pos(x, y);
    return (uint32_t)((x & 0xFFFF) | ((y & 0xFFFF) << 16));
}
uint32_t CCALL GetMessageTime_c(void) { return g_message_time; }

int32_t CCALL GetSystemMetrics_c(int32_t n) {
    switch (n) {
    case SM_CXSCREEN: return host::kGameW;
    case SM_CYSCREEN: return host::kGameH;
    default: return 0;
    }
}

void* CCALL LoadCursorA_c(void*, PTR32(const char) name) {
    uint32_t id = GET_PTR32_VALUE(name);
    if (id == 32514) return (void*)(uintptr_t)32514;  // IDC_WAIT
    Winapi_SetLastError(ERROR_INVALID_PARAMETER);
    return nullptr;
}
void* CCALL LoadIconA_c(void*, PTR32(const char)) { Winapi_SetLastError(ERROR_INVALID_PARAMETER); return nullptr; }
void* CCALL LoadImageA_c(void*, const char*, uint32_t, int32_t, int32_t, uint32_t) { Winapi_SetLastError(ERROR_FILE_NOT_FOUND); return nullptr; }

uint32_t CCALL MessageBoxA_c(void*, const char* text, const char* caption, uint32_t type) {
    return (uint32_t)host::message_box(text ? text : "", caption ? caption : "Septerra Core", type);
}

uint32_t CCALL OffsetRect_c(void* r_, int32_t dx, int32_t dy) {
    if (!r_) return 0;
    rect* r = static_cast<rect*>(r_);
    r->left += dx; r->right += dx; r->top += dy; r->bottom += dy;
    return 1;
}

uint32_t CCALL PeekMessageA_c(void* lpMsg, void*, uint32_t, uint32_t, uint32_t remove) {
    host::checkpoint();
    if (next_message(static_cast<msg*>(lpMsg), (remove & 1) != 0, false)) return 1;
    runtime::idle_sleep();
    return 0;
}

uint32_t CCALL PostMessageA_c(void* hWnd, uint32_t m, uint32_t, uint32_t) {
    if (hWnd == PSEUDO_HANDLE_MAIN_WINDOW && m >= WM_USER && m < WM_APP) {
        Winapi_SetLastError(ERROR_ACCESS_DENIED);
        return 0;
    }
    return 1;
}

void CCALL PostQuitMessage_c(int32_t code) {
    g_quit_posted = true;
    g_quit_code = code;
}

uint32_t CCALL PtInRect_c(const void* r_, int32_t x, int32_t y) {
    if (!r_) return 0;
    const rect* r = static_cast<const rect*>(r_);
    return (x >= r->left && x < r->right && y >= r->top && y < r->bottom) ? 1 : 0;
}

uint32_t CCALL RegisterClassA_c(void* wc) {
    if (wc) g_wndproc = GET_PTR32_VALUE(static_cast<wndclassa*>(wc)->lpfnWndProc);
    return 1;
}

void* CCALL SetCursor_c(PTR32(void) c) { runtime::set_wait_cursor(GET_PTR32_VALUE(c) == 32514); return nullptr; }
uint32_t CCALL SetCursorPos_c(int32_t x, int32_t y) { runtime::warp_mouse(x, y); return 1; }
void* CCALL SetFocus_c(void* hWnd) { return hWnd; }

int32_t CCALL ShowCursor_c(uint32_t show) {
    g_cursor_visibility += show ? 1 : -1;
    runtime::show_cursor(g_cursor_visibility >= 0);
    return g_cursor_visibility;
}

uint32_t CCALL ShowWindow_c(void*, int32_t) { return 0; }
uint32_t CCALL TranslateMessage_c(void*) { return 0; }
uint32_t CCALL UpdateWindow_c(void*) { return 1; }
uint32_t CCALL ValidateRect_c(void*, const void*) { return 1; }

uint32_t CCALL WaitMessage_c(void) {
    host::checkpoint();
    host::Event e;
    host::pop_event(e, false, true);
    return 1;
}

}  // extern "C"
