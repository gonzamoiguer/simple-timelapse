// Timelapse - tiny screen timelapse recorder for Windows (plain Win32 + GDI+ + ffmpeg)
// Build: see build.bat
#define _WIN32_WINNT 0x0A00
#define COBJMACROS
#include <windows.h>
#include <windowsx.h>
#include <shlobj.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <stdio.h>
#include <wchar.h>

#define APP       L"Timelapse"
#define REG_PATH  L"Software\\Timelapse"
#define JPG_QUALITY 95
#define WM_FRAME   (WM_APP + 1)       // a decoded video frame, from the player thread
#define WM_PLAYEND (WM_APP + 2)

enum { ID_EVERY = 101, ID_FPS, ID_SCREEN, ID_FOLDER, ID_BROWSE, ID_MAIN, ID_STOP, ID_OPEN, ID_STATUS,
       ID_VIEW, ID_TIMELINE, ID_TIME, ID_RANGE, ID_PLAY, ID_IN, ID_OUT, ID_SAVE, ID_OPEN2, ID_NEW };
enum { TIMER_CAPTURE = 1, TIMER_ENCODE, TIMER_LIVE, TIMER_SEEK };
enum { IDLE, RECORDING, PAUSED, ENCODING, REVIEW, TRIMMING } state = IDLE;

enum { ALWAYS, SETUP, PLAYER };            // which panel a control belongs to
typedef struct { const WCHAR *cls, *text; int id, panel, x, y, w, h; DWORD style; } Ctl;
static const Ctl ctls[] = {
    { L"STATIC",   L"",               ID_VIEW,    ALWAYS,  16,  16, 448, 252, SS_OWNERDRAW },

    { L"STATIC",   L"Record",         0,          SETUP,   16, 287,  88,  20, 0 },
    { L"COMBOBOX", L"",               ID_SCREEN,  SETUP,  108, 284, 356, 240, WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST },
    { L"STATIC",   L"Save in",        0,          SETUP,   16, 321,  88,  20, 0 },
    { L"EDIT",     L"",               ID_FOLDER,  SETUP,  108, 318, 316,  24, WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL },
    { L"BUTTON",   L"...",            ID_BROWSE,  SETUP,  430, 317,  34,  26, WS_TABSTOP },
    { L"STATIC",   L"Capture every",  0,          SETUP,   16, 355,  88,  20, 0 },
    { L"EDIT",     L"",               ID_EVERY,   SETUP,  108, 352,  56,  24, WS_BORDER | WS_TABSTOP | ES_CENTER },
    { L"STATIC",   L"seconds",        0,          SETUP,  172, 355,  60,  20, 0 },
    { L"STATIC",   L"Video FPS",      0,          SETUP,  336, 355,  64,  20, 0 },
    { L"EDIT",     L"",               ID_FPS,     SETUP,  408, 352,  56,  24, WS_BORDER | WS_TABSTOP | ES_CENTER | ES_NUMBER },
    { L"BUTTON",   L"Start",          ID_MAIN,    SETUP,   16, 392, 144,  34, WS_TABSTOP },
    { L"BUTTON",   L"Stop",           ID_STOP,    SETUP,  168, 392, 144,  34, WS_TABSTOP },
    { L"BUTTON",   L"Open folder",    ID_OPEN,    SETUP,  320, 392, 144,  34, WS_TABSTOP },

    { L"STATIC",   L"",               ID_TIMELINE,PLAYER,  16, 278, 448,  34, SS_OWNERDRAW },
    { L"STATIC",   L"",               ID_TIME,    PLAYER,  16, 318, 170,  20, SS_NOPREFIX },
    { L"STATIC",   L"",               ID_RANGE,   PLAYER, 190, 318, 274,  20, SS_NOPREFIX | SS_RIGHT },
    { L"BUTTON",   L"Play",           ID_PLAY,    PLAYER,  16, 346, 144,  34, WS_TABSTOP },
    { L"BUTTON",   L"Set start",      ID_IN,      PLAYER, 168, 346, 144,  34, WS_TABSTOP },
    { L"BUTTON",   L"Set end",        ID_OUT,     PLAYER, 320, 346, 144,  34, WS_TABSTOP },
    { L"BUTTON",   L"Save trimmed",   ID_SAVE,    PLAYER,  16, 392, 144,  34, WS_TABSTOP },
    { L"BUTTON",   L"Open folder",    ID_OPEN2,   PLAYER, 168, 392, 144,  34, WS_TABSTOP },
    { L"BUTTON",   L"New recording",  ID_NEW,     PLAYER, 320, 392, 144,  34, WS_TABSTOP },

    { L"STATIC",   L"",               ID_STATUS,  ALWAYS,  16, 438, 448,  20, SS_ENDELLIPSIS | SS_NOPREFIX },
};
#define NCTLS  (sizeof ctls / sizeof *ctls)
#define CLIENT_W 480
#define CLIENT_H 468

static HWND win, hctl[NCTLS];
static HFONT font;
static int dpi = 96;
static RECT screens[17], area;             // screens[0] = all screens together
static HWND wins[64], target;              // windows offered in the list; the one being recorded (NULL = screen)
static int nscreens, nwins, frames, fps;
static BOOL noSource;                      // the chosen window can't be captured right now
static WCHAR folder[MAX_PATH], name[64], session[MAX_PATH], ffmpeg[MAX_PATH];
static WCHAR outName[80];                  // video being written, without folder
static HANDLE encoder;
static BOOL closeWhenDone;

// Preview image, already scaled to fit the preview box
static HDC viewDC;
static HBITMAP viewBmp;
static void *viewPx;
static int viewW, viewH;

// Player: cur/in/out are frame numbers starting at 0, "out" is included
static int cur, trimIn, trimOut, drag;
static HANDLE playProc;
static volatile LONG playId, queued;

// ---- GDI+ flat API (only what we need) ----
typedef struct { UINT32 ver; void *cb; BOOL noThread, noCodecs; } GpInput;
typedef struct { UINT count; struct { GUID guid; ULONG n, type; void *value; } p[1]; } GpParams;
int WINAPI GdiplusStartup(ULONG_PTR *, const GpInput *, void *);
int WINAPI GdipCreateBitmapFromHBITMAP(HBITMAP, HPALETTE, void **);
int WINAPI GdipSaveImageToFile(void *, const WCHAR *, const CLSID *, const GpParams *);
int WINAPI GdipDisposeImage(void *);
int WINAPI GdipCreateBitmapFromFile(const WCHAR *, void **);
int WINAPI GdipCreateFromHDC(HDC, void **);
int WINAPI GdipSetInterpolationMode(void *, int);
int WINAPI GdipDrawImageRectI(void *, void *, int, int, int, int);
int WINAPI GdipDeleteGraphics(void *);

static BOOL saveJpg(HBITMAP bmp, const WCHAR *path) {
    static const CLSID jpg = {0x557cf401,0x1a04,0x11d3,{0x9a,0x73,0x00,0x00,0xf8,0x1e,0xf3,0x2e}};
    static ULONG quality = JPG_QUALITY;
    static const GpParams params = { 1, {{ {0x1d5be4b5,0xfa4a,0x452d,{0x9c,0xdd,0x5d,0xb3,0x51,0x05,0xe7,0xeb}}, 1, 4, &quality }} };
    void *img;
    if (GdipCreateBitmapFromHBITMAP(bmp, NULL, &img)) return FALSE;
    BOOL ok = GdipSaveImageToFile(img, path, &jpg, &params) == 0;
    GdipDisposeImage(img);
    return ok;
}

// ---- small helpers ----
static HWND ctl(int id) { return GetDlgItem(win, id); }
static int S(int v) { return MulDiv(v, dpi, 96); }
static void redraw(int id) { InvalidateRect(ctl(id), NULL, FALSE); }

static void status(const WCHAR *fmt, ...) {
    WCHAR s[600]; va_list a;
    va_start(a, fmt); _vsnwprintf(s, 599, fmt, a); va_end(a);
    s[599] = 0;
    SetWindowTextW(ctl(ID_STATUS), s);
}

static double getEvery(void) {              // accepts "0.5" and "0,5"
    WCHAR s[32], *c;
    GetWindowTextW(ctl(ID_EVERY), s, 32);
    if ((c = wcschr(s, L','))) *c = L'.';
    double v = wcstod(s, &c);
    return *c == 0 && v >= 0.1 && v <= 86400 ? v : 0;
}

static int getFps(void) {
    int v = GetDlgItemInt(win, ID_FPS, NULL, FALSE);
    return v >= 1 && v <= 240 ? v : 0;
}

static void showEstimate(void) {
    double every = getEvery(); int f = getFps();
    if (state != IDLE) return;
    if (!every)  { status(L"Seconds must be between 0.1 and 86400"); return; }
    if (!f)      { status(L"Video FPS must be between 1 and 240"); return; }
    double s = 3600 / every / f;
    if (s < 90) status(L"1 hour of work = %.0f s of video", s);
    else        status(L"1 hour of work = %.1f min of video", s / 60);
}

static void setState(int s) {
    state = s;
    BOOL idle = s == IDLE, player = s == REVIEW || s == TRIMMING;
    for (size_t i = 0; i < NCTLS; i++)
        if (ctls[i].panel) ShowWindow(hctl[i], (ctls[i].panel == PLAYER) == player ? SW_SHOWNA : SW_HIDE);
    SetWindowTextW(ctl(ID_MAIN), s == RECORDING ? L"Pause" : s == PAUSED ? L"Resume" : L"Start");
    EnableWindow(ctl(ID_MAIN), s != ENCODING);
    EnableWindow(ctl(ID_STOP), s == RECORDING || s == PAUSED);
    EnableWindow(ctl(ID_EVERY), idle || s == PAUSED);
    EnableWindow(ctl(ID_FPS), s != ENCODING);
    EnableWindow(ctl(ID_SCREEN), idle);
    EnableWindow(ctl(ID_FOLDER), idle);
    EnableWindow(ctl(ID_BROWSE), idle);
    EnableWindow(ctl(ID_IN), s == REVIEW);
    EnableWindow(ctl(ID_OUT), s == REVIEW);
    EnableWindow(ctl(ID_NEW), s == REVIEW);
    EnableWindow(ctl(ID_SAVE), s == REVIEW && (trimIn > 0 || trimOut < frames - 1));
    SetWindowTextW(win, s == RECORDING ? L"\u25CF Recording - " APP : s == PAUSED ? L"Paused - " APP : APP);
    if (idle) SetTimer(win, TIMER_LIVE, 1000, NULL); else KillTimer(win, TIMER_LIVE);
    redraw(ID_VIEW);
}

// ---- preview ----
// Makes the preview bitmap match the shape of a w x h image
static void fitView(int w, int h) {
    int bw = S(448), bh = S(252);
    int nw = bw, nh = MulDiv(bw, h, w);
    if (nh > bh) { nh = bh; nw = MulDiv(bh, w, h); }
    if (nw < 1) nw = 1;
    if (nh < 1) nh = 1;
    if (viewBmp && nw == viewW && nh == viewH) return;
    BITMAPINFO bi = { { sizeof bi.bmiHeader, nw, -nh, 1, 32, BI_RGB } };
    HBITMAP b = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, &viewPx, NULL, 0);
    if (!viewDC) viewDC = CreateCompatibleDC(NULL);
    SelectObject(viewDC, b);
    if (viewBmp) DeleteObject(viewBmp);
    viewBmp = b; viewW = nw; viewH = nh;
}

static void viewFromDC(HDC src, int w, int h) {
    fitView(w, h);
    SetStretchBltMode(viewDC, HALFTONE);
    SetBrushOrgEx(viewDC, 0, 0, NULL);
    StretchBlt(viewDC, 0, 0, viewW, viewH, src, 0, 0, w, h, SRCCOPY);
    redraw(ID_VIEW);
}

static void viewFrame(int n) {              // shows a saved image
    WCHAR path[MAX_PATH + 16]; void *img, *g;
    swprintf(path, MAX_PATH + 16, L"%ls\\%06d.jpg", session, n + 1);
    if (GdipCreateBitmapFromFile(path, &img)) return;
    fitView(area.right - area.left, area.bottom - area.top);
    if (!GdipCreateFromHDC(viewDC, &g)) {
        GdipSetInterpolationMode(g, 6);     // high quality bilinear
        GdipDrawImageRectI(g, img, 0, 0, viewW, viewH);
        GdipDeleteGraphics(g);
    }
    GdipDisposeImage(img);
    redraw(ID_VIEW);
}

// ---- what to record: the list holds the screens first, then the windows ----
static HWND chosenWindow(void) {
    int i = (int)SendMessageW(ctl(ID_SCREEN), CB_GETCURSEL, 0, 0) - nscreens;
    return i >= 0 && i < nwins ? wins[i] : NULL;
}

// Where a window is on screen, without its invisible borders. Fails if it can't be captured now
static BOOL windowArea(HWND t, RECT *r) {
    if (!IsWindowVisible(t) || IsIconic(t) || IsHungAppWindow(t)) return FALSE;
    if (FAILED(DwmGetWindowAttribute(t, DWMWA_EXTENDED_FRAME_BOUNDS, r, sizeof *r)) && !GetWindowRect(t, r)) return FALSE;
    return !IsRectEmpty(r);
}

static BOOL chosenArea(HWND t, RECT *r) {
    if (t) return windowArea(t, r);
    int i = (int)SendMessageW(ctl(ID_SCREEN), CB_GETCURSEL, 0, 0);
    *r = screens[i > 0 && i < nscreens ? i : 0];
    return TRUE;
}

static BOOL locked(void) {
    HDESK d = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
    if (d) CloseDesktop(d);
    return !d;
}

// Copies window t (even if other windows cover it), or the screen if t is NULL, into a w x h image.
// r is the source on screen. A window resized while recording is scaled to fit; dst says where it ended up
static BOOL grab(HDC mem, HDC scr, HWND t, const RECT *r, int w, int h, RECT *dst) {
    SetRect(dst, 0, 0, w, h);
    if (!t) return BitBlt(mem, 0, 0, w, h, scr, r->left, r->top, SRCCOPY);
    RECT full;
    if (locked() || !GetWindowRect(t, &full)) return FALSE;
    int sw = r->right - r->left, sh = r->bottom - r->top;
    HDC tmp = CreateCompatibleDC(scr);
    HBITMAP bmp = CreateCompatibleBitmap(scr, full.right - full.left, full.bottom - full.top);
    HGDIOBJ old = SelectObject(tmp, bmp);
    BOOL ok = bmp && PrintWindow(t, tmp, 2);        // PW_RENDERFULLCONTENT: needed for browsers and other GPU-drawn apps
    if (ok) {
        int dw = w, dh = MulDiv(w, sh, sw);
        if (dh > h) { dh = h; dw = MulDiv(h, sw, sh); }
        if (sw == w && sh == h) { dw = w; dh = h; }
        SetRect(dst, (w - dw) / 2, (h - dh) / 2, (w - dw) / 2 + dw, (h - dh) / 2 + dh);
        PatBlt(mem, 0, 0, w, h, BLACKNESS);
        SetStretchBltMode(mem, HALFTONE);
        SetBrushOrgEx(mem, 0, 0, NULL);
        ok = StretchBlt(mem, dst->left, dst->top, dw, dh, tmp, r->left - full.left, r->top - full.top, sw, sh, SRCCOPY);
    }
    SelectObject(tmp, old);
    DeleteObject(bmp); DeleteDC(tmp);
    return ok;
}

static void liveView(void) {
    if (state != IDLE || IsIconic(win)) return;
    HWND t = chosenWindow();
    RECT r, dst;
    BOOL ok = chosenArea(t, &r);
    if (ok) {
        int w = r.right - r.left, h = r.bottom - r.top;
        HDC scr = GetDC(NULL), mem = CreateCompatibleDC(scr);
        HBITMAP bmp = CreateCompatibleBitmap(scr, w, h);
        HGDIOBJ old = SelectObject(mem, bmp);
        ok = bmp && grab(mem, scr, t, &r, w, h, &dst);
        if (ok) viewFromDC(mem, w, h);
        SelectObject(mem, old);
        DeleteObject(bmp); DeleteDC(mem); ReleaseDC(NULL, scr);
    }
    noSource = t && !ok;
    if (noSource) redraw(ID_VIEW);
}

static void fill(HDC dc, int x, int y, int w, int h, COLORREF c) {
    RECT r = { x, y, x + w, y + h };
    SetDCBrushColor(dc, c);
    FillRect(dc, &r, GetStockObject(DC_BRUSH));
}

static void drawView(HDC dc, int w, int h) {
    fill(dc, 0, 0, w, h, RGB(24, 26, 30));
    BOOL none = state == IDLE && noSource;
    if (viewBmp && !none) BitBlt(dc, (w - viewW) / 2, (h - viewH) / 2, viewW, viewH, viewDC, 0, 0, SRCCOPY);
    const WCHAR *tag = none ? L"This window is minimized or closed" : state == IDLE ? L"Live preview" : state < REVIEW ? L"Last captured frame" : NULL;
    if (!tag) return;
    SIZE z;
    GetTextExtentPoint32W(dc, tag, lstrlenW(tag), &z);
    int dot = state == RECORDING ? S(14) : 0, bh = z.cy + S(6);
    fill(dc, S(8), S(8), z.cx + S(16) + dot, bh, RGB(24, 26, 30));
    if (dot) {
        SelectObject(dc, GetStockObject(DC_BRUSH)); SelectObject(dc, GetStockObject(NULL_PEN));
        SetDCBrushColor(dc, RGB(255, 75, 62));
        int y = S(8) + bh / 2;
        Ellipse(dc, S(15), y - S(4), S(24), y + S(5));
    }
    SetTextColor(dc, RGB(240, 240, 240));
    TextOutW(dc, S(16) + dot, S(11), tag, lstrlenW(tag));
}

// ---- timeline ----
#define HANDLE_W S(9)
static int frameX(int n, int w) { return HANDLE_W + (frames > 1 ? MulDiv(n, w - 2 * HANDLE_W, frames - 1) : 0); }

static void drawTimeline(HDC dc, int w, int h) {
    int a = frameX(trimIn, w), b = frameX(trimOut, w), c = frameX(cur, w), y = S(6), bh = h - 2 * y;
    fill(dc, 0, 0, w, h, RGB(255, 255, 255));
    fill(dc, HANDLE_W, y, w - 2 * HANDLE_W, bh, RGB(225, 228, 232));
    fill(dc, a, y, b - a, bh, RGB(168, 205, 245));
    fill(dc, a - HANDLE_W, y, HANDLE_W, bh, RGB(0, 95, 184));
    fill(dc, b, y, HANDLE_W, bh, RGB(0, 95, 184));
    fill(dc, a - HANDLE_W / 2 - 1, y + bh / 3, S(2), bh / 3, RGB(255, 255, 255));
    fill(dc, b + HANDLE_W / 2 - 1, y + bh / 3, S(2), bh / 3, RGB(255, 255, 255));
    fill(dc, c - 1, 0, S(3), h, RGB(32, 36, 43));
}

static void timeStr(WCHAR *s, int n) {      // n frames as m:ss.cc
    int cs = (int)(n * 100LL / fps);
    swprintf(s, 24, L"%d:%02d.%02d", cs / 6000, cs / 100 % 60, cs % 100);
}

static void showTimes(void) {
    WCHAR a[24], b[24], c[24], s[120];
    timeStr(a, cur); timeStr(b, frames);
    swprintf(s, 120, L"%ls / %ls", a, b);
    SetWindowTextW(ctl(ID_TIME), s);
    timeStr(a, trimIn); timeStr(b, trimOut + 1); timeStr(c, trimOut + 1 - trimIn);
    swprintf(s, 120, L"Keep %ls to %ls (%ls)", a, b, c);
    SetWindowTextW(ctl(ID_RANGE), s);
    EnableWindow(ctl(ID_SAVE), state == REVIEW && (trimIn > 0 || trimOut < frames - 1));
    redraw(ID_TIMELINE);
}

// ---- player: ffmpeg decodes the video and pipes small raw frames to a thread, which paces them ----
typedef struct { HANDLE pipe; LONG id; int first, size, fps; } Player;
typedef struct { int n; BYTE px[]; } Frame;

static BOOL runFfmpeg(WCHAR *cmd, HANDLE out, HANDLE err, HANDLE *proc) {
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };
    HANDLE nul = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);
    STARTUPINFOW si = { sizeof si }; PROCESS_INFORMATION pi;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = nul; si.hStdOutput = out ? out : nul; si.hStdError = err ? err : nul;
    // Runs inside the image folder, so odd characters in the path can't break ffmpeg's %06d pattern
    BOOL ok = CreateProcessW(ffmpeg, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS, NULL, session, &si, &pi);
    CloseHandle(nul);
    if (ok) { CloseHandle(pi.hThread); *proc = pi.hProcess; }
    return ok;
}

static DWORD WINAPI playerThread(void *arg) {
    Player p = *(Player *)arg;
    free(arg);
    LARGE_INTEGER hz, t0 = { 0 }, now;
    QueryPerformanceFrequency(&hz);
    timeBeginPeriod(1);
    for (int i = 0, k = 0; p.id == playId; i++, k++) {
        Frame *f = malloc(sizeof *f + p.size);
        DWORD got = 0, n;
        while (f && got < (DWORD)p.size && ReadFile(p.pipe, f->px + got, p.size - got, &n, NULL) && n) got += n;
        if (!f || got < (DWORD)p.size) { free(f); break; }
        QueryPerformanceCounter(&now);
        if (!k) t0 = now;
        double wait = (double)k / p.fps - (double)(now.QuadPart - t0.QuadPart) / hz.QuadPart;
        if (wait > 0) Sleep((DWORD)(wait * 1000));
        else if (wait < -0.1) { t0 = now; k = 0; }      // decoder fell behind: carry on from here
        f->n = p.first + i;
        if (queued > 2) { free(f); continue; }
        InterlockedIncrement(&queued);
        if (!PostMessageW(win, WM_FRAME, p.id, (LPARAM)f)) { InterlockedDecrement(&queued); free(f); }
    }
    timeEndPeriod(1);
    CloseHandle(p.pipe);
    PostMessageW(win, WM_PLAYEND, p.id, 0);
    return 0;
}

static void stopPlaying(void) {
    InterlockedIncrement(&playId);
    if (!playProc) return;
    TerminateProcess(playProc, 0);
    CloseHandle(playProc);
    playProc = NULL;
    SetWindowTextW(ctl(ID_PLAY), L"Play");
}

static void play(void) {
    WCHAR cmd[1024]; HANDLE rd, wr;
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };
    if (cur < trimIn || cur >= trimOut) cur = trimIn;
    if (!CreatePipe(&rd, &wr, &sa, 1 << 20)) return;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    fitView(area.right - area.left, area.bottom - area.top);
    swprintf(cmd, 1024, L"\"%ls\" -v error -ss %.6f -i \"..\\%ls.mp4\" -frames:v %d -vf scale=%d:%d -pix_fmt bgr0 -f rawvideo -",
             ffmpeg, cur ? (cur - 0.5) / fps : 0.0, name, trimOut - cur + 1, viewW, viewH);
    BOOL ok = runFfmpeg(cmd, wr, NULL, &playProc);
    CloseHandle(wr);
    if (!ok) { CloseHandle(rd); status(L"Couldn't run ffmpeg"); return; }
    Player *p = malloc(sizeof *p);
    *p = (Player){ rd, InterlockedIncrement(&playId), cur, viewW * viewH * 4, fps };
    CloseHandle(CreateThread(NULL, 0, playerThread, p, 0, NULL));
    SetWindowTextW(ctl(ID_PLAY), L"Pause");
}

static void seek(int n) {
    stopPlaying();
    cur = n < 0 ? 0 : n >= frames ? frames - 1 : n;
    showTimes();
    SetTimer(win, TIMER_SEEK, 10, NULL);    // draws once the mouse gives us a moment
}

static void setTrim(BOOL end) {
    if (end) { trimOut = cur; if (trimIn > cur) trimIn = 0; }
    else     { trimIn = cur; if (trimOut < cur) trimOut = frames - 1; }
    stopPlaying();
    showTimes();
}

static void timelineMouse(UINT m, int x, int y) {
    RECT r; GetWindowRect(ctl(ID_TIMELINE), &r); MapWindowPoints(NULL, win, (POINT *)&r, 2);
    int w = r.right - r.left, a, b;
    x -= r.left; a = frameX(trimIn, w); b = frameX(trimOut, w);
    if (m == WM_LBUTTONDOWN) {
        if (y < r.top || y >= r.bottom || x < 0 || x >= w) return;
        drag = x >= a - HANDLE_W - S(3) && x < a ? 1 : x >= b && x < b + HANDLE_W + S(3) ? 2 : 3;
        SetCapture(win);
        if (drag < 3) { seek(drag == 1 ? trimIn : trimOut); return; }   // grabbing a handle doesn't move it
    }
    if (!drag) return;
    int off = drag == 1 ? HANDLE_W / 2 : drag == 2 ? -HANDLE_W / 2 : 0;
    int n = MulDiv(x + off - HANDLE_W, frames - 1, w - 2 * HANDLE_W);
    n = n < 0 ? 0 : n >= frames ? frames - 1 : n;
    if (drag == 1) trimIn = n = min(n, trimOut);
    if (drag == 2) trimOut = n = max(n, trimIn);
    if (n != cur || m == WM_LBUTTONDOWN) seek(n);
}

// ---- screens ----
// The name printed on the monitor, e.g. "DELL U2720Q" (same source OBS uses)
static void monitorName(const WCHAR *device, WCHAR *out, int len) {
    UINT32 np = 0, nm = 0;
    out[0] = 0;
    if (!GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &np, &nm) && np) {
        DISPLAYCONFIG_PATH_INFO *p = calloc(np, sizeof *p);
        DISPLAYCONFIG_MODE_INFO *md = calloc(nm + 1, sizeof *md);
        if (!QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &np, p, &nm, md, NULL))
            for (UINT32 i = 0; i < np && !out[0]; i++) {
                DISPLAYCONFIG_SOURCE_DEVICE_NAME src = { { DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME, sizeof src, p[i].sourceInfo.adapterId, p[i].sourceInfo.id } };
                DISPLAYCONFIG_TARGET_DEVICE_NAME dst = { { DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME, sizeof dst, p[i].targetInfo.adapterId, p[i].targetInfo.id } };
                if (DisplayConfigGetDeviceInfo(&src.header) || wcscmp(src.viewGdiDeviceName, device)) continue;
                if (DisplayConfigGetDeviceInfo(&dst.header)) continue;
                UINT32 tech = (UINT32)dst.outputTechnology;
                if (dst.monitorFriendlyDeviceName[0]) lstrcpynW(out, dst.monitorFriendlyDeviceName, len);
                else if (tech == 0x80000000u || tech == 11 || tech == 6) lstrcpynW(out, L"Built-in display", len);
            }
        free(p); free(md);
    }
    DISPLAY_DEVICEW dd = { sizeof dd };
    if (!out[0] && EnumDisplayDevicesW(device, 0, &dd, 0)) lstrcpynW(out, dd.DeviceString, len);
    if (!out[0]) lstrcpynW(out, L"Display", len);
}

static BOOL CALLBACK addScreen(HMONITOR m, HDC dc, LPRECT r, LPARAM lp) {
    WCHAR s[200], model[80], hz[16] = L""; MONITORINFOEXW mi; DEVMODEW dm = { 0 };
    if (nscreens >= 17) return FALSE;
    mi.cbSize = sizeof mi;
    GetMonitorInfoW(m, (MONITORINFO *)&mi);
    BOOL primary = mi.dwFlags & MONITORINFOF_PRIMARY;
    dm.dmSize = sizeof dm;
    if (EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm) && dm.dmDisplayFrequency > 1)
        swprintf(hz, 16, L", %lu Hz", dm.dmDisplayFrequency);
    monitorName(mi.szDevice, model, 80);
    screens[nscreens] = *r;
    swprintf(s, 200, L"%d: %ls (%ld x %ld%ls)%ls", nscreens, model, r->right - r->left, r->bottom - r->top, hz, primary ? L" - main" : L"");
    SendMessageW(ctl(ID_SCREEN), CB_ADDSTRING, 0, (LPARAM)s);
    if (primary) SendMessageW(ctl(ID_SCREEN), CB_SETCURSEL, nscreens, 0);
    nscreens++;
    return TRUE;
}

// Windows you would see in the taskbar
static BOOL CALLBACK addWindow(HWND h, LPARAM lp) {
    WCHAR title[180], cls[32], s[200]; DWORD cloaked = 0;
    if (nwins >= 64) return FALSE;
    LONG ex = GetWindowLongW(h, GWL_EXSTYLE);
    if (h == win || !IsWindowVisible(h) || (ex & WS_EX_TOOLWINDOW)) return TRUE;
    if (GetWindow(h, GW_OWNER) && !(ex & WS_EX_APPWINDOW)) return TRUE;
    DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof cloaked);     // hidden store apps, other desktops
    if (cloaked || !GetWindowTextW(h, title, 180)) return TRUE;
    if (GetClassNameW(h, cls, 32) && !wcscmp(cls, L"Progman")) return TRUE; // the desktop itself
    swprintf(s, 200, L"Window: %ls", title);
    SendMessageW(ctl(ID_SCREEN), CB_ADDSTRING, 0, (LPARAM)s);
    wins[nwins++] = h;
    return TRUE;
}

// Selects window "keep" if it's still there, or else the item named "select", or else the main screen
static void listSources(const WCHAR *select, HWND keep) {
    int x = GetSystemMetrics(SM_XVIRTUALSCREEN), y = GetSystemMetrics(SM_YVIRTUALSCREEN);
    SetRect(&screens[0], x, y, x + GetSystemMetrics(SM_CXVIRTUALSCREEN), y + GetSystemMetrics(SM_CYVIRTUALSCREEN));
    nscreens = 1; nwins = 0;
    SendMessageW(ctl(ID_SCREEN), CB_RESETCONTENT, 0, 0);
    SendMessageW(ctl(ID_SCREEN), CB_ADDSTRING, 0, (LPARAM)L"All screens");
    EnumDisplayMonitors(NULL, NULL, addScreen, 0);
    EnumWindows(addWindow, 0);
    int i = (int)SendMessageW(ctl(ID_SCREEN), CB_FINDSTRINGEXACT, -1, (LPARAM)select);
    for (int k = 0; k < nwins; k++) if (keep && wins[k] == keep) i = nscreens + k;
    if (i >= 0) SendMessageW(ctl(ID_SCREEN), CB_SETCURSEL, i, 0);
}

static void refreshSources(void) {
    WCHAR s[200];
    HWND keep = chosenWindow();
    GetWindowTextW(ctl(ID_SCREEN), s, 200);
    listSources(s, keep);
}

// Looks next to the .exe first, then in PATH
static BOOL findFfmpeg(void) {
    GetModuleFileNameW(NULL, ffmpeg, MAX_PATH);
    WCHAR *slash = wcsrchr(ffmpeg, L'\\');
    if (slash && slash - ffmpeg < MAX_PATH - 12) {
        wcscpy(slash + 1, L"ffmpeg.exe");
        if (GetFileAttributesW(ffmpeg) != INVALID_FILE_ATTRIBUTES) return TRUE;
    }
    DWORD n = SearchPathW(NULL, L"ffmpeg.exe", NULL, MAX_PATH, ffmpeg, NULL);
    return n > 0 && n < MAX_PATH;
}

// ---- settings (HKCU\Software\Timelapse) ----
static void loadSetting(int id, const WCHAR *key, const WCHAR *def) {
    WCHAR v[MAX_PATH]; DWORD n = sizeof v;
    BOOL ok = !RegGetValueW(HKEY_CURRENT_USER, REG_PATH, key, RRF_RT_REG_SZ, NULL, v, &n) && *v;
    SetWindowTextW(ctl(id), ok ? v : def);
}
static void saveSetting(int id, const WCHAR *key) {
    WCHAR v[MAX_PATH];
    GetWindowTextW(ctl(id), v, MAX_PATH);
    RegSetKeyValueW(HKEY_CURRENT_USER, REG_PATH, key, REG_SZ, v, (DWORD)(wcslen(v) + 1) * sizeof *v);
}

// ---- capture ----
static void showProgress(void) {
    int f = getFps();
    double s = f ? (double)frames / f : 0;
    status(L"%ls%d frames = %d:%04.1f of video", state == PAUSED ? L"Paused. " : L"", frames, (int)s / 60, s - (int)s / 60 * 60);
}

static void capture(void) {
    int w = area.right - area.left, h = area.bottom - area.top;
    RECT r = area, dst;
    if (target && !IsWindow(target)) {
        KillTimer(win, TIMER_CAPTURE);
        setState(PAUSED);
        status(L"Paused: the window was closed. Press Stop to make the video.");
        return;
    }
    if (target && !windowArea(target, &r)) {
        status(L"Waiting: the window is minimized or not responding (%d frames)", frames);
        return;
    }
    HDC scr = GetDC(NULL), mem = CreateCompatibleDC(scr);
    HBITMAP bmp = CreateCompatibleBitmap(scr, w, h);
    HGDIOBJ old = SelectObject(mem, bmp);
    // Fails while the PC is locked: that frame is simply skipped
    BOOL grabbed = bmp && grab(mem, scr, target, &r, w, h, &dst);
    if (grabbed) {
        CURSORINFO ci = { sizeof ci }; ICONINFO ii;
        if (GetCursorInfo(&ci) && ci.flags == CURSOR_SHOWING &&
            (!target || GetAncestor(WindowFromPoint(ci.ptScreenPos), GA_ROOT) == target) && GetIconInfo(ci.hCursor, &ii)) {
            int x = dst.left + MulDiv(ci.ptScreenPos.x - r.left, dst.right - dst.left, r.right - r.left);
            int y = dst.top + MulDiv(ci.ptScreenPos.y - r.top, dst.bottom - dst.top, r.bottom - r.top);
            DrawIconEx(mem, x - (int)ii.xHotspot, y - (int)ii.yHotspot, ci.hCursor, 0, 0, 0, NULL, DI_NORMAL);
            DeleteObject(ii.hbmMask);
            if (ii.hbmColor) DeleteObject(ii.hbmColor);
        }
    }
    if (grabbed) viewFromDC(mem, w, h);
    SelectObject(mem, old);
    if (grabbed) {
        WCHAR path[MAX_PATH + 16];
        swprintf(path, MAX_PATH + 16, L"%ls\\%06d.jpg", session, frames + 1);
        if (saveJpg(bmp, path)) { frames++; showProgress(); }
        else {
            DeleteFileW(path);
            KillTimer(win, TIMER_CAPTURE);
            setState(PAUSED);
            status(L"Paused: can't write image (disk full?)");
        }
    }
    DeleteObject(bmp); DeleteDC(mem); ReleaseDC(NULL, scr);
}

static void resume(void) {
    double every = getEvery();
    if (!every) { status(L"Seconds must be between 0.1 and 86400"); return; }
    setState(RECORDING);
    SetTimer(win, TIMER_CAPTURE, (UINT)(every * 1000 + 0.5), NULL);
    capture();
}

static void start(void) {
    if (!getEvery() || !getFps()) { showEstimate(); return; }
    target = chosenWindow();
    if (!chosenArea(target, &area)) { status(L"That window is minimized or closed. Open it or choose another."); return; }
    if (!findFfmpeg()) {
        MessageBoxW(win, L"ffmpeg.exe was not found.\n\nPut ffmpeg.exe next to this app, or install it by running this in a terminal:\n\n"
                         L"winget install Gyan.FFmpeg\n\nthen reopen the app.", APP, MB_ICONWARNING);
        return;
    }
    GetWindowTextW(ctl(ID_FOLDER), folder, MAX_PATH);
    SHCreateDirectoryExW(win, folder, NULL);

    SYSTEMTIME t; GetLocalTime(&t);
    swprintf(name, 64, L"timelapse_%04d-%02d-%02d_%02d-%02d-%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    if (wcslen(folder) + wcslen(name) + 20 > MAX_PATH ||
        (swprintf(session, MAX_PATH, L"%ls\\%ls", folder, name), !CreateDirectoryW(session, NULL))) {
        status(L"Can't create a folder there");
        return;
    }
    frames = 0;
    resume();
}

static void pause(void) {
    KillTimer(win, TIMER_CAPTURE);
    setState(PAUSED);
    showProgress();
}

// ---- video ----
static void finish(const WCHAR *msg) {
    setState(IDLE);
    SetWindowTextW(ctl(ID_STATUS), msg);
}

// Encodes frames first..first+count-1 straight from the images, so a trimmed video loses no quality
static BOOL encode(int first, int count) {
    WCHAR cmd[2048], log[MAX_PATH + 16];
    swprintf(cmd, 2048,
        L"\"%ls\" -y -hide_banner -framerate %d -start_number %d -i %%06d.jpg -frames:v %d "
        L"-vf \"scale=trunc(iw/2)*2:trunc(ih/2)*2:out_color_matrix=bt709:out_range=tv,format=yuv420p\" "
        L"-c:v libx264 -crf 18 -preset medium -colorspace bt709 -color_primaries bt709 -color_trc bt709 "
        L"-movflags +faststart \"..\\%ls.mp4\"", ffmpeg, fps, first + 1, count, outName);
    swprintf(log, MAX_PATH + 16, L"%ls\\ffmpeg.log", session);
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };
    HANDLE hlog = CreateFileW(log, GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, 0, NULL);
    BOOL ok = runFfmpeg(cmd, NULL, hlog == INVALID_HANDLE_VALUE ? NULL : hlog, &encoder);
    if (hlog != INVALID_HANDLE_VALUE) CloseHandle(hlog);
    if (ok) SetTimer(win, TIMER_ENCODE, 200, NULL);
    return ok;
}

static void stop(void) {
    if (!getFps()) { status(L"Video FPS must be between 1 and 240"); return; }
    fps = getFps();
    KillTimer(win, TIMER_CAPTURE);
    if (!frames) { RemoveDirectoryW(session); finish(L"Nothing was captured"); return; }
    wcscpy(outName, name);
    if (!encode(0, frames)) { closeWhenDone = FALSE; finish(L"Couldn't run ffmpeg. The images are safe in the folder."); return; }
    setState(ENCODING);
    status(L"Making video from %d frames...", frames);
}

static void saveTrim(void) {
    WCHAR path[MAX_PATH + 100];
    stopPlaying();
    for (int i = 1; ; i++) {                // never overwrites an earlier trim
        if (i == 1) swprintf(outName, 80, L"%ls_trim", name);
        else        swprintf(outName, 80, L"%ls_trim%d", name, i);
        swprintf(path, MAX_PATH + 100, L"%ls\\%ls.mp4", folder, outName);
        if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) break;
    }
    if (!encode(trimIn, trimOut - trimIn + 1)) { status(L"Couldn't run ffmpeg"); return; }
    setState(TRIMMING);
    status(L"Saving trimmed video...");
}

static void checkEncoder(void) {
    DWORD code; WCHAR s[MAX_PATH + 100];
    if (WaitForSingleObject(encoder, 0) == WAIT_TIMEOUT) return;
    KillTimer(win, TIMER_ENCODE);
    GetExitCodeProcess(encoder, &code);
    CloseHandle(encoder);
    if (code) {
        closeWhenDone = FALSE;
        setState(state == TRIMMING ? REVIEW : IDLE);
        status(L"ffmpeg failed. Images are safe; see ffmpeg.log next to them.");
        return;
    }
    swprintf(s, MAX_PATH + 100, L"%ls\\ffmpeg.log", session);
    DeleteFileW(s);
    if (closeWhenDone) { DestroyWindow(win); return; }
    if (state == ENCODING) { trimIn = cur = 0; trimOut = frames - 1; viewFrame(0); }
    setState(REVIEW);
    showTimes();
    status(L"Saved %ls.mp4", outName);
    if (GetActiveWindow() == win) SetFocus(ctl(ID_PLAY));   // Space plays
}

static void newRecording(void) {
    stopPlaying();
    setState(IDLE);
    showEstimate();
    liveView();
    SetFocus(ctl(ID_MAIN));
}

static void browse(void) {
    IFileOpenDialog *d; IShellItem *it; WCHAR *p; DWORD o;
    if (FAILED(CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_ALL, &IID_IFileOpenDialog, (void **)&d))) return;
    IFileOpenDialog_GetOptions(d, &o);
    IFileOpenDialog_SetOptions(d, o | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
    if (SUCCEEDED(IFileOpenDialog_Show(d, win)) && SUCCEEDED(IFileOpenDialog_GetResult(d, &it))) {
        if (SUCCEEDED(IShellItem_GetDisplayName(it, SIGDN_FILESYSPATH, &p))) {
            SetWindowTextW(ctl(ID_FOLDER), p);
            CoTaskMemFree(p);
        }
        IShellItem_Release(it);
    }
    IFileOpenDialog_Release(d);
}

// ---- window ----
static void layout(void) {
    HFONT old = font;
    font = CreateFontW(-MulDiv(9, dpi, 72), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    for (size_t i = 0; i < NCTLS; i++) {
        const Ctl *c = &ctls[i];
        SendMessageW(hctl[i], WM_SETFONT, (WPARAM)font, TRUE);
        MoveWindow(hctl[i], S(c->x), S(c->y), S(c->w), S(c->h), TRUE);
    }
    if (old) DeleteObject(old);
}

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_COMMAND:
        switch (LOWORD(w)) {
        case ID_EVERY: case ID_FPS: if (HIWORD(w) == EN_CHANGE) showEstimate(); break;
        case ID_BROWSE: browse(); break;
        case ID_SCREEN:
            if (HIWORD(w) == CBN_DROPDOWN) refreshSources();    // windows come and go
            if (HIWORD(w) == CBN_SELCHANGE) { showEstimate(); liveView(); }
            break;
        case ID_PLAY: if (playProc) stopPlaying(); else play(); break;
        case ID_IN:   setTrim(FALSE); break;
        case ID_OUT:  setTrim(TRUE); break;
        case ID_SAVE: saveTrim(); break;
        case ID_NEW:  newRecording(); break;
        case ID_MAIN: state == IDLE ? start() : state == PAUSED ? resume() : pause(); break;
        case ID_STOP: stop(); break;
        case ID_OPEN: case ID_OPEN2:
            GetWindowTextW(ctl(ID_FOLDER), folder, MAX_PATH);
            SHCreateDirectoryExW(h, folder, NULL);
            ShellExecuteW(h, L"open", folder, NULL, NULL, SW_SHOWNORMAL);
            break;
        }
        return 0;
    case WM_TIMER:
        if (w == TIMER_CAPTURE && state == RECORDING) capture();
        if (w == TIMER_ENCODE && (state == ENCODING || state == TRIMMING)) checkEncoder();
        if (w == TIMER_LIVE) liveView();
        if (w == TIMER_SEEK) { KillTimer(h, TIMER_SEEK); if (state >= REVIEW) viewFrame(cur); }
        return 0;
    case WM_FRAME: {
        Frame *f = (Frame *)l;
        InterlockedDecrement(&queued);
        if ((LONG)w == playId) {
            GdiFlush();
            memcpy(viewPx, f->px, viewW * viewH * 4);
            cur = f->n;
            redraw(ID_VIEW);
            showTimes();
        }
        free(f);
        return 0;
    }
    case WM_PLAYEND:
        if ((LONG)w == playId) stopPlaying();
        return 0;
    case WM_LBUTTONDOWN: case WM_MOUSEMOVE:
        if (state == REVIEW) timelineMouse(m, GET_X_LPARAM(l), GET_Y_LPARAM(l));
        return 0;
    case WM_LBUTTONUP: if (drag) ReleaseCapture(); return 0;
    case WM_CAPTURECHANGED: drag = 0; return 0;
    case WM_DRAWITEM: {
        DRAWITEMSTRUCT *d = (DRAWITEMSTRUCT *)l;
        int dw = d->rcItem.right, dh = d->rcItem.bottom;
        HDC mem = CreateCompatibleDC(d->hDC);
        HBITMAP bmp = CreateCompatibleBitmap(d->hDC, dw, dh);
        int saved = SaveDC(mem);
        SelectObject(mem, bmp); SelectObject(mem, font); SetBkMode(mem, TRANSPARENT);
        if (w == ID_VIEW) drawView(mem, dw, dh); else drawTimeline(mem, dw, dh);
        BitBlt(d->hDC, 0, 0, dw, dh, mem, 0, 0, SRCCOPY);
        RestoreDC(mem, saved); DeleteDC(mem); DeleteObject(bmp);
        return TRUE;
    }
    case WM_CTLCOLORSTATIC: case WM_CTLCOLORBTN:
        SetBkColor((HDC)w, RGB(255, 255, 255));
        return (LRESULT)GetStockObject(WHITE_BRUSH);
    case WM_DISPLAYCHANGE:
        if (state == IDLE) { refreshSources(); liveView(); }
        return 0;
    case WM_DPICHANGED: {
        RECT *r = (RECT *)l;
        SetWindowPos(h, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        dpi = LOWORD(w);
        stopPlaying();
        layout();
        if (state == IDLE) liveView(); else if (frames) viewFrame(state >= REVIEW ? cur : frames - 1);
        return 0;
    }
    case WM_CLOSE:
        if (state == ENCODING || state == TRIMMING) { closeWhenDone = TRUE; status(L"Making video... will close when it's done"); return 0; }
        if (state == RECORDING || state == PAUSED) {
            if (state == RECORDING) pause();
            int r = MessageBoxW(h, L"Make the video before closing?\n\n(The images are kept either way.)", APP, MB_YESNOCANCEL | MB_ICONQUESTION);
            if (r == IDCANCEL) return 0;
            if (r == IDYES) {
                closeWhenDone = TRUE;
                stop();
                if (state != ENCODING) closeWhenDone = FALSE;
                return 0;
            }
        }
        DestroyWindow(h);
        return 0;
    case WM_DESTROY:
        stopPlaying();
        saveSetting(ID_SCREEN, L"screen");
        saveSetting(ID_EVERY, L"every"); saveSetting(ID_FPS, L"fps"); saveSetting(ID_FOLDER, L"folder");
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, PWSTR args, int show) {
    ULONG_PTR token; GpInput gi = { 1 };
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    GdiplusStartup(&token, &gi, NULL);

    WNDCLASSW wc = { 0 };
    wc.lpfnWndProc = proc; wc.hInstance = inst; wc.lpszClassName = APP;
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = GetStockObject(WHITE_BRUSH);
    RegisterClassW(&wc);

    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
    win = CreateWindowW(APP, APP, style, CW_USEDEFAULT, CW_USEDEFAULT, 100, 100, NULL, NULL, inst, NULL);
    for (size_t i = 0; i < NCTLS; i++)
        hctl[i] = CreateWindowW(ctls[i].cls, ctls[i].text, WS_CHILD | WS_VISIBLE | ctls[i].style, 0, 0, 0, 0,
                                win, (HMENU)(INT_PTR)ctls[i].id, inst, NULL);
    dpi = GetDpiForWindow(win);
    RECT r = { 0, 0, MulDiv(CLIENT_W, dpi, 96), MulDiv(CLIENT_H, dpi, 96) };
    AdjustWindowRectExForDpi(&r, style, FALSE, 0, dpi);
    SetWindowPos(win, NULL, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER);
    layout();

    SetWindowDisplayAffinity(win, 0x11);    // WDA_EXCLUDEFROMCAPTURE: keep this window out of the timelapse (Win10 2004+)

    WCHAR def[MAX_PATH] = L"C:\\Timelapse", *videos;
    if (SUCCEEDED(SHGetKnownFolderPath(&FOLDERID_Videos, 0, NULL, &videos))) {
        if (wcslen(videos) < MAX_PATH - 12) swprintf(def, MAX_PATH, L"%ls\\Timelapse", videos);
        CoTaskMemFree(videos);
    }
    SendMessageW(ctl(ID_FOLDER), EM_LIMITTEXT, MAX_PATH - 1, 0);
    WCHAR last[200] = L""; DWORD n = sizeof last;
    RegGetValueW(HKEY_CURRENT_USER, REG_PATH, L"screen", RRF_RT_REG_SZ, NULL, last, &n);
    listSources(last, NULL);
    loadSetting(ID_EVERY, L"every", L"2");
    loadSetting(ID_FPS, L"fps", L"30");
    loadSetting(ID_FOLDER, L"folder", def);
    setState(IDLE);
    showEstimate();
    liveView();
    ShowWindow(win, show);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        // Player keys: arrows step one frame, I and O set start and end
        if (msg.message == WM_KEYDOWN && state == REVIEW) {
            WPARAM k = msg.wParam;
            if (k == VK_LEFT || k == VK_RIGHT) { seek(cur + (k == VK_LEFT ? -1 : 1)); continue; }
            if (k == 'I' || k == 'O') { setTrim(k == 'O'); continue; }
        }
        if (!IsDialogMessageW(win, &msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    }
    return 0;
}
