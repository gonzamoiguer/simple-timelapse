// Timelapse - tiny screen timelapse recorder for Windows (plain Win32 + GDI+ + ffmpeg)
// Build: see build.bat
#define _WIN32_WINNT 0x0A00
#define COBJMACROS
#include <windows.h>
#include <windowsx.h>
#include <shlobj.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <stdio.h>
#include <wchar.h>

#define APP       L"Timelapse"
#define REG_PATH  L"Software\\Timelapse"
#define THEME_PATH L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize"
#define JPG_QUALITY 95
#define FFMPEG_ZIP L"https://www.gyan.dev/ffmpeg/builds/ffmpeg-release-essentials.zip"     // always the latest; ffmpeg.org links to this site
#define FFMPEG_CMD L"winget install Gyan.FFmpeg"
#define WM_FRAME   (WM_APP + 1)       // a decoded video frame, from the player thread
#define WM_PLAYEND (WM_APP + 2)
#define WM_TYPESIZE (WM_APP + 3)      // "Custom" was chosen: go to its boxes

enum { ID_EVERY = 101, ID_FPS, ID_SCREEN, ID_FOLDER, ID_BROWSE, ID_MAIN, ID_STOP, ID_OPEN, ID_STATUS,
       ID_VIEW, ID_TIMELINE, ID_METER, ID_PLAY, ID_IN, ID_OUT, ID_SAVE, ID_OPEN2, ID_NEW,
       ID_REFRESH, ID_PROGRESS, ID_SIZE, ID_WIDE, ID_BY, ID_HIGH,
       ID_NOTICE, ID_GET, ID_HERE, ID_COPY, ID_HIDE };
enum { TIMER_CAPTURE = 1, TIMER_ENCODE, TIMER_LIVE, TIMER_SEEK };
enum { IDLE, RECORDING, PAUSED, ENCODING, REVIEW, TRIMMING } state = IDLE;

enum { ALWAYS, SETUP, PLAYER, NOTICE };            // which panel a control belongs to
enum { I_RECORD = 1, I_PLAY, I_PAUSE, I_STOP, I_START, I_END,        // drawn by drawIcon()
       I_FOLDER = 0xED25, I_REFRESH = 0xE72C, I_SAVE = 0xE74E, I_NEW = 0xE710,
       I_GET = 0xE896, I_COPY = 0xE8C8, I_HIDE = 0xE711 };   // from the "Segoe MDL2 Assets" font
typedef struct { const WCHAR *cls, *text; int id, panel, x, y, w, h; DWORD style; int icon; } Ctl;
#define LABEL SS_OWNERDRAW
#define KEY   (WS_TABSTOP | BS_OWNERDRAW)
#define NOTICE_Y 106
static const Ctl ctls[] = {
    // "ffmpeg not found", over the lower part of the picture. Goes before it in this list to be on top
    { L"BUTTON",   L"DOWNLOAD ZIP",   ID_GET,     NOTICE,  16, 202, 220,  32, KEY, I_GET },
    { L"BUTTON",   L"OPEN APP FOLDER",ID_HERE,    NOTICE, 244, 202, 220,  32, KEY, I_FOLDER },
    { L"BUTTON",   L"Copy command",   ID_COPY,    NOTICE, 434, 240,  30,  24, KEY, I_COPY },
    { L"BUTTON",   L"Hide",           ID_HIDE,    NOTICE, 440, 114,  24,  24, KEY, I_HIDE },
    { L"STATIC",   L"ffmpeg not found", ID_NOTICE,NOTICE,   0, NOTICE_Y, 480, 270 - NOTICE_Y, SS_OWNERDRAW | WS_CLIPSIBLINGS },

    { L"STATIC",   L"",               ID_VIEW,    ALWAYS,   0,   0, 480, 270, SS_OWNERDRAW | WS_CLIPSIBLINGS },
    { L"STATIC",   L"",               ID_METER,   ALWAYS,  16, 282, 448,  44, SS_OWNERDRAW },

    { L"STATIC",   L"SOURCE",         0,          SETUP,   16, 342,  60,  30, LABEL },
    { L"COMBOBOX", L"",               ID_SCREEN,  SETUP,   80, 342, 346, 320, WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS },
    { L"BUTTON",   L"Refresh list",   ID_REFRESH, SETUP,  434, 342,  30,  30, KEY, I_REFRESH },
    { L"STATIC",   L"SAVE TO",        0,          SETUP,   16, 380,  60,  30, LABEL },
    { L"EDIT",     L"",               ID_FOLDER,  SETUP,   80, 380, 346,  30, WS_TABSTOP | ES_AUTOHSCROLL },
    { L"BUTTON",   L"Choose folder",  ID_BROWSE,  SETUP,  434, 380,  30,  30, KEY, I_FOLDER },
    { L"STATIC",   L"EVERY",          0,          SETUP,   16, 418,  60,  30, LABEL },
    { L"EDIT",     L"",               ID_EVERY,   SETUP,   80, 418,  72,  30, WS_TABSTOP | ES_CENTER },
    { L"STATIC",   L"SEC",            0,          SETUP,  160, 418,  40,  30, LABEL },
    { L"STATIC",   L"PLAYBACK",       0,          SETUP,  276, 418,  70,  30, LABEL },
    { L"EDIT",     L"",               ID_FPS,     SETUP,  354, 418,  72,  30, WS_TABSTOP | ES_CENTER | ES_NUMBER },
    { L"STATIC",   L"FPS",            0,          SETUP,  434, 418,  30,  30, LABEL },
    { L"STATIC",   L"OUTPUT",         0,          SETUP,   16, 456,  60,  30, LABEL },
    { L"COMBOBOX", L"",               ID_SIZE,    SETUP,   80, 456, 384, 320, WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS },
    { L"EDIT",     L"",               ID_WIDE,    SETUP,  288, 456,  78,  30, WS_TABSTOP | ES_CENTER | ES_NUMBER },     // these three only
    { L"STATIC",   L"\u00D7",         ID_BY,      SETUP,  371, 456,  12,  30, LABEL },                                 // with "Custom"
    { L"EDIT",     L"",               ID_HIGH,    SETUP,  386, 456,  78,  30, WS_TABSTOP | ES_CENTER | ES_NUMBER },
    { L"BUTTON",   L"REC",            ID_MAIN,    SETUP,   16, 500, 208,  44, KEY, I_RECORD },
    { L"BUTTON",   L"STOP",           ID_STOP,    SETUP,  232, 500, 112,  44, KEY, I_STOP },
    { L"BUTTON",   L"FOLDER",         ID_OPEN,    SETUP,  352, 500, 112,  44, KEY, I_FOLDER },

    { L"STATIC",   L"",               ID_TIMELINE,PLAYER,  16, 342, 448,  78, SS_OWNERDRAW },
    { L"BUTTON",   L"SET START",      ID_IN,      PLAYER,  16, 434, 144,  52, KEY, I_START },
    { L"BUTTON",   L"PLAY",           ID_PLAY,    PLAYER, 168, 434, 144,  52, KEY, I_PLAY },
    { L"BUTTON",   L"SET END",        ID_OUT,     PLAYER, 320, 434, 144,  52, KEY, I_END },
    { L"BUTTON",   L"SAVE TRIM",      ID_SAVE,    PLAYER,  16, 500, 208,  44, KEY, I_SAVE },
    { L"BUTTON",   L"FOLDER",         ID_OPEN2,   PLAYER, 232, 500, 112,  44, KEY, I_FOLDER },
    { L"BUTTON",   L"NEW",            ID_NEW,     PLAYER, 352, 500, 112,  44, KEY, I_NEW },

    { L"STATIC",   L"",               ID_PROGRESS,ALWAYS,  16, 551, 448,   3, SS_OWNERDRAW },
    { L"STATIC",   L"",               ID_STATUS,  ALWAYS,  16, 561, 448,  18, SS_OWNERDRAW },
};
#define NCTLS  (sizeof ctls / sizeof *ctls)
#define CLIENT_W 480
#define CLIENT_H 588

static HWND win, hctl[NCTLS];
static int icons[NCTLS];                   // icon each button shows now
static HFONT font, smallFont, bigFont;
static HWND hot;                           // button under the mouse
static ULONGLONG recStart, recMs;          // time spent recording: since the last resume, and before it
static int srcW, srcH;                     // size of the picture in the preview
static int dpi = 96;
static RECT screens[17], area;             // screens[0] = all screens together
static HWND wins[64], target;              // windows offered in the list; the one being recorded (NULL = screen)
static int nscreens, nwins, frames, fps;
static BOOL noSource;                      // the chosen window can't be captured right now
static WCHAR folder[MAX_PATH], name[64], session[MAX_PATH], ffmpeg[MAX_PATH];
static BOOL noFfmpeg, noticeHidden;        // without ffmpeg only the pictures are saved
static WCHAR outName[80];                  // video being written, without folder
static HANDLE encoder, encPipe;            // encPipe: ffmpeg reports its progress here
static int encDone, encTotal;              // frames
static int outW, outH;                     // the biggest picture captured, before shrinking it to save it
static int vidW, vidH;                     // size of the video, see videoSize()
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
int WINAPI GdipSetSmoothingMode(void *, int);
int WINAPI GdipSetPixelOffsetMode(void *, int);
int WINAPI GdipCreateSolidFill(DWORD, void **);
int WINAPI GdipDeleteBrush(void *);
int WINAPI GdipCreatePath(int, void **);
int WINAPI GdipDeletePath(void *);
int WINAPI GdipAddPathArc(void *, float, float, float, float, float, float);
int WINAPI GdipAddPathEllipse(void *, float, float, float, float);
int WINAPI GdipAddPathPolygon(void *, const float *, int);
int WINAPI GdipClosePathFigure(void *);
int WINAPI GdipFillPath(void *, void *, void *);
int WINAPI GdipGetImageWidth(void *, UINT *);
int WINAPI GdipGetImageHeight(void *, UINT *);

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
    WCHAR old[600];
    GetWindowTextW(ctl(ID_STATUS), old, 600);
    if (wcscmp(s, old)) { SetWindowTextW(ctl(ID_STATUS), s); redraw(ID_STATUS); }
}

// ---- look: follows the light or dark mode of Windows ----
typedef struct { COLORREF bg, field, key, hot, down, line, text, dim, off; } Theme;
// The four colors of the app icon. Everything else is a shade in between
#define ORANGE RGB(255, 75, 18)            // #FF4B12, the only accent: recording, rendering, editing
#define INK    RGB(23, 23, 26)             // #17171A
#define PAPER  RGB(229, 228, 223)          // #E5E4DF
#define WHITE  RGB(244, 243, 238)          // #F4F3EE
#define BLACK  RGB(13, 13, 15)             // behind the picture
static const Theme darkTheme  = { INK, RGB(33,33,37), RGB(43,43,48), RGB(55,55,61), RGB(29,29,33),
                                  RGB(58,58,64), WHITE, RGB(154,153,149), RGB(94,94,98) };
static const Theme lightTheme = { PAPER, WHITE, RGB(250,249,246), RGB(255,255,255), RGB(211,210,204),
                                  RGB(201,200,194), INK, RGB(95,94,90), RGB(166,165,159) };
static const Theme *th = &darkTheme;
static HBRUSH bgBrush, fieldBrush;

static void setTheme(void) {
    DWORD light = 1, n = sizeof light;
    RegGetValueW(HKEY_CURRENT_USER, THEME_PATH, L"AppsUseLightTheme", RRF_RT_REG_DWORD, NULL, &light, &n);
    th = light ? &lightTheme : &darkTheme;
    if (bgBrush) { DeleteObject(bgBrush); DeleteObject(fieldBrush); }
    bgBrush = CreateSolidBrush(th->bg); fieldBrush = CreateSolidBrush(th->field);
    BOOL dark = !light;
    DwmSetWindowAttribute(win, 20, &dark, sizeof dark);             // dark title bar
    DwmSetWindowAttribute(win, 35, &th->bg, sizeof th->bg);         // title bar color (Windows 11)
    for (int i = 0; i < 2; i++) {
        COMBOBOXINFO ci = { sizeof ci };
        if (GetComboBoxInfo(ctl(i ? ID_SIZE : ID_SCREEN), &ci)) SetWindowTheme(ci.hwndList, dark ? L"DarkMode_Explorer" : L"Explorer", NULL);
    }
    RedrawWindow(win, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}

static HFONT makeFont(int px, int weight, const WCHAR *face) {
    return CreateFontW(-px, 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                       wcsstr(face, L"MDL2") ? ANTIALIASED_QUALITY : CLEARTYPE_QUALITY, 0, face);    // icons: no colored edges
}

// Smooth shapes. ROUND: r is the corner radius. RING: r is the line width
enum { ROUND, DISC, RING, RIGHT, LEFT };
static void shape(HDC dc, int kind, float x, float y, float w, float h, float r, COLORREF c) {
    void *g, *b, *p;
    if (GdipCreateFromHDC(dc, &g)) return;
    GdipSetSmoothingMode(g, 4); GdipSetPixelOffsetMode(g, 4);
    GdipCreateSolidFill(0xFF000000 | GetRValue(c) << 16 | GetGValue(c) << 8 | GetBValue(c), &b);
    GdipCreatePath(0, &p);
    if (kind == ROUND) {
        float d = 2 * r;
        GdipAddPathArc(p, x, y, d, d, 180, 90);
        GdipAddPathArc(p, x + w - d, y, d, d, 270, 90);
        GdipAddPathArc(p, x + w - d, y + h - d, d, d, 0, 90);
        GdipAddPathArc(p, x, y + h - d, d, d, 90, 90);
        GdipClosePathFigure(p);
    } else if (kind == DISC || kind == RING) {
        GdipAddPathEllipse(p, x, y, w, h);
        if (kind == RING) GdipAddPathEllipse(p, x + r, y + r, w - 2 * r, h - 2 * r);
    } else {
        float a = kind == RIGHT ? x : x + w, z = kind == RIGHT ? x + w : x, t[] = { a, y, z, y + h / 2, a, y + h };
        GdipAddPathPolygon(p, t, 3);
    }
    GdipFillPath(g, b, p);
    GdipDeletePath(p); GdipDeleteBrush(b); GdipDeleteGraphics(g);
}

static void fill(HDC dc, int x, int y, int w, int h, COLORREF c) {
    RECT r = { x, y, x + w, y + h };
    SetDCBrushColor(dc, c);
    FillRect(dc, &r, GetStockObject(DC_BRUSH));
}

// A box with a thin outline
static void box(HDC dc, int x, int y, int w, int h, COLORREF inside, COLORREF line) {
    int t = max(S(1), 1);
    shape(dc, ROUND, x, y, w, h, S(4), line);
    shape(dc, ROUND, x + t, y + t, w - 2 * t, h - 2 * t, S(4) - t, inside);
}

static void write(HDC dc, HFONT f, int x, int y, int w, int h, const WCHAR *s, COLORREF c, UINT align) {
    RECT r = { x, y, x + w, y + h };
    HGDIOBJ old = SelectObject(dc, f);
    SetTextCharacterExtra(dc, f == smallFont ? S(1) : 0);
    SetTextColor(dc, c); SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, s, -1, &r, align | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    SetTextCharacterExtra(dc, 0);
    SelectObject(dc, old);
}

static int textWidth(HDC dc, HFONT f, const WCHAR *s) {
    SIZE z;
    HGDIOBJ old = SelectObject(dc, f);
    GetTextExtentPoint32W(dc, s, lstrlenW(s), &z);
    SelectObject(dc, old);
    return z.cx + (f == smallFont ? S(1) * lstrlenW(s) : 0);
}

static void drawIcon(HDC dc, int icon, int x, int y, int n, COLORREF c) {
    float u = n / 14.0f;
    switch (icon) {
    case I_RECORD: shape(dc, DISC, x + u, y + u, 12 * u, 12 * u, 0, c); break;
    case I_PLAY:   shape(dc, RIGHT, x + 2 * u, y + u, 11 * u, 12 * u, 0, c); break;
    case I_STOP:   shape(dc, ROUND, x + 2 * u, y + 2 * u, 10 * u, 10 * u, u, c); break;
    case I_PAUSE:  fill(dc, x + S(2), y + S(1), S(4), S(12), c); fill(dc, x + S(8), y + S(1), S(4), S(12), c); break;
    case I_START:  fill(dc, x + S(1), y + S(2), S(2), S(10), c); shape(dc, LEFT, x + 4 * u, y + 2 * u, 9 * u, 10 * u, 0, c); break;
    case I_END:    fill(dc, x + S(11), y + S(2), S(2), S(10), c); shape(dc, RIGHT, x + u, y + 2 * u, 9 * u, 10 * u, 0, c); break;
    default: {
        WCHAR s[2] = { (WCHAR)icon, 0 };
        HFONT f = makeFont(n, FW_NORMAL, L"Segoe MDL2 Assets");
        write(dc, f, x - n, y - n, 3 * n, 3 * n, s, c, DT_CENTER);
        DeleteObject(f);
    } }
}

static void drawKey(HDC dc, int w, int h, const DRAWITEMSTRUCT *d) {
    WCHAR s[40]; int icon = 0, n = S(14);
    for (size_t i = 0; i < NCTLS; i++) if (hctl[i] == d->hwndItem) icon = icons[i];
    GetWindowTextW(d->hwndItem, s, 40);
    BOOL off = d->itemState & ODS_DISABLED, down = d->itemState & ODS_SELECTED, over = hot == d->hwndItem;
    COLORREF face = off ? th->bg : down ? th->down : over ? th->hot : th->key, ink = off ? th->off : th->text, line = th->line;
    if (!off && (icon == I_RECORD || icon == I_SAVE)) { line = face = down ? RGB(221, 58, 6) : over ? RGB(255, 107, 58) : ORANGE; ink = INK; }
    if ((d->itemState & ODS_FOCUS) && !(d->itemState & ODS_NOFOCUSRECT)) line = th->text;
    fill(dc, 0, 0, w, h, th->bg);
    box(dc, 0, 0, w, h, face, line);
    if (w <= S(40)) { drawIcon(dc, icon, (w - n) / 2, (h - n) / 2, n, ink); return; }
    int tw = textWidth(dc, smallFont, s), x = (w - n - S(9) - tw) / 2;
    drawIcon(dc, icon, x, (h - n) / 2, n, ink);
    write(dc, smallFont, x + n + S(9), 0, tw + S(4), h, s, ink, DT_LEFT);
}

// The source list, closed: h is the whole control
static void drawList(HWND h, HDC dc) {
    WCHAR s[200]; RECT r;
    GetClientRect(h, &r); GetWindowTextW(h, s, 200);
    BOOL on = IsWindowEnabled(h);
    int w = r.right, hh = r.bottom, m = S(4);
    fill(dc, 0, 0, w, hh, th->bg);
    box(dc, 0, 0, w, hh, on ? th->field : th->bg, GetFocus() == h ? th->dim : th->line);
    write(dc, font, S(10), 0, w - S(38), hh, s, on ? th->text : th->off, DT_LEFT);
    POINT v[3] = { { w - S(20), hh / 2 - m / 2 }, { w - S(20) + m, hh / 2 + m - m / 2 }, { w - S(20) + 2 * m, hh / 2 - m / 2 } };
    HPEN pen = CreatePen(PS_SOLID, max(S(1), 1), on ? th->dim : th->off);
    HGDIOBJ old = SelectObject(dc, pen);
    Polyline(dc, v, 3);
    SelectObject(dc, old); DeleteObject(pen);
}

static WNDPROC keyProc, listProc;
static LRESULT CALLBACK hotKeyProc(HWND h, UINT m, WPARAM w, LPARAM l) {       // buttons light up under the mouse
    if (m == WM_MOUSEMOVE && hot != h) {
        TRACKMOUSEEVENT t = { sizeof t, TME_LEAVE, h, 0 };
        TrackMouseEvent(&t);
        hot = h; InvalidateRect(h, NULL, FALSE);
    }
    if (m == WM_MOUSELEAVE) { hot = NULL; InvalidateRect(h, NULL, FALSE); }
    return CallWindowProcW(keyProc, h, m, w, l);
}

static LRESULT CALLBACK flatListProc(HWND h, UINT m, WPARAM w, LPARAM l) {     // paints the source list our way
    if (m == WM_ERASEBKGND) return 1;
    if (m == WM_PAINT) { PAINTSTRUCT ps; drawList(h, BeginPaint(h, &ps)); EndPaint(h, &ps); return 0; }
    LRESULT r = CallWindowProcW(listProc, h, m, w, l);
    if (m == WM_SETFOCUS || m == WM_KILLFOCUS || m == WM_ENABLE || m == WM_LBUTTONDOWN || m == WM_LBUTTONUP || m == WM_CAPTURECHANGED ||
        m == CB_SETCURSEL) InvalidateRect(h, NULL, FALSE);
    return r;
}

static void setButton(int id, const WCHAR *text, int icon) {
    for (size_t i = 0; i < NCTLS; i++) if (ctls[i].id == id) icons[i] = icon;
    SetWindowTextW(ctl(id), text);
    redraw(id);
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

// ---- output size ----
static const struct { const WCHAR *name; int w, h; } sizes[] = {      // 0: whatever keeps the shape
    { L"Original", 0, 0 }, { L"4K   2160p", 0, 2160 }, { L"QHD   1440p", 0, 1440 }, { L"Full HD   1080p", 0, 1080 }, { L"HD   720p", 0, 720 },
    { L"Vertical   1080 \u00D7 1920", 1080, 1920 }, { L"Square   1080 \u00D7 1080", 1080, 1080 }, { L"Custom", 0, 0 },
};
#define NSIZES ((int)(sizeof sizes / sizeof *sizes))

static int sizeIndex(void) { return max((int)SendMessageW(ctl(ID_SIZE), CB_GETCURSEL, 0, 0), 0); }
static BOOL customSize(void) { return sizeIndex() == NSIZES - 1; }
static BOOL isCustomCtl(int id) { return id == ID_WIDE || id == ID_BY || id == ID_HIGH; }

// The video size for a picture of w x h. FALSE if the custom size makes no sense. One of its boxes can be empty
static BOOL videoSize(int w, int h, int *vw, int *vh) {
    int i = sizeIndex(), a = sizes[i].w, b = sizes[i].h;
    if (customSize()) {
        a = GetDlgItemInt(win, ID_WIDE, NULL, FALSE); b = GetDlgItemInt(win, ID_HIGH, NULL, FALSE);
        BOOL noA = !GetWindowTextLengthW(ctl(ID_WIDE)), noB = !GetWindowTextLengthW(ctl(ID_HIGH));
        if ((noA && noB) || (!noA && (a < 16 || a > 8192)) || (!noB && (b < 16 || b > 8192))) return FALSE;
    }
    *vw = a ? a : b ? MulDiv(w, b, max(h, 1)) : w;
    *vh = b ? b : a ? MulDiv(h, a, max(w, 1)) : h;
    *vw = max(*vw & ~1, 2); *vh = max(*vh & ~1, 2);     // H.264 needs even numbers
    return TRUE;
}

// The size to save a picture of w x h: just what the video needs, never enlarged. Same fit as encode(), without the bars
static void savedSize(int w, int h, int *sw, int *sh) {
    int vw, vh;
    *sw = w; *sh = h;
    if (!videoSize(w, h, &vw, &vh)) return;
    int fw = MulDiv(w, vh, h), fh = MulDiv(h, vw, w);
    if (abs(fw - vw) < 4) fw = vw; else fw = min(fw, vw);
    if (abs(fh - vh) < 4) fh = vh; else fh = min(fh, vh);
    if (fw > w || fh > h || (w - fw < 2 && h - fh < 2)) return;     // a pixel less isn't worth the blur
    *sw = max(fw, 1); *sh = max(fh, 1);
}

static BOOL sizeOk(void) {
    int w, h;
    if (videoSize(16, 16, &w, &h)) return TRUE;
    status(L"Width and height must be between 16 and 8192");
    return FALSE;
}

// Shows the two boxes only with "Custom", next to a shorter list
static void showCustom(void) {
    BOOL on = customSize(), setup = state != REVIEW && state != TRIMMING;
    for (size_t i = 0; i < NCTLS; i++) {
        if (isCustomCtl(ctls[i].id)) ShowWindow(hctl[i], on && setup ? SW_SHOWNA : SW_HIDE);
        if (ctls[i].id == ID_SIZE) SetWindowPos(hctl[i], NULL, 0, 0, S(on ? 200 : ctls[i].w), S(ctls[i].h), SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    InvalidateRect(win, NULL, TRUE);
}

// ---- the four numbers under the picture ----
static WCHAR meterName[4][16], meterValue[4][24];

static void clockStr(WCHAR *s, double sec) {    // m:ss or h:mm:ss
    int t = (int)(sec + 0.5);
    if (t < 3600) swprintf(s, 24, L"%d:%02d", t / 60, t % 60);
    else          swprintf(s, 24, L"%d:%02d:%02d", t / 3600, t / 60 % 60, t % 60);
}

static void timeStr(WCHAR *s, int n, int f) {   // n frames as m:ss.cc
    int cs = f ? (int)(n * 100LL / f) : 0;
    swprintf(s, 24, L"%d:%02d.%02d", cs / 6000, cs / 100 % 60, cs % 100);
}

static void showMeter(void) {
    static const WCHAR *setup[] = { L"FRAMES", L"VIDEO", L"ELAPSED", L"1 H BECOMES" }, *player[] = { L"POSITION", L"START", L"END", L"LENGTH" };
    BOOL edit = state == REVIEW || state == TRIMMING, busy = state == ENCODING || state == TRIMMING;
    for (int i = 0; i < 4; i++) wcscpy(meterName[i], edit ? player[i] : setup[i]);
    if (edit) {
        timeStr(meterValue[0], cur, fps); timeStr(meterValue[1], trimIn, fps);
        timeStr(meterValue[2], trimOut + 1, fps); timeStr(meterValue[3], trimOut + 1 - trimIn, fps);
    } else {
        int n = state == IDLE ? 0 : frames, f = getFps(); double every = getEvery();
        swprintf(meterValue[0], 24, L"%d", n);
        timeStr(meterValue[1], n, f);
        clockStr(meterValue[2], state == IDLE ? 0 : (double)((recMs + (state == RECORDING ? GetTickCount64() - recStart : 0)) / 1000));
        if (f && every) clockStr(meterValue[3], 3600 / every / f); else wcscpy(meterValue[3], L"--");
    }
    if (busy) { wcscpy(meterName[3], L"RENDER"); swprintf(meterValue[3], 24, L"%d%%", encTotal ? MulDiv(100, encDone, encTotal) : 0); }
    WCHAR s[200] = L"";                         // for screen readers
    for (int i = 0; i < 4; i++) { wcscat(s, meterName[i]); wcscat(s, L" "); wcscat(s, meterValue[i]); wcscat(s, i < 3 ? L", " : L""); }
    SetWindowTextW(ctl(ID_METER), s);
    redraw(ID_METER);
}

static void drawMeter(HDC dc, int w, int h) {
    fill(dc, 0, 0, w, h, th->bg);
    for (int i = 0; i < 4; i++) {
        int x = w * i / 4 + (i ? S(12) : 0), cw = w / 4 - S(12);
        if (i) fill(dc, w * i / 4, S(2), max(S(1), 1), h - S(4), th->line);
        write(dc, smallFont, x, 0, cw + S(8), S(14), meterName[i], th->dim, DT_LEFT);
        COLORREF c = state == IDLE && i < 3 ? th->off : i == 3 && (state == ENCODING || state == TRIMMING) ? ORANGE : th->text;
        write(dc, bigFont, x, S(15), cw + S(8), h - S(15), meterValue[i], c, DT_LEFT);
    }
}

static void showEstimate(void) {
    showMeter();
    if (state != IDLE) return;
    if (!getEvery())    status(L"EVERY must be between 0.1 and 86400 seconds");
    else if (!getFps()) status(L"PLAYBACK must be between 1 and 240 FPS");
    else if (sizeOk())  status(noFfmpeg ? L"Ready to capture pictures only (ffmpeg not found)" : L"Ready");
}

// ---- "ffmpeg not found" notice ----
static BOOL noticeOn(void) { return noFfmpeg && !noticeHidden && state == IDLE; }

static void showNotice(void) {
    for (size_t i = 0; i < NCTLS; i++) if (ctls[i].panel == NOTICE) ShowWindow(hctl[i], noticeOn() ? SW_SHOWNA : SW_HIDE);
    redraw(ID_VIEW);
}

static void drawNotice(HDC dc, int w, int h) {
    int x = S(16), tw = w - 2 * x;
    fill(dc, 0, 0, w, h, th->bg);
    fill(dc, 0, 0, w, S(2), ORANGE);
    write(dc, smallFont, x, S(10), tw, S(16), L"FFMPEG NOT FOUND", th->text, DT_LEFT);
    write(dc, font, x, S(28), tw, S(18), L"You can capture pictures, but the video can't be made without it.", th->text, DT_LEFT);
    write(dc, font, x, S(52), tw, S(18), L"1.  Download the ZIP and open it.", th->dim, DT_LEFT);
    write(dc, font, x, S(71), tw, S(18), L"2.  Copy ffmpeg.exe from its \"bin\" folder to the app folder.", th->dim, DT_LEFT);
    write(dc, font, x, S(134), tw - S(38), S(24), L"Advanced:  " FFMPEG_CMD, th->dim, DT_LEFT);
}

static void copyCommand(void) {
    HGLOBAL m = GlobalAlloc(GMEM_MOVEABLE, sizeof FFMPEG_CMD);
    if (!m) return;
    memcpy(GlobalLock(m), FFMPEG_CMD, sizeof FFMPEG_CMD);
    GlobalUnlock(m);
    BOOL ok = OpenClipboard(win);
    if (ok) { EmptyClipboard(); ok = SetClipboardData(CF_UNICODETEXT, m) != NULL; CloseClipboard(); }
    if (!ok) GlobalFree(m);
    status(ok ? L"Command copied. Paste it in a terminal" : L"Couldn't copy the command");
}

static void setState(int s) {
    if (state == RECORDING && s != RECORDING) recMs += GetTickCount64() - recStart;
    if (state != RECORDING && s == RECORDING) recStart = GetTickCount64();
    state = s;
    BOOL idle = s == IDLE, choose = idle || s == PAUSED, player = s == REVIEW || s == TRIMMING;
    for (size_t i = 0; i < NCTLS; i++)
        if (ctls[i].panel && ctls[i].panel != NOTICE && !isCustomCtl(ctls[i].id)) ShowWindow(hctl[i], (ctls[i].panel == PLAYER) == player ? SW_SHOWNA : SW_HIDE);
    ShowWindow(ctl(ID_PROGRESS), s == ENCODING || s == TRIMMING ? SW_SHOWNA : SW_HIDE);
    if (s == RECORDING) setButton(ID_MAIN, L"PAUSE", I_PAUSE);
    else                setButton(ID_MAIN, s == PAUSED ? L"RESUME" : L"REC", I_RECORD);
    EnableWindow(ctl(ID_MAIN), s != ENCODING);
    EnableWindow(ctl(ID_STOP), s == RECORDING || s == PAUSED);
    EnableWindow(ctl(ID_EVERY), choose);
    EnableWindow(ctl(ID_FPS), s != ENCODING);
    EnableWindow(ctl(ID_SIZE), idle);           // the pictures are saved in this size
    EnableWindow(ctl(ID_WIDE), idle);
    EnableWindow(ctl(ID_HIGH), idle);
    EnableWindow(ctl(ID_SCREEN), choose);
    EnableWindow(ctl(ID_REFRESH), choose);
    EnableWindow(ctl(ID_FOLDER), idle);
    EnableWindow(ctl(ID_BROWSE), idle);
    EnableWindow(ctl(ID_IN), s == REVIEW);
    EnableWindow(ctl(ID_OUT), s == REVIEW);
    EnableWindow(ctl(ID_NEW), s == REVIEW);
    EnableWindow(ctl(ID_SAVE), s == REVIEW && (trimIn > 0 || trimOut < frames - 1));
    SetWindowTextW(win, s == RECORDING ? L"\u25CF Recording - " APP : s == PAUSED ? L"Paused - " APP : APP);
    if (choose || s == RECORDING) SetTimer(win, TIMER_LIVE, 1000, NULL); else KillTimer(win, TIMER_LIVE);
    showCustom();
    showNotice();
    showMeter();
}

// ---- preview ----
// Makes the preview bitmap match the shape of a w x h image
static void fitView(int w, int h) {
    int bw = S(480), bh = S(270);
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
    srcW = w; srcH = h;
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
    UINT w = 1, h = 1;
    GdipGetImageWidth(img, &w); GdipGetImageHeight(img, &h);
    if (state >= REVIEW) fitView(vidW, vidH); else fitView(w, h);
    if (!GdipCreateFromHDC(viewDC, &g)) {
        // Fits the image in the video's shape, like encode() does
        int dw = viewW, dh = MulDiv(viewW, h, w);
        if (dh > viewH) { dh = viewH; dw = MulDiv(viewH, w, h); }
        PatBlt(viewDC, 0, 0, viewW, viewH, BLACKNESS);
        GdipSetInterpolationMode(g, 6);     // high quality bilinear
        GdipDrawImageRectI(g, img, (viewW - dw) / 2, (viewH - dh) / 2, dw, dh);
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

// Copies area r of the screen, or window t (even if other windows cover it), into an image of the same size as r
static BOOL grab(HDC mem, HDC scr, HWND t, const RECT *r) {
    int w = r->right - r->left, h = r->bottom - r->top;
    if (!t) return BitBlt(mem, 0, 0, w, h, scr, r->left, r->top, SRCCOPY);
    RECT full;
    if (locked() || !GetWindowRect(t, &full)) return FALSE;
    HDC tmp = CreateCompatibleDC(scr);
    HBITMAP bmp = CreateCompatibleBitmap(scr, full.right - full.left, full.bottom - full.top);
    HGDIOBJ old = SelectObject(tmp, bmp);
    BOOL ok = bmp && PrintWindow(t, tmp, 2)         // PW_RENDERFULLCONTENT: needed for browsers and other GPU-drawn apps
              && BitBlt(mem, 0, 0, w, h, tmp, r->left - full.left, r->top - full.top, SRCCOPY);
    SelectObject(tmp, old);
    DeleteObject(bmp); DeleteDC(tmp);
    return ok;
}

static void liveView(void) {
    if ((state != IDLE && state != PAUSED) || IsIconic(win)) return;
    HWND t = chosenWindow();
    RECT r;
    BOOL ok = chosenArea(t, &r);
    if (ok) {
        int w = r.right - r.left, h = r.bottom - r.top;
        HDC scr = GetDC(NULL), mem = CreateCompatibleDC(scr);
        HBITMAP bmp = CreateCompatibleBitmap(scr, w, h);
        HGDIOBJ old = SelectObject(mem, bmp);
        ok = bmp && grab(mem, scr, t, &r);
        if (ok) viewFromDC(mem, w, h);
        SelectObject(mem, old);
        DeleteObject(bmp); DeleteDC(mem); ReleaseDC(NULL, scr);
    }
    noSource = t && !ok;
    if (noSource) redraw(ID_VIEW);
}

// A small caption over the picture. Returns its width
static int tag(HDC dc, int x, int y, const WCHAR *s, COLORREF c, BOOL rec) {
    int lead = rec ? S(20) : 0, w = textWidth(dc, smallFont, s) + S(15) + lead, h = S(22);
    if (x < 0) x += S(480) - w;                 // negative: measured from the right
    shape(dc, ROUND, x, y, w, h, S(3), BLACK);
    if (rec) {
        float d = S(13), i = S(7), cy = y + h / 2.0f, cx = x + S(8) + d / 2;
        shape(dc, RING, cx - d / 2, cy - d / 2, d, d, dpi / 96.0f * 1.25f, ORANGE);
        shape(dc, DISC, cx - i / 2, cy - i / 2, i, i, 0, ORANGE);
    }
    write(dc, smallFont, x + S(8) + lead, y, w, h, s, c, DT_LEFT);
    return w;
}

static void drawView(HDC dc, int w, int h) {
    COLORREF white = WHITE, grey = RGB(165, 165, 162);
    BOOL live = state == IDLE || state == PAUSED, none = live && noSource;
    fill(dc, 0, 0, w, h, BLACK);
    if (viewBmp && !none) BitBlt(dc, (w - viewW) / 2, (h - viewH) / 2, viewW, viewH, viewDC, 0, 0, SRCCOPY);
    if (none) write(dc, smallFont, 0, 0, w, noticeOn() ? S(NOTICE_Y) : h, L"WINDOW MINIMIZED OR CLOSED", grey, DT_CENTER);

    if (state == RECORDING) {                   // frame, like the tally light of a camera
        int t = S(2);
        fill(dc, 0, 0, w, t, ORANGE); fill(dc, 0, h - t, w, t, ORANGE); fill(dc, 0, 0, t, h, ORANGE); fill(dc, w - t, 0, t, h, ORANGE);
    }
    tag(dc, S(12), S(12), state == RECORDING ? L"REC" : state == PAUSED ? L"PAUSED" : state == IDLE ? L"LIVE" : state == REVIEW ? L"REVIEW" : L"RENDER",
        state == ENCODING || state == TRIMMING ? ORANGE : white, state == RECORDING);
    if (none) return;
    WCHAR s[60]; int vw, vh;
    BOOL mine = state != IDLE && (LONGLONG)outW * outH > (LONGLONG)srcW * srcH, ok = videoSize(mine ? outW : srcW, mine ? outH : srcH, &vw, &vh);
    if (state >= REVIEW) swprintf(s, 60, L"%d\u00D7%d  %d FPS", vidW, vidH, fps);
    else if (ok && (abs(vw - srcW) > 1 || abs(vh - srcH) > 1)) swprintf(s, 60, L"%d\u00D7%d  \u203A  %d\u00D7%d", srcW, srcH, vw, vh);
    else                 swprintf(s, 60, L"%d\u00D7%d", srcW, srcH);
    tag(dc, -S(12), S(12), s, grey, FALSE);
}

static void drawProgress(HDC dc, int w, int h) {
    fill(dc, 0, 0, w, h, th->line);
    fill(dc, 0, 0, encTotal ? MulDiv(w, encDone, encTotal) : 0, h, ORANGE);
}

// ---- timeline ----
#define HANDLE_W S(9)
static int frameX(int n, int w) { return HANDLE_W + (frames > 1 ? MulDiv(n, w - 2 * HANDLE_W, frames - 1) : 0); }

static void drawTimeline(HDC dc, int w, int h) {
    int a = frameX(trimIn, w), b = frameX(trimOut, w), c = frameX(cur, w), y = S(12), bh = h - y, t = S(2);
    fill(dc, 0, 0, w, h, th->bg);
    // Ruler: a mark every 1, 2, 5, 10... frames, whatever leaves enough room. Every fifth is longer
    static const int steps[] = { 1, 2, 5, 10, 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000, 50000, 100000 };
    int step = steps[0];
    for (size_t i = 0; i < sizeof steps / sizeof *steps && (step = steps[i], (LONGLONG)step * (w - 2 * HANDLE_W) < (LONGLONG)S(7) * frames); i++);
    for (LONGLONG n = 0; n < frames; n += step) {
        int tall = n / step % 5 ? S(3) : S(6);
        fill(dc, frameX((int)n, w), S(9) - tall, max(S(1), 1), tall, th->dim);
    }
    fill(dc, HANDLE_W, y, w - 2 * HANDLE_W, bh, th->field);
    fill(dc, a, y, b - a, bh, th->hot);
    fill(dc, a, y, b - a, t, ORANGE); fill(dc, a, h - t, b - a, t, ORANGE);
    fill(dc, a - HANDLE_W, y, HANDLE_W, bh, ORANGE);
    fill(dc, b, y, HANDLE_W, bh, ORANGE);
    fill(dc, a - HANDLE_W / 2 - 1, y + bh / 3, t, bh / 3, INK);
    fill(dc, b + HANDLE_W / 2 - 1, y + bh / 3, t, bh / 3, INK);
    fill(dc, c - t / 2, S(4), t, h - S(4), th->text);
    shape(dc, ROUND, c - S(4), 0, S(8), S(9), S(2), th->text);
}

static void showTimes(void) {
    showMeter();
    BOOL can = state == REVIEW && (trimIn > 0 || trimOut < frames - 1);
    if (can != IsWindowEnabled(ctl(ID_SAVE))) { EnableWindow(ctl(ID_SAVE), can); redraw(ID_SAVE); }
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
    setButton(ID_PLAY, L"PLAY", I_PLAY);
}

static void play(void) {
    WCHAR cmd[1024]; HANDLE rd, wr;
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };
    if (cur < trimIn || cur >= trimOut) cur = trimIn;
    if (!CreatePipe(&rd, &wr, &sa, 1 << 20)) return;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    fitView(vidW, vidH);
    swprintf(cmd, 1024, L"\"%ls\" -v error -ss %.6f -i \"..\\%ls.mp4\" -frames:v %d -vf scale=%d:%d -pix_fmt bgr0 -f rawvideo -",
             ffmpeg, cur ? (cur - 0.5) / fps : 0.0, name, trimOut - cur + 1, viewW, viewH);
    BOOL ok = runFfmpeg(cmd, wr, NULL, &playProc);
    CloseHandle(wr);
    if (!ok) { CloseHandle(rd); status(L"Couldn't run ffmpeg"); return; }
    Player *p = malloc(sizeof *p);
    *p = (Player){ rd, InterlockedIncrement(&playId), cur, viewW * viewH * 4, fps };
    CloseHandle(CreateThread(NULL, 0, playerThread, p, 0, NULL));
    setButton(ID_PLAY, L"PAUSE", I_PAUSE);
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

// Looks next to the .exe first, then in PATH. The PATH in the registry includes what was installed while the app is open
static BOOL findFfmpeg(void) {
    GetModuleFileNameW(NULL, ffmpeg, MAX_PATH);
    WCHAR *slash = wcsrchr(ffmpeg, L'\\');
    if (slash && slash - ffmpeg < MAX_PATH - 12) {
        wcscpy(slash + 1, L"ffmpeg.exe");
        if (GetFileAttributesW(ffmpeg) != INVALID_FILE_ATTRIBUTES) return TRUE;
    }
    DWORD n = SearchPathW(NULL, L"ffmpeg.exe", NULL, MAX_PATH, ffmpeg, NULL);
    if (n > 0 && n < MAX_PATH) return TRUE;
    static WCHAR path[32768];
    for (int i = 0; i < 2; i++) {
        DWORD size = sizeof path;
        if (RegGetValueW(i ? HKEY_LOCAL_MACHINE : HKEY_CURRENT_USER, i ? L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment" : L"Environment",
                         L"Path", RRF_RT_REG_SZ, NULL, path, &size) || !*path) continue;
        n = SearchPathW(path, L"ffmpeg.exe", NULL, MAX_PATH, ffmpeg, NULL);
        if (n > 0 && n < MAX_PATH) return TRUE;
    }
    return FALSE;
}

static void checkFfmpeg(void) {
    BOOL was = noFfmpeg;
    noFfmpeg = !findFfmpeg();
    if (noFfmpeg != was) { showNotice(); showEstimate(); }
}

static void openAppFolder(void) {
    WCHAR dir[MAX_PATH];
    GetModuleFileNameW(NULL, dir, MAX_PATH);
    WCHAR *slash = wcsrchr(dir, L'\\');
    if (slash) slash[1] = 0;
    ShellExecuteW(win, L"open", dir, NULL, NULL, SW_SHOWNORMAL);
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
    showMeter();
    if (state == PAUSED) status(L"Paused. Resume, stop, or choose another source");
    else                 status(L"Saving pictures in %ls", name);
}

static void capture(void) {
    RECT r = area;
    if (target && !IsWindow(target)) {
        KillTimer(win, TIMER_CAPTURE);
        setState(PAUSED);
        status(L"Paused: the window was closed. Press Stop, or record something else.");
        return;
    }
    if (target && !windowArea(target, &r)) {
        status(L"Waiting: the window is minimized or not responding (%d frames)", frames);
        return;
    }
    int w = r.right - r.left, h = r.bottom - r.top;
    HDC scr = GetDC(NULL), mem = CreateCompatibleDC(scr);
    HBITMAP bmp = CreateCompatibleBitmap(scr, w, h);
    HGDIOBJ old = SelectObject(mem, bmp);
    // Fails while the PC is locked: that frame is simply skipped
    // (Another program can press Stop while we wait for the window to draw itself: then this one is too late)
    BOOL grabbed = bmp && grab(mem, scr, target, &r) && state == RECORDING;
    if (grabbed) {
        CURSORINFO ci = { sizeof ci }; ICONINFO ii;
        if (GetCursorInfo(&ci) && ci.flags == CURSOR_SHOWING &&
            (!target || GetAncestor(WindowFromPoint(ci.ptScreenPos), GA_ROOT) == target) && GetIconInfo(ci.hCursor, &ii)) {
            DrawIconEx(mem, ci.ptScreenPos.x - r.left - (int)ii.xHotspot, ci.ptScreenPos.y - r.top - (int)ii.yHotspot,
                       ci.hCursor, 0, 0, 0, NULL, DI_NORMAL);
            DeleteObject(ii.hbmMask);
            if (ii.hbmColor) DeleteObject(ii.hbmColor);
        }
    }
    if (grabbed) viewFromDC(mem, w, h);
    int sw, sh;
    savedSize(w, h, &sw, &sh);
    if (grabbed && (sw != w || sh != h)) {      // if there's no memory for this, the full picture is saved
        HDC to = CreateCompatibleDC(scr);
        HBITMAP fitted = CreateCompatibleBitmap(scr, sw, sh);
        HGDIOBJ was = SelectObject(to, fitted);
        SetStretchBltMode(to, HALFTONE);
        SetBrushOrgEx(to, 0, 0, NULL);
        BOOL ok = fitted && StretchBlt(to, 0, 0, sw, sh, mem, 0, 0, w, h, SRCCOPY);
        SelectObject(to, was); DeleteDC(to);
        SelectObject(mem, old);
        if (ok) { DeleteObject(bmp); bmp = fitted; } else if (fitted) DeleteObject(fitted);
    }
    else SelectObject(mem, old);
    if (grabbed) {
        WCHAR path[MAX_PATH + 16];
        swprintf(path, MAX_PATH + 16, L"%ls\\%06d.jpg", session, frames + 1);
        if (saveJpg(bmp, path)) {
            if ((LONGLONG)w * h > (LONGLONG)outW * outH) { outW = w; outH = h; }
            frames++;
            showProgress();
        }
        else {
            DeleteFileW(path);
            KillTimer(win, TIMER_CAPTURE);
            setState(PAUSED);
            status(L"Paused: can't write image (disk full?)");
        }
    }
    DeleteObject(bmp); DeleteDC(mem); ReleaseDC(NULL, scr);
}

static BOOL pickSource(void) {
    HWND t = chosenWindow();
    if (!chosenArea(t, &area)) { status(L"That window is minimized or closed. Open it or choose another."); return FALSE; }
    target = t;
    return TRUE;
}

static void record(void) {
    double every = getEvery();
    if (!every) { status(L"Seconds must be between 0.1 and 86400"); return; }
    setState(RECORDING);
    SetTimer(win, TIMER_CAPTURE, (UINT)(every * 1000 + 0.5), NULL);
    capture();
}

static void resume(void) { if (pickSource()) record(); }

static void start(void) {
    if (!getEvery() || !getFps() || !sizeOk()) { showEstimate(); return; }
    if (!pickSource()) return;
    GetWindowTextW(ctl(ID_FOLDER), folder, MAX_PATH);
    SHCreateDirectoryExW(win, folder, NULL);

    SYSTEMTIME t; GetLocalTime(&t);
    swprintf(name, 64, L"timelapse_%04d-%02d-%02d_%02d-%02d-%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    if (wcslen(folder) + wcslen(name) + 20 > MAX_PATH ||
        (swprintf(session, MAX_PATH, L"%ls\\%ls", folder, name), !CreateDirectoryW(session, NULL))) {
        status(L"Can't create a folder there");
        return;
    }
    frames = outW = outH = 0; recMs = 0;
    record();
}

static void pause(void) {
    KillTimer(win, TIMER_CAPTURE);
    setState(PAUSED);
    showProgress();
    liveView();
}

// ---- video ----
static void finish(const WCHAR *msg) {
    setState(IDLE);
    status(L"%ls", msg);
}

// Encodes frames first..first+count-1 straight from the images, so a trimmed video loses no quality.
// Pictures can have different sizes (source changed, window resized): ffmpeg fits each one in the video size,
// with black bars if the shape is different by more than a few pixels
static BOOL encode(int first, int count) {
    WCHAR cmd[2048], log[MAX_PATH + 16];
    int w = vidW, h = vidH;
    HANDLE wr;
    swprintf(cmd, 2048,
        L"\"%ls\" -y -hide_banner -nostats -stats_period 0.2 -progress pipe:1 -framerate %d -start_number %d -i %%06d.jpg -frames:v %d "
        L"-vf \"scale=w='if(lt(abs(iw*%d/ih-%d),4),%d,min(%d,iw*%d/ih))':h='if(lt(abs(iw*%d/ih-%d),4),%d,min(%d,ih*%d/iw))':out_color_matrix=bt709:out_range=tv,format=yuv420p,"
        L"pad=%d:%d:(ow-iw)/2:(oh-ih)/2,setsar=1\" "
        L"-c:v libx264 -crf 18 -preset medium -colorspace bt709 -color_primaries bt709 -color_trc bt709 "
        L"-movflags +faststart \"..\\%ls.mp4\"", ffmpeg, fps, first + 1, count, h, w, w, w, h, h, w, h, h, w, w, h, outName);
    swprintf(log, MAX_PATH + 16, L"%ls\\ffmpeg.log", session);
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };
    HANDLE hlog = CreateFileW(log, GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, 0, NULL);
    if (!CreatePipe(&encPipe, &wr, &sa, 1 << 16)) encPipe = wr = NULL;
    if (encPipe) SetHandleInformation(encPipe, HANDLE_FLAG_INHERIT, 0);
    encDone = 0; encTotal = count;
    BOOL ok = runFfmpeg(cmd, wr, hlog == INVALID_HANDLE_VALUE ? NULL : hlog, &encoder);
    if (wr) CloseHandle(wr);
    if (!ok && encPipe) CloseHandle(encPipe);
    if (hlog != INVALID_HANDLE_VALUE) CloseHandle(hlog);
    if (ok) SetTimer(win, TIMER_ENCODE, 200, NULL);
    return ok;
}

static void showEncoding(void) {
    const WCHAR *what = closeWhenDone ? L"Making video. Will close when done" : state == TRIMMING ? L"Saving trimmed video" : L"Making video";
    status(L"%ls... %d%%", what, encTotal ? MulDiv(100, encDone, encTotal) : 0);
    redraw(ID_PROGRESS);
    showMeter();
}

static void stop(void) {
    if (!getFps()) { status(L"Video FPS must be between 1 and 240"); return; }
    fps = getFps();
    KillTimer(win, TIMER_CAPTURE);
    if (!frames) { RemoveDirectoryW(session); finish(L"Nothing was captured"); return; }
    checkFfmpeg();
    if (noFfmpeg) { noticeHidden = FALSE; finish(L"Pictures saved. The video wasn't made: ffmpeg not found"); return; }
    videoSize(outW, outH, &vidW, &vidH);
    wcscpy(outName, name);
    if (!encode(0, frames)) { closeWhenDone = FALSE; finish(L"Couldn't run ffmpeg. The images are safe in the folder."); return; }
    setState(ENCODING);
    showEncoding();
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
    showEncoding();
}

// ffmpeg writes lines such as "frame=120"
static void readProgress(void) {
    char s[4096], *p; DWORD n;
    while (encPipe && PeekNamedPipe(encPipe, NULL, 0, NULL, &n, NULL) && n && ReadFile(encPipe, s, sizeof s - 1, &n, NULL) && n) {
        s[n] = 0;
        for (p = s; (p = strstr(p, "frame=")); ) {
            int v = strtol(p + 6, &p, 10);
            if (*p && v > encDone) encDone = min(v, encTotal);      // *p == 0: the number may be cut short
        }
        showEncoding();
    }
}

static void checkEncoder(void) {
    DWORD code; WCHAR s[MAX_PATH + 100];
    readProgress();
    if (WaitForSingleObject(encoder, 0) == WAIT_TIMEOUT) return;
    KillTimer(win, TIMER_ENCODE);
    GetExitCodeProcess(encoder, &code);
    CloseHandle(encoder);
    if (encPipe) CloseHandle(encPipe);
    encPipe = NULL;
    if (code) {
        closeWhenDone = FALSE;
        setState(state == TRIMMING ? REVIEW : IDLE);
        status(L"ffmpeg failed. Images are safe; see ffmpeg.log next to them.");
        return;
    }
    swprintf(s, MAX_PATH + 100, L"%ls\\ffmpeg.log", session);
    DeleteFileW(s);
    if (closeWhenDone) { DestroyWindow(win); return; }
    BOOL fresh = state == ENCODING;
    if (fresh) { trimIn = cur = 0; trimOut = frames - 1; }
    setState(REVIEW);
    if (fresh) viewFrame(0);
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
    HFONT old[] = { font, smallFont, bigFont };
    font = makeFont(S(13), FW_NORMAL, L"Bahnschrift");
    smallFont = makeFont(S(11), FW_SEMIBOLD, L"Bahnschrift");
    bigFont = makeFont(S(22), FW_NORMAL, L"Bahnschrift");
    for (size_t i = 0; i < NCTLS; i++) {
        const Ctl *c = &ctls[i];
        int x = S(c->x), y = S(c->y), w = S(c->w), h = S(c->h);
        SendMessageW(hctl[i], WM_SETFONT, (WPARAM)font, TRUE);
        if (*c->cls == L'E') SendMessageW(hctl[i], EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, 0);
        if (*c->cls == L'E') { int t = S(17); x += S(10); w -= S(20); y += (h - t) / 2; h = t; }     // WM_PAINT draws a box around it
        MoveWindow(hctl[i], x, y, w, h, TRUE);
        if (*c->cls == L'C') { SendMessageW(hctl[i], CB_SETITEMHEIGHT, -1, S(30) - 6); SendMessageW(hctl[i], CB_SETITEMHEIGHT, 0, S(26)); }
    }
    for (int i = 0; i < 3; i++) if (old[i]) DeleteObject(old[i]);
    showCustom();
}

// Boxes around the text fields
static void drawFields(HDC dc) {
    for (size_t i = 0; i < NCTLS; i++) {
        const Ctl *c = &ctls[i];
        if (*c->cls != L'E' || !IsWindowVisible(hctl[i])) continue;
        box(dc, S(c->x), S(c->y), S(c->w), S(c->h), IsWindowEnabled(hctl[i]) ? th->field : th->bg, GetFocus() == hctl[i] ? th->dim : th->line);
    }
}

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_COMMAND:
        switch (LOWORD(w)) {
        case ID_EVERY: case ID_FPS: if (HIWORD(w) == EN_CHANGE) showEstimate();   // fall through
        case ID_WIDE: case ID_HIGH: if (HIWORD(w) == EN_CHANGE && LOWORD(w) >= ID_WIDE) { showEstimate(); redraw(ID_VIEW); }   // fall through
        case ID_FOLDER: if (HIWORD(w) == EN_SETFOCUS || HIWORD(w) == EN_KILLFOCUS) InvalidateRect(h, NULL, FALSE); break;
        case ID_SIZE:
            if (HIWORD(w) == CBN_SELCHANGE) {
                if (customSize() && !GetWindowTextLengthW(ctl(ID_WIDE)) && !GetWindowTextLengthW(ctl(ID_HIGH))) {
                    SetDlgItemInt(h, ID_WIDE, srcW & ~1, FALSE);    // something to start from
                    SetDlgItemInt(h, ID_HIGH, srcH & ~1, FALSE);
                }
                showCustom(); showEstimate(); redraw(ID_VIEW);
            }
            if (HIWORD(w) == CBN_CLOSEUP) PostMessageW(h, WM_TYPESIZE, 0, 0);
            break;
        case ID_BROWSE: browse(); break;
        case ID_REFRESH: refreshSources(); liveView(); break;
        case ID_SCREEN:
            if (HIWORD(w) == CBN_DROPDOWN) refreshSources();    // windows come and go
            if (HIWORD(w) == CBN_SELCHANGE) { showEstimate(); liveView(); }
            break;
        case ID_PLAY: if (playProc) stopPlaying(); else play(); break;
        case ID_IN:   setTrim(FALSE); break;
        case ID_OUT:  setTrim(TRUE); break;
        case ID_SAVE: saveTrim(); break;
        case ID_NEW:  newRecording(); break;
        case ID_GET:  ShellExecuteW(h, L"open", FFMPEG_ZIP, NULL, NULL, SW_SHOWNORMAL); break;
        case ID_HERE: openAppFolder(); break;
        case ID_COPY: copyCommand(); break;
        case ID_HIDE: noticeHidden = TRUE; showNotice(); SetFocus(ctl(ID_MAIN)); break;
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
        if (w == TIMER_LIVE) { if (noFfmpeg) checkFfmpeg(); liveView(); if (state == RECORDING) showMeter(); }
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
    case WM_TYPESIZE:
        if (customSize() && GetFocus() == ctl(ID_SIZE)) { SetFocus(ctl(ID_WIDE)); SendMessageW(ctl(ID_WIDE), EM_SETSEL, 0, -1); }
        return 0;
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
        if (w == ID_SCREEN || w == ID_SIZE) {
            WCHAR s[300]; RECT r = d->rcItem;
            if (d->itemState & ODS_COMBOBOXEDIT) { drawList(d->hwndItem, d->hDC); return TRUE; }
            if ((int)d->itemID < 0) return TRUE;
            SendMessageW(d->hwndItem, CB_GETLBTEXT, d->itemID, (LPARAM)s);
            fill(d->hDC, r.left, r.top, r.right - r.left, r.bottom - r.top, d->itemState & ODS_SELECTED ? th->line : th->field);
            write(d->hDC, font, r.left + S(9), r.top, r.right - r.left - S(14), r.bottom - r.top, s, th->text, DT_LEFT);
            return TRUE;
        }
        int dw = d->rcItem.right, dh = d->rcItem.bottom;
        HDC mem = CreateCompatibleDC(d->hDC);
        HBITMAP bmp = CreateCompatibleBitmap(d->hDC, dw, dh);
        int saved = SaveDC(mem);
        SelectObject(mem, bmp);
        if (d->CtlType == ODT_BUTTON) drawKey(mem, dw, dh, d);
        else if (w == ID_VIEW) drawView(mem, dw, dh);
        else if (w == ID_NOTICE) drawNotice(mem, dw, dh);
        else if (w == ID_METER) drawMeter(mem, dw, dh);
        else if (w == ID_PROGRESS) drawProgress(mem, dw, dh);
        else if (w == ID_TIMELINE) drawTimeline(mem, dw, dh);
        else {
            WCHAR s[600];                       // labels and the status line
            GetWindowTextW(d->hwndItem, s, 600);
            fill(mem, 0, 0, dw, dh, th->bg);
            write(mem, w == ID_STATUS ? font : smallFont, 0, 0, dw, dh, s, th->dim, DT_LEFT);
        }
        BitBlt(d->hDC, 0, 0, dw, dh, mem, 0, 0, SRCCOPY);
        RestoreDC(mem, saved); DeleteDC(mem); DeleteObject(bmp);
        return TRUE;
    }
    case WM_ERASEBKGND: {
        RECT r; GetClientRect(h, &r);
        if (bgBrush) FillRect((HDC)w, &r, bgBrush);
        return TRUE;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        drawFields(BeginPaint(h, &ps));
        EndPaint(h, &ps);
        return 0;
    }
    case WM_CTLCOLORSTATIC: case WM_CTLCOLOREDIT: case WM_CTLCOLORLISTBOX: {
        BOOL field = m != WM_CTLCOLORSTATIC;    // a disabled text field also comes as "static"
        SetBkColor((HDC)w, field ? th->field : th->bg);
        SetTextColor((HDC)w, field ? th->text : th->dim);
        return (LRESULT)(field ? fieldBrush : bgBrush);
    }
    case WM_SETTINGCHANGE:
        if (l && !lstrcmpW((WCHAR *)l, L"ImmersiveColorSet")) setTheme();
        return 0;
    case WM_DISPLAYCHANGE:
        if (state == IDLE || state == PAUSED) { refreshSources(); liveView(); }
        return 0;
    case WM_DPICHANGED: {
        RECT *r = (RECT *)l;
        SetWindowPos(h, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        dpi = LOWORD(w);
        stopPlaying();
        layout();
        if (state == IDLE || state == PAUSED) liveView(); else if (frames) viewFrame(state >= REVIEW ? cur : frames - 1);
        return 0;
    }
    case WM_CLOSE:
        if (state == ENCODING || state == TRIMMING) { closeWhenDone = TRUE; showEncoding(); return 0; }
        if (state == RECORDING || state == PAUSED) {
            if (state == RECORDING) pause();
            checkFfmpeg();
            if (noFfmpeg) {
                if (MessageBoxW(h, L"Stop recording and close?\n\nThe pictures are kept, but the video can't be made without ffmpeg.", APP, MB_OKCANCEL | MB_ICONQUESTION) == IDOK) DestroyWindow(h);
                return 0;
            }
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
        saveSetting(ID_EVERY, L"every"); saveSetting(ID_FPS, L"fps"); saveSetting(ID_SIZE, L"size"); saveSetting(ID_WIDE, L"width"); saveSetting(ID_HIGH, L"height"); saveSetting(ID_FOLDER, L"folder");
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
    RegisterClassW(&wc);

    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
    win = CreateWindowW(APP, APP, style, CW_USEDEFAULT, CW_USEDEFAULT, 100, 100, NULL, NULL, inst, NULL);
    for (size_t i = 0; i < NCTLS; i++)
        hctl[i] = CreateWindowW(ctls[i].cls, ctls[i].text, WS_CHILD | WS_VISIBLE | ctls[i].style, 0, 0, 0, 0,
                                win, (HMENU)(INT_PTR)ctls[i].id, inst, NULL);
    for (size_t i = 0; i < NCTLS; i++) {
        icons[i] = ctls[i].icon;
        if (icons[i]) keyProc = (WNDPROC)SetWindowLongPtrW(hctl[i], GWLP_WNDPROC, (LONG_PTR)hotKeyProc);
    }
    for (int i = 0; i < 2; i++) {
        HWND list = ctl(i ? ID_SIZE : ID_SCREEN);
        SetWindowTheme(list, L"", L"");
        listProc = (WNDPROC)SetWindowLongPtrW(list, GWLP_WNDPROC, (LONG_PTR)flatListProc);
    }
    for (int i = 0; i < NSIZES; i++) SendMessageW(ctl(ID_SIZE), CB_ADDSTRING, 0, (LPARAM)sizes[i].name);
    SendMessageW(ctl(ID_WIDE), EM_LIMITTEXT, 4, 0); SendMessageW(ctl(ID_HIGH), EM_LIMITTEXT, 4, 0);
    setTheme();
    dpi = GetDpiForWindow(win);
    RECT r = { 0, 0, MulDiv(CLIENT_W, dpi, 96), MulDiv(CLIENT_H, dpi, 96) };
    AdjustWindowRectExForDpi(&r, style, FALSE, 0, dpi);
    SetWindowPos(win, NULL, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER);
    layout();

    // WDA_EXCLUDEFROMCAPTURE: keep this window out of the timelapse (Win10 2004+). "Timelapse.exe --visible" allows screenshots of it
    if (!wcsstr(args, L"--visible")) SetWindowDisplayAffinity(win, 0x11);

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
    loadSetting(ID_WIDE, L"width", L""); loadSetting(ID_HIGH, L"height", L"");
    n = sizeof last;
    if (RegGetValueW(HKEY_CURRENT_USER, REG_PATH, L"size", RRF_RT_REG_SZ, NULL, last, &n)) *last = 0;
    int size = *last ? (int)SendMessageW(ctl(ID_SIZE), CB_FINDSTRINGEXACT, -1, (LPARAM)last) : 0;
    SendMessageW(ctl(ID_SIZE), CB_SETCURSEL, max(size, 0), 0);
    loadSetting(ID_FOLDER, L"folder", def);
    noFfmpeg = !findFfmpeg();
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
