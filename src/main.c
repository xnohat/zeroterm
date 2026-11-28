/* zeroterm - main loop, rendering, key handling, overlays. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pty.h>
#include <pwd.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "zt.h"

#define VERSION "0.1.2"
#define HTTP_IDLE_MS (10 * 60 * 1000)
#define FRAME_MS 16

enum { MODE_TERM, MODE_SELECT, MODE_MENU, MODE_QR, MODE_SCROLL };

static struct term T;
static int fi = 1, lang, cfg_port = 8080;
static const struct font *F, *UI;
static int ox, oy;
static int master = -1;
static pid_t child;
static volatile sig_atomic_t quit;
static uint64_t cache[MAXROWS][MAXCOLS];
static int mode, need = 1, last_badge = -1;
static char *wq;
static int wlen, wcap;
static char toast_msg[80];
static long toast_until;
static int sel_x, sel_y, anc_x, anc_y, marking;    /* y is relative to the live screen */

/* ---- strings ---- */
#define NLANG 5
static const char *const lang_code[NLANG] = { "en", "vi", "zh", "ja", "ko" };
const char *zt_lang(void) { return lang_code[lang]; }

enum { S_COPIED, S_EMPTY, S_SELECT, S_NONET, S_NOQR, S_WEBOFF, S_WEBFAIL, S_BRIGHT, S_SCROLL, S_NSTR };
static const char *const str[NLANG][S_NSTR] = {
    { "Copied %d chars", "Clipboard is empty", "SELECT: v mark, Enter copy", "No network",
      "QR library missing", "Web clipboard off", "Cannot start web server", "Brightness %d%%",
      "SCROLL: f x line  z c page  q exit" },
    { "Đã copy %d ký tự", "Clipboard trống", "CHỌN: v đánh dấu, Enter copy", "Không có mạng",
      "Thiếu thư viện QR", "Đã tắt web clipboard", "Không mở được web server", "Độ sáng %d%%",
      "CUỘN: f x dòng  z c trang  q thoát" },
    { "已复制 %d 个字符", "剪贴板为空", "选择: v 标记, Enter 复制", "无网络",
      "缺少 QR 库", "网页剪贴板已关闭", "无法启动网页服务", "亮度 %d%%",
      "滚动: f x 行  z c 页  q 退出" },
    { "%d 文字コピーしました", "クリップボードは空です", "選択: v マーク, Enter コピー", "ネットワークなし",
      "QR ライブラリなし", "Web クリップボード停止", "Web サーバー起動失敗", "明るさ %d%%",
      "スクロール: f x 行  z c ページ  q 終了" },
    { "%d자 복사됨", "클립보드가 비어 있음", "선택: v 표시, Enter 복사", "네트워크 없음",
      "QR 라이브러리 없음", "웹 클립보드 꺼짐", "웹 서버 시작 실패", "밝기 %d%%",
      "스크롤: f x 줄  z c 페이지  q 종료" },
};
#define TR(i) str[lang][i]

static const char *const menu_txt[NLANG][11] = {
    { "zeroterm " VERSION "  [English]",
      "Alt+Q  QR / web clipboard",
      "Alt+S  Select & copy",
      "Alt+V  Paste",
      "Alt+1  Smaller text      Alt+2  Bigger text",
      "Fn+L/M  Page up/down   Alt+Fn+F/X  Line",
      "Alt+U  Scroll mode (f x z c g G q)",
      "Tap Ctrl/Alt/Shift = applies to next key",
      "Here: Q S U V 1 2 · L language · X quit",
      "Esc closes this help (Fn+H)", NULL },
    { "zeroterm " VERSION "  [Tiếng Việt]",
      "Alt+Q  QR / web clipboard",
      "Alt+S  Chọn & copy",
      "Alt+V  Dán",
      "Alt+1  Chữ nhỏ hơn       Alt+2  Chữ to hơn",
      "Fn+L/M  Cuộn trang   Alt+Fn+F/X  Từng dòng",
      "Alt+U  Chế độ cuộn (f x z c g G q)",
      "Chạm Ctrl/Alt/Shift = áp cho phím kế tiếp",
      "Tại đây: Q S U V 1 2 · L ngôn ngữ · X thoát",
      "Esc đóng bảng này (Fn+H)", NULL },
    { "zeroterm " VERSION "  [中文]",
      "Alt+Q  二维码 / 网页剪贴板",
      "Alt+S  选择并复制",
      "Alt+V  粘贴",
      "Alt+1  缩小字体    Alt+2  放大字体",
      "Fn+L/M  翻页   Alt+Fn+F/X  逐行",
      "Alt+U  滚动模式 (f x z c g G q)",
      "单击 Ctrl/Alt/Shift = 作用于下一个键",
      "此处: Q S U V 1 2 · L 语言 · X 退出",
      "Esc 关闭帮助 (Fn+H)", NULL },
    { "zeroterm " VERSION "  [日本語]",
      "Alt+Q  QR / Web クリップボード",
      "Alt+S  選択してコピー",
      "Alt+V  貼り付け",
      "Alt+1  文字を小さく  Alt+2  文字を大きく",
      "Fn+L/M  ページ   Alt+Fn+F/X  1 行",
      "Alt+U  スクロールモード (f x z c g G q)",
      "Ctrl/Alt/Shift を単押し = 次のキーに適用",
      "ここで: Q S U V 1 2 · L 言語 · X 終了",
      "Esc でヘルプを閉じる (Fn+H)", NULL },
    { "zeroterm " VERSION "  [한국어]",
      "Alt+Q  QR / 웹 클립보드",
      "Alt+S  선택 및 복사",
      "Alt+V  붙여넣기",
      "Alt+1  글자 작게    Alt+2  글자 크게",
      "Fn+L/M  페이지   Alt+Fn+F/X  한 줄",
      "Alt+U  스크롤 모드 (f x z c g G q)",
      "Ctrl/Alt/Shift 한 번 누름 = 다음 키에 적용",
      "여기서: Q S U V 1 2 · L 언어 · X 종료",
      "Esc 도움말 닫기 (Fn+H)", NULL },
};

long now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000L + ts.tv_nsec / 1000000;
}

/* ---- config ---- */
static void cfg_path(char *p, size_t n, int mk)
{
    const char *x = getenv("XDG_CONFIG_HOME"), *h = getenv("HOME");
    if (x && *x) snprintf(p, n, "%.280s/zeroterm", x);
    else snprintf(p, n, "%.280s/.config/zeroterm", h ? h : "/tmp");
    if (mk)
        for (char *q = p + 1;; q++)
            if (*q == '/' || !*q) { char c = *q; *q = 0; mkdir(p, 0755); *q = c; if (!c) break; }
    strncat(p, "/config", n - strlen(p) - 1);
}

static void cfg_load(void)
{
    char p[340], line[80], v[40];
    cfg_path(p, sizeof p, 0);
    FILE *f = fopen(p, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        if (sscanf(line, "font=%39s", v) == 1) {
            for (int i = 0; i < zt_nfonts; i++) if (!strcmp(v, zt_fonts[i].name)) fi = i;
        } else if (sscanf(line, "lang=%39s", v) == 1) {
            for (int i = 0; i < NLANG; i++) if (!strcmp(v, lang_code[i])) lang = i;
        }
        else if (sscanf(line, "port=%39s", v) == 1 && atoi(v) > 1023 && atoi(v) < 65536) cfg_port = atoi(v);
    }
    fclose(f);
}

static void cfg_save(void)
{
    char p[340];
    cfg_path(p, sizeof p, 1);
    FILE *f = fopen(p, "w");
    if (!f) return;
    fprintf(f, "font=%s\nlang=%s\nport=%d\n", zt_fonts[fi].name, lang_code[lang], cfg_port);
    fclose(f);
}

/* ---- pty output queue ---- */
static void pty_flush(void)
{
    while (wlen > 0) {
        ssize_t w = write(master, wq, wlen);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) break;
        memmove(wq, wq + w, wlen - w);
        wlen -= w;
    }
}

static void pty_write(const char *s, int n)
{
    if (n <= 0 || wlen + n > 4 * CLIP_MAX) return;
    if (wlen + n > wcap) {
        char *np = realloc(wq, (wlen + n) * 2);
        if (!np) return;
        wq = np; wcap = (wlen + n) * 2;
    }
    memcpy(wq + wlen, s, n);
    wlen += n;
    pty_flush();
}

static void paste(const char *s, int n)
{
    char *b = malloc(n + 1);
    int m = 0;
    if (!b) return;
    for (int i = 0; i < n; i++) {
        if (s[i] == 0x1B) continue;                 /* never let pasted text end the paste */
        if (s[i] == '\r' && i + 1 < n && s[i + 1] == '\n') continue;
        b[m++] = s[i] == '\n' ? '\r' : s[i];
    }
    if (T.view) { T.view = 0; need = 1; }
    if (T.bracketed) pty_write("\033[200~", 6);
    pty_write(b, m);
    if (T.bracketed) pty_write("\033[201~", 6);
    free(b);
}

void http_type(const char *s, int n) { paste(s, n); }

/* ---- drawing ---- */
static int full;    /* next render also repaints the margins around the grid */
static void invalidate(void) { memset(cache, 0xFF, sizeof cache); need = 1; full = 1; }

static void toast(const char *msg, int ms)
{
    snprintf(toast_msg, sizeof toast_msg, "%s", msg);
    toast_until = now_ms() + ms;
    invalidate();
}

static int text_cells(const char *s)    /* width of UTF-8 text in cells */
{
    int n = 0;
    while (*s) {
        uint32_t c = (unsigned char)*s++;
        int k = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
        if (k) c &= 0x3F >> k;
        while (k-- && (*s & 0xC0) == 0x80) c = c << 6 | (*s++ & 0x3F);
        n += zt_wide(c) ? 2 : 1;
    }
    return n;
}

static void apply_font(int idx, int announce)
{
    struct winsize ws = {0};
    if (idx < 0) idx = 0;
    if (idx >= zt_nfonts) idx = zt_nfonts - 1;
    fi = idx;
    F = &zt_fonts[fi];
    int cols = fb_w / F->w, rows = fb_h / F->h;
    if (cols > MAXCOLS) cols = MAXCOLS;
    if (rows > MAXROWS) rows = MAXROWS;
    ox = (fb_w - cols * F->w) / 2;
    oy = (fb_h - rows * F->h) / 2;
    term_resize(&T, cols, rows);
    fb_fill(0, 0, fb_w, fb_h, 0);
    invalidate();
    ws.ws_col = cols; ws.ws_row = rows; ws.ws_xpixel = fb_w; ws.ws_ypixel = fb_h;
    if (master >= 0) ioctl(master, TIOCSWINSZ, &ws);
    if (announce) {
        char m[40];
        snprintf(m, sizeof m, "%s  %dx%d", F->name, cols, rows);
        toast(m, 1200);
        cfg_save();
    }
}

static int in_sel(int x, int y)
{
    if (!marking) return 0;
    int y0 = anc_y, x0 = anc_x, y1 = sel_y, x1 = sel_x;
    if (y0 > y1 || (y0 == y1 && x0 > x1)) { y0 = sel_y; x0 = sel_x; y1 = anc_y; x1 = anc_x; }
    if (y < y0 || y > y1) return 0;
    if (marking == 2) return 1;
    return (y > y0 || x >= x0) && (y < y1 || x <= x1);
}

static uint16_t dim(uint16_t a, uint16_t b)     /* halfway between two colours */
{
    return ((a >> 1) & 0x7BEF) + ((b >> 1) & 0x7BEF);
}

/* top-right status pills: sticky modifiers and the web server */
static void draw_badge(void)
{
    static const char *const names[3] = { "SHIFT", "CTRL", "ALT" };
    char label[16];
    int st = input_sticky(), x = fb_w;
    for (int m = 0; m < 4; m++) {
        uint16_t bg;
        if (m == 3) {
            if (!http_running()) continue;
            snprintf(label, sizeof label, "WEB");
            bg = rgb565(30, 170, 80);
        } else {
            int on = st >> m & 1, lock = st >> (m + 4) & 1;
            if (!on && !lock) continue;
            snprintf(label, sizeof label, lock ? "%s LOCK" : "%s", names[m]);
            bg = lock ? rgb565(235, 120, 20) : rgb565(220, 190, 40);
        }
        int w = (int)strlen(label) * UI->w + 6;
        x -= w;
        fb_fill(x, 0, w, UI->h + 2, bg);
        fb_text(UI, x + 3, 1, label, 0, bg);
        x -= 2;
    }
}

static void render(void)
{
    const uint16_t deffg = rgb565(214, 214, 214), defbg = 0;
    static int last_view = -1, last_sb = -1, last_scroll = -1;
    int scrolling = mode == MODE_SCROLL || T.view;
    /* the scroll indicator moves: repaint everything under it */
    if (T.view != last_view || (mode == MODE_SCROLL) != last_scroll || (scrolling && T.sb_len != last_sb)) {
        memset(cache, 0xFF, sizeof cache);
        full = 1;
        last_view = T.view; last_sb = T.sb_len; last_scroll = mode == MODE_SCROLL;
    }
    if (full) {     /* overlays may have left pixels outside the cell grid */
        int gw = T.cols * F->w, gh = T.rows * F->h;
        fb_fill(0, 0, fb_w, oy, 0);
        fb_fill(0, oy + gh, fb_w, fb_h - oy - gh, 0);
        fb_fill(0, oy, ox, gh, 0);
        fb_fill(ox + gw, oy, fb_w - ox - gw, gh, 0);
        full = 0;
    }
    for (int y = 0; y < T.rows; y++) {
        const struct cell *row = term_row(&T, y);
        int ay = y - T.view;
        for (int x = 0; x < T.cols; x++) {
            struct cell c = row[x];
            /* a double-width character is drawn as one unit covering x and x+1 */
            int wide = (c.attr & A_WIDE) && x + 1 < T.cols && (row[x + 1].attr & A_WCONT);
            int fl = 0;
            for (int i = x; i <= x + wide; i++) {
                if (mode == MODE_SELECT) {
                    if (in_sel(i, ay)) fl |= 1;
                    if (i == sel_x && ay == sel_y) fl |= 2;
                } else if (T.cursor_on && !T.view && i == T.cx && y == T.cy) fl |= 2;
            }
            if (!wide && (c.attr & (A_WIDE | A_WCONT))) c.ch = ' ';    /* orphaned half */
            uint64_t key = c.ch | (uint64_t)c.fg << 16 | (uint64_t)c.bg << 24 |
                           (uint64_t)c.attr << 32 | (uint64_t)fl << 40 | (uint64_t)wide << 48;
            if (cache[y][x] == key && (!wide || cache[y][x + 1] == ~key)) { x += wide; continue; }
            cache[y][x] = key;
            if (wide) cache[y][x + 1] = ~key;
            uint16_t fg = c.attr & A_DEFFG ? deffg : zt_pal[c.fg];
            uint16_t bg = c.attr & A_DEFBG ? defbg : zt_pal[c.bg];
            if (c.attr & A_BOLD) {
                if (c.attr & A_DEFFG) fg = 0xFFFF;
                else if (c.fg < 8) fg = zt_pal[c.fg + 8];
            }
            if (c.attr & A_DIM) fg = dim(fg, bg);
            if (c.attr & A_REV) { uint16_t t = fg; fg = bg; bg = t; }
            if (fl & 1) { bg = rgb565(38, 79, 160); fg = 0xFFFF; }
            if (fl & 2) { bg = mode == MODE_SELECT ? rgb565(255, 190, 50) : rgb565(200, 200, 200); fg = 0; }
            int px = ox + x * F->w, py = oy + y * F->h;
            fb_glyph(F, px, py, wide || !zt_wide(c.ch) ? c.ch : ' ', fg, bg);
            if (c.attr & A_UNDER) fb_fill(px, py + F->h - 1, F->w * (1 + wide), 1, fg);
            x += wide;
        }
    }
    if (scrolling) {
        char label[32];
        uint16_t bg = rgb565(150, 80, 200);
        if (T.altscreen) snprintf(label, sizeof label, "SCROLL");
        else snprintf(label, sizeof label, "SCROLL %d/%d", T.view, T.sb_len);
        int w = (int)strlen(label) * UI->w + 6;
        fb_fill(0, 0, w, UI->h + 2, bg);
        fb_text(UI, 3, 1, label, 0xFFFF, bg);
        if (!T.altscreen && T.sb_len > 0) {     /* scrollbar on the right edge */
            int total = T.sb_len + T.rows, bh = fb_h * T.rows / total;
            if (bh < 6) bh = 6;
            int by = (fb_h - bh) * (T.sb_len - T.view) / T.sb_len;
            fb_fill(fb_w - 3, 0, 3, fb_h, rgb565(50, 50, 60));
            fb_fill(fb_w - 3, by, 3, bh, rgb565(190, 140, 240));
        }
    }
    if (toast_until) {
        int w = text_cells(toast_msg) * UI->w + 8;
        int x = fb_w - w, y = fb_h - UI->h - 2;
        fb_fill(x, y, w, UI->h + 2, rgb565(47, 111, 235));
        fb_text(UI, x + 4, y + 1, toast_msg, 0xFFFF, rgb565(47, 111, 235));
    }
    draw_badge();
    need = 0;
}

static void draw_menu(void)
{
    const uint16_t bg = rgb565(20, 26, 36), hi = rgb565(120, 180, 255);
    int n = 0;
    while (menu_txt[lang][n]) n++;
    int h = n * (UI->h + 2) + 10, y = (fb_h - h) / 2;
    fb_fill(4, y, fb_w - 8, h, bg);
    fb_fill(4, y, fb_w - 8, 1, hi);
    fb_fill(4, y + h - 1, fb_w - 8, 1, hi);
    for (int i = 0; i < n; i++)
        fb_text(UI, 10, y + 5 + i * (UI->h + 2), menu_txt[lang][i], i == 0 ? hi : 0xFFFF, bg);
}

static void draw_qr(void)
{
    const uint16_t bg = rgb565(20, 26, 36);
    char url[96], line[32];
    uint8_t *m = NULL;
    int tx = fb_h + 6, y = 6, cpl = (fb_w - tx) / UI->w;
    fb_fill(0, 0, fb_w, fb_h, bg);
    if (cpl > 30) cpl = 30;
    if (!http_url(url, sizeof url)) {
        fb_text(UI, 10, 10, TR(S_NONET), 0xFFFF, bg);
        return;
    }
    int n = qr_encode(url, &m);
    if (n) {
        int sc = fb_h / (n + 4), o = (fb_h - n * sc) / 2;
        fb_fill(0, 0, fb_h, fb_h, 0xFFFF);
        for (int j = 0; j < n; j++)
            for (int i = 0; i < n; i++)
                if (m[j * n + i]) fb_fill(o + i * sc, o + j * sc, sc, sc, 0);
        free(m);
    } else {
        fb_text(UI, 6, 6, TR(S_NOQR), 0xFFFF, bg);
    }
    fb_text(UI, tx, y, "Web clipboard", rgb565(120, 180, 255), bg);
    y += UI->h + 6;
    for (int i = 0, len = strlen(url); i < len; i += cpl, y += UI->h) {
        snprintf(line, sizeof line, "%.*s", cpl, url + i);
        fb_text(UI, tx, y, line, 0xFFFF, bg);
    }
    static const char *const hint[NLANG][5] = {
        { "Scan with a phone on", "the same Wi-Fi.", "", "Esc: close (stays on)", "X: stop web server" },
        { "Quét bằng điện thoại", "cùng mạng Wi-Fi.", "", "Esc: đóng (vẫn chạy)", "X: tắt web server" },
        { "用同一 Wi-Fi 下的手机", "扫描二维码。", "", "Esc: 关闭 (保持运行)", "X: 停止网页服务" },
        { "同じ Wi-Fi のスマホで", "スキャンしてください。", "", "Esc: 閉じる (動作継続)", "X: Web サーバー停止" },
        { "같은 Wi-Fi의 휴대폰으로", "스캔하세요.", "", "Esc: 닫기 (계속 실행)", "X: 웹 서버 중지" } };
    y = fb_h - 5 * UI->h - 4;
    for (int i = 0; i < 5; i++, y += UI->h)
        fb_text(UI, tx, y, hint[lang][i], rgb565(170, 180, 195), bg);
}

static void set_mode(int m)
{
    mode = m;
    if (m == MODE_MENU) draw_menu();
    else if (m == MODE_QR) draw_qr();
    else { if (m == MODE_TERM) fb_fill(0, 0, fb_w, fb_h, 0); invalidate(); }
}

/* ---- actions ---- */
static void do_paste(void)
{
    int len;
    char *d = clip_get(0, &len);
    if (d && len) paste(d, len);
    else toast(TR(S_EMPTY), 1200);
    free(d);
}

static void do_qr(void)
{
    if (!http_running() && http_start(cfg_port) < 0) { toast(TR(S_WEBFAIL), 1500); return; }
    set_mode(MODE_QR);
}

static void sel_start(void)
{
    sel_x = T.cx; sel_y = T.cy - 0; marking = 0;
    if (T.view) { sel_y = T.rows - 1 - T.view; sel_x = 0; }
    set_mode(MODE_SELECT);
    toast(TR(S_SELECT), 2500);
}

static void sel_copy(void)
{
    int y0 = anc_y, x0 = anc_x, y1 = sel_y, x1 = sel_x, n = 0;
    if (!marking) { y0 = y1 = sel_y; }
    if (y0 > y1 || (y0 == y1 && x0 > x1)) { y0 = sel_y; x0 = sel_x; y1 = anc_y; x1 = anc_x; }
    char *b = malloc((size_t)(y1 - y0 + 1) * (T.cols * 3 + 1) + 1);
    if (!b) return;
    int chars = 0;
    for (int y = y0; y <= y1; y++) {
        const struct cell *row = term_row(&T, y + T.view);
        int a = (marking == 1 && y == y0) ? x0 : 0;
        int e = (marking == 1 && y == y1) ? x1 : T.cols - 1;
        while (e >= a && row[e].ch <= ' ') e--;
        for (int x = a; x <= e; x++) {
            unsigned c = row[x].ch < ' ' ? ' ' : row[x].ch;
            if (row[x].attr & A_WCONT) continue;
            chars++;
            if (c < 0x80) b[n++] = c;
            else if (c < 0x800) { b[n++] = 0xC0 | c >> 6; b[n++] = 0x80 | (c & 0x3F); }
            else { b[n++] = 0xE0 | c >> 12; b[n++] = 0x80 | (c >> 6 & 0x3F); b[n++] = 0x80 | (c & 0x3F); }
        }
        if (y < y1) { b[n++] = '\n'; chars++; }
    }
    char m[80];
    if (n > 0 && clip_add(b, n) == 0) snprintf(m, sizeof m, TR(S_COPIED), chars);
    else snprintf(m, sizeof m, "%s", TR(S_EMPTY));
    free(b);
    T.view = 0;
    set_mode(MODE_TERM);
    toast(m, 1400);
}

static int is_word(int x, int y) { return term_row(&T, y + T.view)[x].ch > ' '; }

static void sel_key(struct keyev k)
{
    int c = k.key, page = T.rows - 1;
    int lo = T.altscreen ? 0 : -T.sb_len;
    if (c < 128 && c >= 'A' && c <= 'Z' && c != 'V' && c != 'G') c += 32;
    switch (c) {
    case K_LEFT: case 'h': case 'z': sel_x--; break;
    case K_RIGHT: case 'l': case 'c': sel_x++; break;
    case K_UP: case 'k': case 'f': sel_y--; break;
    case K_DOWN: case 'j': case 'x': sel_y++; break;
    case K_PGUP: sel_y -= page; break;
    case K_PGDN: sel_y += page; break;
    case K_HOME: case '0': sel_x = 0; break;
    case K_END: case '$': sel_x = T.cols - 1; break;
    case 'g': sel_y = lo; sel_x = 0; break;
    case 'G': sel_y = T.rows - 1; break;
    case 'w':
        while (sel_x < T.cols - 1 && is_word(sel_x, sel_y)) sel_x++;
        while (sel_x < T.cols - 1 && !is_word(sel_x, sel_y)) sel_x++;
        break;
    case 'b':
        while (sel_x > 0 && !is_word(sel_x - 1, sel_y)) sel_x--;
        while (sel_x > 0 && is_word(sel_x - 1, sel_y)) sel_x--;
        break;
    case 'v': case ' ': marking = marking == 1 ? 0 : 1; anc_x = sel_x; anc_y = sel_y; break;
    case 'V': marking = marking == 2 ? 0 : 2; anc_x = sel_x; anc_y = sel_y; break;
    case '\r': case 'y': sel_copy(); return;
    case 27: case 'q': T.view = 0; set_mode(MODE_TERM); return;
    default: return;
    }
    if (sel_x < 0) sel_x = 0;
    if (sel_x >= T.cols) sel_x = T.cols - 1;
    if (sel_y < lo) sel_y = lo;
    if (sel_y >= T.rows) sel_y = T.rows - 1;
    if (sel_y + T.view < 0) T.view = -sel_y;
    if (sel_y + T.view >= T.rows) T.view = T.rows - 1 - sel_y;
    need = 1;
}

static void run(const char *a0, const char *a1, const char *a2, const char *a3)
{
    pid_t p = fork();
    if (p == 0) {
        int nul = open("/dev/null", O_RDWR);
        if (nul >= 0) { dup2(nul, 0); dup2(nul, 1); dup2(nul, 2); }
        execlp(a0, a0, a1, a2, a3, (char *)NULL);
        _exit(127);
    }
}

static void brightness(int dir)
{
    char b[32];
    int max = 0, cur = 0;
    FILE *f = fopen("/sys/class/backlight/backlight/max_brightness", "r");
    if (!f) return;
    if (fscanf(f, "%d", &max) != 1) max = 0;
    fclose(f);
    f = fopen("/sys/class/backlight/backlight/brightness", "r");
    if (!f || max <= 0) { if (f) fclose(f); return; }
    if (fscanf(f, "%d", &cur) != 1) cur = max;
    fclose(f);
    int pct = (cur * 100 + max / 2) / max / 10 * 10 + dir * 10;
    if (pct < 10) pct = 10;
    if (pct > 100) pct = 100;
    f = fopen("/sys/class/backlight/backlight/brightness", "w");
    if (!f) return;
    fprintf(f, "%d\n", max * pct / 100);
    fclose(f);
    snprintf(b, sizeof b, TR(S_BRIGHT), pct);
    toast(b, 900);
}

static int system_key(int k)
{
    switch (k) {
    case K_BRUP: brightness(1); return 1;
    case K_BRDN: brightness(-1); return 1;
    case K_VOLUP: run("wpctl", "set-volume", "@DEFAULT_AUDIO_SINK@", "10%+"); return 1;
    case K_VOLDN: run("wpctl", "set-volume", "@DEFAULT_AUDIO_SINK@", "10%-"); return 1;
    case K_MUTE: run("wpctl", "set-mute", "@DEFAULT_AUDIO_SINK@", "toggle"); return 1;
    case K_SHOT: return 1;
    }
    return 0;
}

static void scroll_start(void);

/* returns 1 when the key was an application shortcut */
static int shortcut(int c)
{
    switch (c) {
    case 'q': do_qr(); return 1;
    case 's': sel_start(); return 1;
    case 'u': scroll_start(); return 1;
    case 'v': if (mode != MODE_TERM) set_mode(MODE_TERM); do_paste(); return 1;
    case '1': case '-': if (mode != MODE_TERM) set_mode(MODE_TERM); apply_font(fi - 1, 1); return 1;
    case '2': case '=': case '+': if (mode != MODE_TERM) set_mode(MODE_TERM); apply_font(fi + 1, 1); return 1;
    }
    return 0;
}

static void send_key(struct keyev k)
{
    char b[16];
    int n = 0, c = k.key, m = 1 + (k.mods & M_SHIFT ? 1 : 0) + (k.mods & M_ALT ? 2 : 0) + (k.mods & M_CTRL ? 4 : 0);
    if (c < 0x10000) {
        if (c == '\t' && (k.mods & M_SHIFT)) { pty_write("\033[Z", 3); return; }
        if (k.mods & M_CTRL) {
            if (c >= 'a' && c <= 'z') c -= 96;
            else if (c >= '@' && c <= '_') c -= 64;
            else if (c == ' ' || c == '2') c = 0;
            else if (c >= '3' && c <= '7') c = c - '3' + 27;
            else if (c == '?' || c == '8') c = 127;
        }
        if (k.mods & M_ALT) b[n++] = 27;
        if (c < 0x80) b[n++] = c;
        else if (c < 0x800) { b[n++] = 0xC0 | c >> 6; b[n++] = 0x80 | (c & 0x3F); }
        else { b[n++] = 0xE0 | c >> 12; b[n++] = 0x80 | (c >> 6 & 0x3F); b[n++] = 0x80 | (c & 0x3F); }
        pty_write(b, n);
        return;
    }
    char f = 0; int tilde = 0;
    switch (c) {
    case K_UP: f = 'A'; break;    case K_DOWN: f = 'B'; break;
    case K_RIGHT: f = 'C'; break; case K_LEFT: f = 'D'; break;
    case K_HOME: f = 'H'; break;  case K_END: f = 'F'; break;
    case K_INS: tilde = 2; break; case K_DEL: tilde = 3; break;
    case K_PGUP: tilde = 5; break; case K_PGDN: tilde = 6; break;
    default:
        if (c >= K_F1 && c <= K_F1 + 3) f = 'P' + (c - K_F1);
        else if (c >= K_F1 + 4 && c <= K_F12) {
            static const uint8_t fn[] = { 15, 17, 18, 19, 20, 21, 23, 24 };
            tilde = fn[c - K_F1 - 4];
        } else return;
    }
    if (tilde) n = m > 1 ? snprintf(b, sizeof b, "\033[%d;%d~", tilde, m) : snprintf(b, sizeof b, "\033[%d~", tilde);
    else if (m > 1) n = snprintf(b, sizeof b, "\033[1;%d%c", m, f);
    else if (f >= 'P' && f <= 'S') n = snprintf(b, sizeof b, "\033O%c", f);
    else n = snprintf(b, sizeof b, "\033%c%c", T.appcursor ? 'O' : '[', f);
    pty_write(b, n);
}

/* Scroll by d lines (positive = back in history). Full-screen apps have no
 * scrollback, so they get mouse-wheel reports, or arrow keys if they don't
 * track the mouse (like xterm's alternate-scroll mode). */
static void scroll_by(int d)
{
    if (!T.altscreen) { term_scroll_view(&T, d); need = 1; return; }
    int up = d > 0, n = up ? d : -d;
    if (T.mouse) {
        char b[32];
        int x = T.cols / 2 + 1, y = T.rows / 2 + 1, l;
        n = (n + 2) / 3;    /* one notch scrolls about three lines */
        for (int i = 0; i < n; i++) {
            if (T.mouse_sgr) l = snprintf(b, sizeof b, "\033[<%d;%d;%dM", up ? 64 : 65, x, y);
            else l = snprintf(b, sizeof b, "\033[M%c%c%c", 32 + (up ? 64 : 65), 32 + x, 32 + y);
            pty_write(b, l);
        }
    } else {
        for (int i = 0; i < n; i++) send_key((struct keyev){ up ? K_UP : K_DOWN, 0 });
    }
}

static void scroll_start(void)
{
    set_mode(MODE_SCROLL);
    scroll_by(T.rows - 1);
    toast(TR(S_SCROLL), 2500);
}

static void on_key(struct keyev k);

static void scroll_key(struct keyev k)
{
    int page = T.rows - 1;
    switch (k.key) {
    case K_UP: case 'f': case 'k': scroll_by(1); break;
    case K_DOWN: case 'x': case 'j': scroll_by(-1); break;
    case K_PGUP: case K_LEFT: case 'z': case 'b': case 'u': scroll_by(page); break;
    case K_PGDN: case K_RIGHT: case 'c': case ' ': case 'd': scroll_by(-page); break;
    case K_HOME: case 'g': if (!T.altscreen) scroll_by(T.sb_len); break;
    case K_END: case 'G': if (!T.altscreen) scroll_by(-T.view); break;
    case 27: case 'q': case '\r': T.view = 0; set_mode(MODE_TERM); break;
    default:    /* anything else leaves scroll mode and is typed normally */
        T.view = 0;
        set_mode(MODE_TERM);
        on_key(k);
    }
}

static void on_key(struct keyev k)
{
    int c = k.key, lower = (c >= 'A' && c <= 'Z') ? c + 32 : c;
    if (system_key(c)) return;
    if (mode == MODE_SELECT) { sel_key(k); return; }
    if (mode == MODE_SCROLL) { scroll_key(k); return; }
    if (mode == MODE_QR) {
        if (lower == 'x') { http_stop(); set_mode(MODE_TERM); toast(TR(S_WEBOFF), 1200); }
        else set_mode(MODE_TERM);
        return;
    }
    if (mode == MODE_MENU) {
        if (lower == 'x') { quit = 1; return; }
        if (lower == 'l') { lang = (lang + 1) % NLANG; cfg_save(); fb_fill(0, 0, fb_w, fb_h, 0); invalidate(); render(); draw_menu(); return; }
        if (!shortcut(lower)) set_mode(MODE_TERM);
        return;
    }
    if (c == K_HELP) { set_mode(MODE_MENU); return; }
    if ((k.mods & M_ALT) && !(k.mods & M_CTRL) && shortcut(lower)) return;
    if ((k.mods & M_CTRL) && (k.mods & M_SHIFT) && (lower == 'c' || lower == 'v')) {
        shortcut(lower == 'c' ? 's' : 'v');
        return;
    }
    /* scrollback: Shift+PgUp/PgDn always, plain PgUp/PgDn outside full-screen apps */
    if ((c == K_PGUP || c == K_PGDN) && ((k.mods & M_SHIFT) || !T.altscreen) && !(k.mods & (M_CTRL | M_ALT))) {
        scroll_by(c == K_PGUP ? T.rows - 1 : -(T.rows - 1));
        return;
    }
    if ((c == K_UP || c == K_DOWN) && (k.mods == M_SHIFT || k.mods == M_ALT)) {
        scroll_by(c == K_UP ? 1 : -1);
        return;
    }
    if (T.view) { T.view = 0; need = 1; }
    send_key(k);
}

/* ---- process ---- */
static void on_signal(int s)
{
    if (s == SIGCHLD) {
        int st;
        pid_t p;
        while ((p = waitpid(-1, &st, WNOHANG)) > 0) if (p == child) quit = 1;
    } else quit = 1;
}

static void reply_cb(const char *s, int n) { pty_write(s, n); }
static void clip_cb(const char *s, int n) { clip_add(s, n); }

static void spawn(char **cmd)
{
    struct winsize ws = { .ws_row = T.rows, .ws_col = T.cols, .ws_xpixel = fb_w, .ws_ypixel = fb_h };
    child = forkpty(&master, NULL, NULL, &ws);
    if (child < 0) { perror("forkpty"); exit(1); }
    if (child == 0) {
        struct passwd *pw = getpwuid(getuid());
        const char *sh = getenv("SHELL"), *home = getenv("HOME");
        char a0[64];
        if (!sh || !*sh) sh = pw && pw->pw_shell && *pw->pw_shell ? pw->pw_shell : "/bin/sh";
        if (!home && pw) setenv("HOME", home = pw->pw_dir, 1);
        setenv("SHELL", sh, 1);
        setenv("TERM", "xterm-256color", 1);
        setenv("ZEROTERM", VERSION, 1);
        unsetenv("COLUMNS"); unsetenv("LINES");
        signal(SIGPIPE, SIG_DFL);
        if (cmd) { execvp(cmd[0], cmd); perror(cmd[0]); _exit(127); }
        if (home && chdir(home) < 0) {}
        const char *base = strrchr(sh, '/');
        snprintf(a0, sizeof a0, "-%s", base ? base + 1 : sh);    /* login shell */
        execl(sh, a0, (char *)NULL);
        perror(sh);
        _exit(127);
    }
    fcntl(master, F_SETFL, fcntl(master, F_GETFL) | O_NONBLOCK);
    fcntl(master, F_SETFD, FD_CLOEXEC);
}

static int cli_copy(void)
{
    char *b = malloc(CLIP_MAX);
    int n = 0, r;
    while (b && n < CLIP_MAX && (r = read(0, b + n, CLIP_MAX - n)) > 0) n += r;
    return b && n > 0 && clip_add(b, n) == 0 ? 0 : 1;
}

static int cli_paste(void)
{
    int len, w = 0, r;
    char *d = clip_get(0, &len);
    while (d && w < len && (r = write(1, d + w, len - w)) > 0) w += r;
    return d ? 0 : 1;
}

int main(int argc, char **argv)
{
    const char *me = strrchr(argv[0], '/');
    me = me ? me + 1 : argv[0];
    char **cmd = NULL;
    if (!strcmp(me, "ztcopy") || (argc > 1 && !strcmp(argv[1], "--copy"))) return cli_copy();
    if (!strcmp(me, "ztpaste") || (argc > 1 && !strcmp(argv[1], "--paste"))) return cli_paste();
    if (argc > 1 && !strcmp(argv[1], "-e") && argc > 2) cmd = argv + 2;
    else if (argc > 1) {
        printf("zeroterm " VERSION " - terminal for the M5 CardputerZero\n"
               "  zeroterm [-e command args...]   run on the framebuffer\n"
               "  zeroterm --copy | ztcopy        stdin -> clipboard\n"
               "  zeroterm --paste | ztpaste      clipboard -> stdout\n");
        return strcmp(argv[1], "--help") && strcmp(argv[1], "-h");
    }

    const char *fbdev = getenv("ZEROTERM_FB");
    if (!fbdev) fbdev = getenv("APPLAUNCH_LINUX_FBDEV_DEVICE");
    if (!fbdev) fbdev = getenv("LV_LINUX_FBDEV_DEVICE");
    if (!fbdev || !*fbdev) fbdev = "/dev/fb0";
    if (fb_open(fbdev) < 0) return 1;
    fb_pal_init();

    for (int i = 0; i < zt_nfonts; i++) if (!strcmp(zt_fonts[i].name, "6x12")) fi = i;
    UI = &zt_fonts[fi];
    cfg_load();

    struct sigaction sa = { .sa_handler = on_signal };
    sigaction(SIGCHLD, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGHUP, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);

    term_init(&T, 1, 1);
    T.reply = reply_cb;
    T.setclip = clip_cb;
    apply_font(fi, 0);
    spawn(cmd);
    input_init(getenv("ZEROTERM_INPUT"));

    long last_render = 0;
    while (!quit) {
        struct pollfd p[32];
        int ifd[8], hfd[12], ni, nh, n = 0;
        short hev[12];
        long now = now_ms();

        p[n].fd = master;
        p[n].events = (mode == MODE_SELECT ? 0 : POLLIN) | (wlen ? POLLOUT : 0);
        n++;
        ni = input_fds(ifd, 8);
        for (int i = 0; i < ni; i++) { p[n].fd = ifd[i]; p[n].events = POLLIN; n++; }
        if (http_running() && now - http_last_ms > HTTP_IDLE_MS) { http_stop(); invalidate(); }
        nh = http_fds(hfd, hev, 12);
        for (int i = 0; i < nh; i++) { p[n].fd = hfd[i]; p[n].events = hev[i]; n++; }

        int to = http_running() ? 5000 : -1, r;
#define SOONER(v) do { long v_ = (v); if (v_ < 0) v_ = 0; if (to < 0 || v_ < to) to = (int)v_; } while (0)
        if (need && mode != MODE_MENU && mode != MODE_QR) SOONER(last_render + FRAME_MS - now);
        if (toast_until) SOONER(toast_until - now);
        if ((r = input_repeat_due()) >= 0) SOONER(r);

        if (poll(p, n, to) < 0 && errno != EINTR) break;
        if (quit) break;

        if (p[0].revents & POLLOUT) pty_flush();
        if (p[0].revents & POLLIN) {
            char buf[4096];
            for (int i = 0; i < 8; i++) {
                ssize_t k = read(master, buf, sizeof buf);
                if (k > 0) { term_write(&T, buf, k); need = 1; }
                else { if (k == 0 || (errno != EAGAIN && errno != EINTR)) quit = 1; break; }
            }
        } else if (p[0].revents & (POLLHUP | POLLERR)) quit = 1;

        struct keyev ev[32];
        for (int i = 0; i < ni; i++) {
            if (!(p[1 + i].revents & (POLLIN | POLLHUP | POLLERR))) continue;
            int k = input_read(ifd[i], ev, 32);
            for (int j = 0; j < k && !quit; j++) on_key(ev[j]);
        }
        if (input_repeat(ev)) on_key(ev[0]);
        for (int i = 0; i < nh; i++)
            if (p[1 + ni + i].revents) http_handle(hfd[i], p[1 + ni + i].revents);

        now = now_ms();
        if (toast_until && now >= toast_until) { toast_until = 0; invalidate(); }
        int badge = input_sticky() | http_running() << 8;
        if (badge != last_badge) { last_badge = badge; invalidate(); }
        if (need && mode != MODE_MENU && mode != MODE_QR && now - last_render >= FRAME_MS) {
            render();
            last_render = now;
        }
    }
    http_stop();
    if (child > 0) kill(child, SIGHUP);
    fb_fill(0, 0, fb_w, fb_h, 0);
    return 0;
}
