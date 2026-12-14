/* zeroterm - main loop, rendering, key handling, overlays. */
#define _GNU_SOURCE
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pty.h>
#include <locale.h>
#include <pwd.h>
#include <regex.h>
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

#define VERSION "0.1.9"
#define HTTP_IDLE_MS (10 * 60 * 1000)
#define FRAME_MS 16

enum { MODE_TERM, MODE_SELECT, MODE_MENU, MODE_QR, MODE_SCROLL, MODE_LINK };

/* tabs: each one is a shell on its own pty with its own screen and scrollback */
#define MAXTAB 8
struct tab {
    struct term t;
    int fd;                 /* pty master */
    pid_t pid;
    int fi;                 /* font index: each tab keeps its own text size */
    /* zoom (asked by an app on the alternate screen, e.g. zedit): the top zt and bottom zb
       rows keep the font, the rows between use a font zn steps bigger */
    int zon, zt, zb, zn, zlaid;
    char *wq; int wlen, wcap;   /* bytes waiting to be written to the pty */
};
static struct tab *tabs[MAXTAB];
static int ntab, ctab;
static struct tab *tw;      /* tab whose output is being parsed (for replies) */
#define T (tabs[ctab]->t)

static int fi = 1, lang, cfg_port = 8080;
static int ext_ime;          /* vnimed state: 0 off, 1 Telex, 2 VNI */

static void ext_ime_load(void)
{
    char b[16] = "";
    FILE *f = fopen("/run/vnimed.state", "r");
    ext_ime = 0;
    if (!f) return;
    if (fgets(b, sizeof b, f)) ext_ime = !strncmp(b, "telex", 5) ? 1 : !strncmp(b, "vni", 3) ? 2 : 0;
    fclose(f);
}
static const struct font *F, *UI;
static int ox, oy;
/* per row of the current tab: font, left and top pixel, cells drawn */
static const struct font *rowf[MAXROWS];
static int rowx[MAXROWS], rowy[MAXROWS], rowc[MAXROWS];
static volatile sig_atomic_t quit;
static uint64_t cache[MAXROWS][MAXCOLS];
static int mode, need = 1, last_badge = -1;
static char toast_msg[80];
static long toast_until;
static int sel_x, sel_y, anc_x, anc_y, marking;    /* y is relative to the live screen */

/* ---- strings ---- */
#define NLANG 5
static const char *const lang_code[NLANG] = { "en", "vi", "zh", "ja", "ko" };
const char *zt_lang(void) { return lang_code[lang]; }

enum { S_COPIED, S_EMPTY, S_SELECT, S_NONET, S_NOQR, S_WEBOFF, S_WEBFAIL, S_BRIGHT, S_SCROLL, S_NOTFOUND, S_WRAPPED, S_NOLINK, S_LINK, S_NOBROWSER, S_TAB, S_TABMAX, S_TABFAIL, S_VNON, S_VNOFF, S_NSTR };
static const char *const str[NLANG][S_NSTR] = {
    { "Copied %d chars", "Clipboard is empty", "SELECT: v mark, Enter copy", "No network",
      "QR library missing", "Web clipboard off", "Cannot start web server", "Brightness %d%%",
      "f x line  z c page  / find  < > match  q exit",
      "Pattern not found", "Search wrapped", "No links on screen",
      "LINK: Enter open  y copy  Tab next  q exit", "zerobrowser is not installed",
      "Tab %d/%d", "At most %d tabs", "Cannot open a new tab", "Vietnamese: %s", "Vietnamese off" },
    { "Đã copy %d ký tự", "Clipboard trống", "CHỌN: v đánh dấu, Enter copy", "Không có mạng",
      "Thiếu thư viện QR", "Đã tắt web clipboard", "Không mở được web server", "Độ sáng %d%%",
      "f x dòng  z c trang  / tìm  < > kết quả  q thoát",
      "Không tìm thấy", "Đã tìm lại từ đầu", "Không có link trên màn hình",
      "LINK: Enter mở  y copy  Tab link khác  q thoát", "Chưa cài zerobrowser",
      "Tab %d/%d", "Tối đa %d tab", "Không mở được tab mới", "Gõ tiếng Việt: %s", "Tắt gõ tiếng Việt" },
    { "已复制 %d 个字符", "剪贴板为空", "选择: v 标记, Enter 复制", "无网络",
      "缺少 QR 库", "网页剪贴板已关闭", "无法启动网页服务", "亮度 %d%%",
      "f x 行  z c 页  / 搜索  < > 结果  q 退出",
      "未找到", "已从另一端继续搜索", "屏幕上没有链接",
      "链接: Enter 打开  y 复制  Tab 下一个  q 退出", "未安装 zerobrowser",
      "标签页 %d/%d", "最多 %d 个标签页", "无法打开新标签页", "越南语输入: %s", "越南语输入已关闭" },
    { "%d 文字コピーしました", "クリップボードは空です", "選択: v マーク, Enter コピー", "ネットワークなし",
      "QR ライブラリなし", "Web クリップボード停止", "Web サーバー起動失敗", "明るさ %d%%",
      "f x 行  z c ページ  / 検索  < > 結果  q 終了",
      "見つかりません", "反対側から再検索しました", "画面にリンクがありません",
      "リンク: Enter 開く  y コピー  Tab 次  q 終了", "zerobrowser が未インストール",
      "タブ %d/%d", "タブは最大 %d 個", "新しいタブを開けません", "ベトナム語入力: %s", "ベトナム語入力オフ" },
    { "%d자 복사됨", "클립보드가 비어 있음", "선택: v 표시, Enter 복사", "네트워크 없음",
      "QR 라이브러리 없음", "웹 클립보드 꺼짐", "웹 서버 시작 실패", "밝기 %d%%",
      "f x 줄  z c 페이지  / 검색  < > 결과  q 종료",
      "찾을 수 없음", "반대쪽부터 다시 검색함", "화면에 링크 없음",
      "링크: Enter 열기  y 복사  Tab 다음  q 종료", "zerobrowser 미설치",
      "탭 %d/%d", "탭은 최대 %d개", "새 탭을 열 수 없음", "베트남어 입력: %s", "베트남어 입력 끔" },
};
#define TR(i) str[lang][i]

static const char *const menu_txt[NLANG][12] = {
    { "zeroterm " VERSION "  [English]",
      "Alt+Q  QR / web clipboard   Alt+O  Open a link",
      "Alt+S  Select & copy   Alt+V  Paste",
      "Alt+T  New tab   Alt+N/P  Next/prev tab",
      "Alt+1  Smaller text      Alt+2  Bigger text",
      "Fn+L/M  Page up/down   Alt+Fn+F/X  Line",
      "Alt+U  Scroll   Alt+F  Search (/ ? < >)",
      "Alt+Z  Vietnamese on/off  Alt+K  Telex/VNI",
      "Tap Ctrl/Alt/Shift = applies to next key",
      "Here: Q S U F O V T 1 2 Z K · L language · X quit",
      "Tabs: arrows pick · Enter open · W close", NULL },
    { "zeroterm " VERSION "  [Tiếng Việt]",
      "Alt+Q  QR / web clipboard   Alt+O  Mở link",
      "Alt+S  Chọn & copy   Alt+V  Dán",
      "Alt+T  Tab mới   Alt+N/P  Tab sau/trước",
      "Alt+1  Chữ nhỏ hơn       Alt+2  Chữ to hơn",
      "Fn+L/M  Cuộn trang   Alt+Fn+F/X  Từng dòng",
      "Alt+U  Cuộn   Alt+F  Tìm kiếm (/ ? < >)",
      "Alt+Z  Bật/tắt tiếng Việt  Alt+K  Telex/VNI",
      "Chạm Ctrl/Alt/Shift = áp cho phím kế tiếp",
      "Tại đây: Q S U F O V T 1 2 Z K · L ngôn ngữ · X thoát",
      "Tab: mũi tên chọn · Enter mở · W đóng", NULL },
    { "zeroterm " VERSION "  [中文]",
      "Alt+Q  二维码 / 网页剪贴板   Alt+O  打开链接",
      "Alt+S  选择并复制   Alt+V  粘贴",
      "Alt+T  新标签页   Alt+N/P  下一个/上一个",
      "Alt+1  缩小字体    Alt+2  放大字体",
      "Fn+L/M  翻页   Alt+Fn+F/X  逐行",
      "Alt+U  滚动   Alt+F  搜索 (/ ? < >)",
      "Alt+Z  越南语输入开关   Alt+K  Telex/VNI",
      "单击 Ctrl/Alt/Shift = 作用于下一个键",
      "此处: Q S U F O V T 1 2 Z K · L 语言 · X 退出",
      "标签页: 方向键选择 · Enter 打开 · W 关闭", NULL },
    { "zeroterm " VERSION "  [日本語]",
      "Alt+Q  QR / Web クリップボード  Alt+O  リンク",
      "Alt+S  選択してコピー   Alt+V  貼り付け",
      "Alt+T  新しいタブ   Alt+N/P  次/前のタブ",
      "Alt+1  文字を小さく  Alt+2  文字を大きく",
      "Fn+L/M  ページ   Alt+Fn+F/X  1 行",
      "Alt+U  スクロール   Alt+F  検索 (/ ? < >)",
      "Alt+Z  ベトナム語入力   Alt+K  Telex/VNI",
      "Ctrl/Alt/Shift を単押し = 次のキーに適用",
      "ここで: Q S U F O V T 1 2 Z K · L 言語 · X 終了",
      "タブ: 矢印で選択 · Enter 開く · W 閉じる", NULL },
    { "zeroterm " VERSION "  [한국어]",
      "Alt+Q  QR / 웹 클립보드   Alt+O  링크 열기",
      "Alt+S  선택 및 복사   Alt+V  붙여넣기",
      "Alt+T  새 탭   Alt+N/P  다음/이전 탭",
      "Alt+1  글자 작게    Alt+2  글자 크게",
      "Fn+L/M  페이지   Alt+Fn+F/X  한 줄",
      "Alt+U  스크롤   Alt+F  검색 (/ ? < >)",
      "Alt+Z  베트남어 입력 켜기/끄기  Alt+K  Telex/VNI",
      "Ctrl/Alt/Shift 한 번 누름 = 다음 키에 적용",
      "여기서: Q S U F O V T 1 2 Z K · L 언어 · X 종료",
      "탭: 화살표 선택 · Enter 열기 · W 닫기", NULL },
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
static void pty_flush(struct tab *b)
{
    while (b->wlen > 0) {
        ssize_t w = write(b->fd, b->wq, b->wlen);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) break;
        memmove(b->wq, b->wq + w, b->wlen - w);
        b->wlen -= w;
    }
}

static void tab_write(struct tab *b, const char *s, int n)
{
    if (n <= 0 || b->wlen + n > 4 * CLIP_MAX) return;
    if (b->wlen + n > b->wcap) {
        char *np = realloc(b->wq, (b->wlen + n) * 2);
        if (!np) return;
        b->wq = np; b->wcap = (b->wlen + n) * 2;
    }
    memcpy(b->wq + b->wlen, s, n);
    b->wlen += n;
    pty_flush(b);
}

/* Keys held back so that erases (DEL) and control keys reach the app in their
 * own read, apart from the letters around them: Claude Code drops the text of
 * an input chunk that contains DEL, so an IME edit "DEL DEL ồi" would lose the
 * new letters. A timer is not enough when the app lags, so a segment that has
 * to stand alone (or follows one that does) is only written once the app has
 * read everything before it: the slave side of the pty has no unread input. */
#define HQ_GAP 8            /* ms between separated writes */
#define HQ_WAIT 600         /* give up waiting for a reader that does not read */
#define HQ_SEG 256
static struct {
    struct tab *tab;
    char b[4096]; int len;
    struct { int n, sep; } seg[HQ_SEG]; int nseg;
    int last_sep;           /* the last write had to stand alone */
    long last, since;       /* time of the last write; when waiting began */
} hq;

/* bytes written to the pty that the program has not read yet */
static int pty_unread(struct tab *b)
{
    char name[64];
    int n = 0;
    if (ptsname_r(b->fd, name, sizeof name)) return 0;
    int fd = open(name, O_RDONLY | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return 0;
    if (ioctl(fd, FIONREAD, &n) < 0) n = 0;
    close(fd);
    return n;
}

static int hq_ready(int sep)
{
    long now = now_ms();
    if (!sep && !hq.last_sep) return 1;
    if (now - hq.last < HQ_GAP) return 0;
    if (!pty_unread(hq.tab)) return 1;
    if (!hq.since) hq.since = now;
    return now - hq.since >= HQ_WAIT;
}

static void hq_send(const char *s, int n, int sep)
{
    tab_write(hq.tab, s, n);
    hq.last = now_ms();
    hq.last_sep = sep;
    hq.since = 0;
}

static void hq_add(const char *s, int n, int sep)
{
    if (hq.len + n > (int)sizeof hq.b) n = sizeof hq.b - hq.len;
    if (n <= 0) return;
    if (hq.nseg && !sep && !hq.seg[hq.nseg - 1].sep) hq.seg[hq.nseg - 1].n += n;    /* plain text joins plain text */
    else if (hq.nseg < HQ_SEG) { hq.seg[hq.nseg].n = n; hq.seg[hq.nseg].sep = sep; hq.nseg++; }
    else hq.seg[hq.nseg - 1].n += n;
    memcpy(hq.b + hq.len, s, n);
    hq.len += n;
}

/* write queued segments whose turn has come (all of them when force) */
static void hq_tick(int force)
{
    while (hq.nseg && (force || hq_ready(hq.seg[0].sep))) {
        int n = hq.seg[0].n, sep = hq.seg[0].sep;
        hq_send(hq.b, n, sep);
        memmove(hq.b, hq.b + n, hq.len - n);
        hq.len -= n;
        memmove(hq.seg, hq.seg + 1, --hq.nseg * sizeof hq.seg[0]);
    }
}

/* sep: the bytes must not share a read with what was written before or after */
static void key_write(const char *s, int n, int sep)
{
    if (hq.tab != tabs[ctab]) { hq_tick(1); hq.tab = tabs[ctab]; hq.last_sep = 0; }
    if (n > 512) { hq_tick(1); hq_send(s, n, 0); return; }      /* pastes go straight out */
    if (!hq.nseg && hq_ready(sep)) { hq_send(s, n, sep); return; }
    hq_add(s, n, sep);
}

static void pty_write(const char *s, int n)
{
    int ctl = 0;
    for (int i = 0; i < n && !ctl; i++) ctl = (unsigned char)s[i] < 0x20 || s[i] == 0x7F;
    key_write(s, n, ctl);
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

/* ---- search (scroll mode) ----
 * Lines are addressed by ay: 0..rows-1 is the live screen, negative is
 * scrollback. The current match is kept as T.nlines + ay so it stays on the
 * same text while new output pushes lines into the scrollback. */
static regex_t re;
static int re_ok, prompt, s_dir = 1;           /* s_dir 1: towards older lines */
static char sq[128];
static int sqlen;
static long s_line, s_oline;                    /* current match / where typing started */
static int s_x0 = -1, s_x1, s_ox, s_oview, s_idx, s_total;

static int s_lo(void) { return T.altscreen ? 0 : -T.sb_len; }

static int s_fold;   /* pattern is plain ASCII: match accented letters by their base */

/* base letter of an accented Latin letter (tiếng việt -> tieng viet), 0 if none */
static int fold(unsigned c)
{
    static const char lat[] = "AAAAAA CEEEEIIII NOOOOO  UUUUY  aaaaaa ceeeeiiii nooooo  uuuuy yAaAaAaCcCcCcCcDdDdEeEeEeEeEeGgGgGgGgHh  IiIiIiIiI   JjKk LlLlLl    NnNnNn   OoOoOo  RrRrRrSsSsSsSsTtTt  UuUuUuUuUuUuWwYyYZzZzZz                                 Oo             Uu                            AaIiOoUuUuUuUuUu AaAa    GgKkOoOo  j   Gg  NnAa    AaAaEeEeIiIiOoOoRrRrUuUuSsTt  Hh      AaEeOoOoOoOoYy                            ";    /* U+00C0..U+024F */
    static const char ext[] = "AaBbBbBbCcDdDdDdDdDdEeEeEeEeEeFfGgHhHhHhHhHhIiIiKkKkKkLlLlLlLlMmMmMmNnNnNnNnOoOoOoOoPpPpRrRrRrRrSsSsSsSsSsTtTtTtTtUuUuUuUuUuVvVvWwWwWwWwWwXxXxYyZzZzZzhtwy      AaAaAaAaAaAaAaAaAaAaAaAaEeEeEeEeEeEeEeEeIiIiOoOoOoOoOoOoOoOoOoOoOoOoUuUuUuUuUuUuUuYyYyYyYy      ";    /* U+1E00..U+1EFF */
    char r = 0;
    if (c >= 0xC0 && c < 0x250) r = lat[c - 0xC0];
    else if (c >= 0x1E00 && c < 0x1F00) r = ext[c - 0x1E00];
    return r == ' ' ? 0 : r;
}

/* line ay as UTF-8; map[byte] = column of the cell the byte came from */
static int line_bytes(int ay, char *b, uint8_t *map)
{
    const struct cell *row = term_row(&T, ay + T.view);
    int n = 0;
    for (int x = 0; x < T.cols; x++) {
        if (row[x].attr & A_WCONT) continue;
        unsigned c = row[x].ch < ' ' ? ' ' : zt_cell_cp(row[x].ch), k = n;
        if (s_fold && c >= 0x80 && c < 0x10000 && fold(c)) c = fold(c);
        n += zt_utf8(c, b + n);
        while (k < (unsigned)n) map[k++] = x;
    }
    b[n] = 0;
    return n;
}

/* matches on line ay as inclusive cell ranges, left to right */
static int line_matches(int ay, short (*m)[2])
{
    char b[MAXCOLS * 3 + 1];
    uint8_t map[MAXCOLS * 3 + 1];
    int len = line_bytes(ay, b, map), off = 0, n = 0;
    regmatch_t r;
    while (n < MAXCOLS && off < len && regexec(&re, b + off, 1, &r, off ? REG_NOTBOL : 0) == 0) {
        int so = off + r.rm_so, eo = off + r.rm_eo;
        if (eo > so) {
            m[n][0] = map[so]; m[n][1] = map[eo - 1]; n++;
            off = eo;
        } else {    /* empty match (e.g. ^ or x*): step over one character */
            off = so + 1;
            while (off < len && (b[off] & 0xC0) == 0x80) off++;
        }
    }
    return n;
}

static void search_compile(void)
{
    char pat[sizeof sq * 6];
    int n = 0, upper = 0;
    s_fold = 1;
    for (int i = 0; i < sqlen; i++) if (sq[i] & 0x80) s_fold = 0;
    if (re_ok) regfree(&re);
    re_ok = 0;
    if (!sqlen) return;
    for (int i = 0; i < sqlen; i++) {   /* \d \D are not in POSIX ERE */
        if (sq[i] == '\\' && i + 1 < sqlen) {
            char e = sq[++i];
            if (e == 'd') { memcpy(pat + n, "[0-9]", 5); n += 5; continue; }
            if (e == 'D') { memcpy(pat + n, "[^0-9]", 6); n += 6; continue; }
            pat[n++] = '\\'; pat[n++] = e;
            continue;
        }
        if (sq[i] >= 'A' && sq[i] <= 'Z') upper = 1;
        pat[n++] = sq[i];
    }
    pat[n] = 0;
    /* smart case: an upper-case letter makes the search case-sensitive */
    re_ok = regcomp(&re, pat, REG_EXTENDED | REG_NEWLINE | (upper ? 0 : REG_ICASE)) == 0;
}

/* next match after (s_line, s_x0) in direction dir */
static int search_find(int dir)
{
    short m[MAXCOLS][2];
    int lo = s_lo(), hi = T.rows - 1, cur = (int)(s_line - T.nlines), x0 = s_x0;
    if (cur < lo) { cur = lo; x0 = -1; }
    if (cur > hi) { cur = hi; x0 = T.cols; }
    for (int ay = cur; ay >= lo && ay <= hi; ay -= dir) {
        int n = line_matches(ay, m), pick = -1;
        for (int i = 0; i < n; i++) {
            if (ay == cur && (dir > 0 ? m[i][0] >= x0 : m[i][0] <= x0)) continue;
            if (dir > 0) pick = i;          /* older: the rightmost one before */
            else if (pick < 0) pick = i;    /* newer: the leftmost one after */
        }
        if (pick >= 0) { s_line = T.nlines + ay; s_x0 = m[pick][0]; s_x1 = m[pick][1]; return 1; }
    }
    return 0;
}

static void toast(const char *msg, int ms);

static int search_go(int dir)
{
    if (!re_ok) return 0;
    if (search_find(dir)) return 1;
    s_line = T.nlines + (dir > 0 ? T.rows - 1 : s_lo());
    s_x0 = dir > 0 ? T.cols : -1;
    if (!search_find(dir)) return 0;
    if (!prompt) toast(TR(S_WRAPPED), 1000);
    return 1;
}

/* scroll the current match into view and count matches */
static void search_show(void)
{
    short m[MAXCOLS][2];
    int ay = (int)(s_line - T.nlines), y = ay + T.view;
    if (y < 0 || y >= T.rows) term_scroll_view(&T, T.rows / 3 - ay - T.view);
    s_total = s_idx = 0;
    for (int a = s_lo(); a < T.rows; a++) {
        int n = line_matches(a, m);
        for (int i = 0; i < n; i++) {
            s_total++;
            if (a == ay && m[i][0] == s_x0) s_idx = s_total;
        }
    }
    need = 1;
}

/* per-cell highlight flags of view row y: 4 = match, 8 = current match */
static void search_marks(int ay, uint8_t *mk)
{
    short m[MAXCOLS][2];
    int n = line_matches(ay, m), cur = T.nlines + ay == s_line;
    const struct cell *row = term_row(&T, ay + T.view);
    for (int i = 0; i < n; i++) {
        int e = m[i][1];
        if (e + 1 < T.cols && (row[e + 1].attr & A_WCONT)) e++;
        for (int x = m[i][0]; x <= e; x++) mk[x] = cur && m[i][0] == s_x0 ? 8 : 4;
    }
}

/* ---- links ----
 * URLs are found in the text on screen. A URL that fills a row up to the
 * right edge continues on the next row, so long links wrapped by the terminal
 * or by the program (with a little indent) come out whole. Positions are view
 * rows; the pty is not read while choosing, so they stay put. */
#define MAXLINK 32
static struct { short y0, x0, y1, x1; char *url; } lk[MAXLINK];
static int nlk, lk_cur;
static pid_t browser;
static volatile sig_atomic_t browser_done;
static volatile int browser_st;

static int urlch(unsigned c) { return c > ' ' && c < 0x7F && !strchr("<>\"`{}|\\^", c); }

static int url_at(const struct cell *r, int x)
{
    static const char *const pre[] = { "https://", "http://" };
    for (int p = 0; p < 2; p++) {
        int i = 0;
        while (pre[p][i] && x + i < T.cols && r[x + i].ch == (unsigned char)pre[p][i]) i++;
        if (!pre[p][i]) return 1;
    }
    return 0;
}

static void link_add(const char *u, int n, int y0, int x0, int y1, int x1)
{
    if (nlk >= MAXLINK || !(lk[nlk].url = strndup(u, n))) return;
    lk[nlk].y0 = y0; lk[nlk].x0 = x0; lk[nlk].y1 = y1; lk[nlk].x1 = x1;
    nlk++;
}

static void links_scan(void)
{
    static char b[MAXROWS * MAXCOLS + 1];
    static uint8_t py[MAXROWS * MAXCOLS], px[MAXROWS * MAXCOLS];
    while (nlk) free(lk[--nlk].url);
    for (int y = 0, x = 0; y < T.rows && nlk < MAXLINK;) {
        const struct cell *r = term_row(&T, y);
        if (x >= T.cols) { y++; x = 0; continue; }
        if (!url_at(r, x)) { x++; continue; }
        int n = 0, yy = y, xx = x;
        for (;;) {
            const struct cell *rr = term_row(&T, yy);
            while (xx < T.cols && urlch(rr[xx].ch)) { py[n] = yy; px[n] = xx; b[n++] = rr[xx].ch; xx++; }
            int last = T.cols - 1;
            while (last >= 0 && rr[last].ch <= ' ') last--;
            if (xx - 1 != last || last < T.cols - 3 || yy + 1 >= T.rows) break;
            const struct cell *nr = term_row(&T, yy + 1);
            int nx = 0;
            while (nx < 3 && nr[nx].ch == ' ') nx++;
            if (nx >= 3 || !urlch(nr[nx].ch) || url_at(nr, nx)) break;
            yy++; xx = nx;
        }
        for (;;) {     /* trailing punctuation belongs to the sentence */
            char e = n ? b[n - 1] : 0;
            if (e && strchr(".,;:!?'", e)) n--;
            else if (e == ')' && !memchr(b, '(', n)) n--;
            else if (e == ']' && !memchr(b, '[', n)) n--;
            else break;
        }
        if (n > 10) link_add(b, n, y, x, py[n - 1], px[n - 1]);
        y = yy; x = xx;
    }
}

/* per-cell flags of view row y: 16 = link, 32 = chosen link */
static void link_marks(int y, uint8_t *mk)
{
    const struct cell *row = term_row(&T, y);
    for (int i = 0; i < nlk; i++) {
        if (lk[i].y0 < 0 || y < lk[i].y0 || y > lk[i].y1) continue;
        int a = y == lk[i].y0 ? lk[i].x0 : 0, e = y == lk[i].y1 ? lk[i].x1 : T.cols - 1;
        for (int x = a; x <= e; x++) if (row[x].ch > ' ') mk[x] |= i == lk_cur ? 32 : 16;
    }
}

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

static int zoom_live(struct tab *b) { return b->zon && b->t.altscreen; }

/* font index of the zoomed rows, and how many of them fit */
static int zoom_body(struct tab *b, int f, int *rows)
{
    int n = b->zn < zt_nfonts - 1 - f ? b->zn : zt_nfonts - 1 - f;
    for (;; n--) {
        int bi = f + n;
        int r = (fb_h - (b->zt + b->zb) * zt_fonts[f].h) / zt_fonts[bi].h;
        if (r >= 3 || n <= 0) { b->zn = n > 0 ? n : 0; *rows = r; return bi; }
    }
}

static void zoom_reply(struct tab *b)
{
    if (b->fd < 0) return;
    char m[64];
    int br = 0, bi = zoom_body(b, b->fi, &br);
    int n = snprintf(m, sizeof m, "\033]7770;zoom;%d;%d;%d;%d;%d\007", b->zn,
                     fb_w / zt_fonts[bi].w < MAXCOLS ? fb_w / zt_fonts[bi].w : MAXCOLS, br,
                     b == tabs[ctab] ? T.cols : 0, b == tabs[ctab] ? T.rows : 0);
    tab_write(b, m, n);
}

static void apply_font(int idx, int announce)
{
    struct winsize ws = {0};
    struct tab *b = tabs[ctab];
    if (idx < 0) idx = 0;
    if (idx >= zt_nfonts) idx = zt_nfonts - 1;
    fi = idx;
    F = &zt_fonts[fi];
    int cols = fb_w / F->w, rows = fb_h / F->h;
    if (cols > MAXCOLS) cols = MAXCOLS;
    if (rows > MAXROWS) rows = MAXROWS;
    ox = (fb_w - cols * F->w) / 2;
    oy = (fb_h - rows * F->h) / 2;
    for (int y = 0; y < MAXROWS; y++) { rowf[y] = F; rowx[y] = ox; rowy[y] = oy + y * F->h; rowc[y] = cols; }
    b->zlaid = zoom_live(b);
    const struct font *BF = F;
    if (b->zlaid) {
        int br, bi = zoom_body(b, fi, &br);
        BF = &zt_fonts[bi];
        int bc = fb_w / BF->w < MAXCOLS ? fb_w / BF->w : MAXCOLS;
        int top = b->zt, bot = b->zb;
        if (top + bot + br > MAXROWS) br = MAXROWS - top - bot;
        rows = top + br + bot;
        int used = (top + bot) * F->h + br * BF->h, py = (fb_h - used) / 2;
        for (int y = 0; y < rows; y++) {
            int body = y >= top && y < top + br;
            rowf[y] = body ? BF : F;
            rowc[y] = body ? bc : cols;
            rowx[y] = (fb_w - rowc[y] * rowf[y]->w) / 2;
            rowy[y] = py;
            py += rowf[y]->h;
        }
        oy = rowy[0];
    }
    ws.ws_col = cols; ws.ws_row = rows; ws.ws_xpixel = fb_w; ws.ws_ypixel = fb_h;
    b->fi = fi;
    term_resize(&T, cols, rows);
    if (b->fd >= 0) ioctl(b->fd, TIOCSWINSZ, &ws);
    if (b->zlaid) zoom_reply(b);
    fb_fill(0, 0, fb_w, fb_h, 0);
    invalidate();
    if (announce) {
        char m[40];
        if (b->zlaid && BF != F) snprintf(m, sizeof m, "text %s  menus %s", BF->name, F->name);
        else snprintf(m, sizeof m, "%s  %dx%d", F->name, cols, rows);
        toast(m, 1200);
        cfg_save();
    }
}

/* Alt+1 / Alt+2: the whole terminal font (an app's zoomed rows stay the same steps bigger) */
static void font_step(int d) { apply_font(fi + d, 1); }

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
    char label[24];
    int st = input_sticky(), x = fb_w;
    for (int m = 0; m < 6; m++) {
        uint16_t bg;
        if (m == 5) {
            if (!input_vnimed() || !ext_ime) continue;
            snprintf(label, sizeof label, ext_ime == 2 ? "VNI" : "VN");
            bg = rgb565(200, 60, 60);
        } else if (m == 4) {
            if (ntab < 2) continue;
            snprintf(label, sizeof label, "%d/%d", ctab + 1, ntab);
            bg = rgb565(60, 140, 220);
        } else if (m == 3) {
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
        int ye = rowy[T.rows - 1] + rowf[T.rows - 1]->h;
        fb_fill(0, 0, fb_w, rowy[0], 0);
        fb_fill(0, ye, fb_w, fb_h - ye, 0);
        for (int y = 0; y < T.rows; y++) {
            int gw = rowc[y] * rowf[y]->w;
            fb_fill(0, rowy[y], rowx[y], rowf[y]->h, 0);
            fb_fill(rowx[y] + gw, rowy[y], fb_w - rowx[y] - gw, rowf[y]->h, 0);
        }
        full = 0;
    }
    for (int y = 0; y < T.rows; y++) {
        const struct cell *row = term_row(&T, y);
        int ay = y - T.view;
        uint8_t mk[MAXCOLS] = {0};
        if (mode == MODE_SCROLL && re_ok) search_marks(ay, mk);
        if (mode == MODE_LINK) link_marks(y, mk);
        const struct font *RF = rowf[y];
        int rc = rowc[y] < T.cols ? rowc[y] : T.cols;
        for (int x = 0; x < rc; x++) {
            struct cell c = row[x];
            /* a double-width character is drawn as one unit covering x and x+1 */
            int wide = (c.attr & A_WIDE) && x + 1 < rc && (row[x + 1].attr & A_WCONT);
            int fl = 0;
            for (int i = x; i <= x + wide; i++) {
                fl |= mk[i];
                if (mode == MODE_SELECT) {
                    if (in_sel(i, ay)) fl |= 1;
                    if (i == sel_x && ay == sel_y) fl |= 2;
                } else if (T.cursor_on && !T.view && i == T.cx && y == T.cy) fl |= 2;
            }
            if (!wide && (c.attr & (A_WIDE | A_WCONT))) c.ch = ' ';    /* orphaned half */
            uint64_t key = c.ch | (uint64_t)c.fg << 16 | (uint64_t)c.bg << 24 |
                           (uint64_t)c.attr << 32 | (uint64_t)fl << 48 | (uint64_t)wide << 56;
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
            if (fl & 4) { bg = rgb565(230, 200, 60); fg = 0; }
            if (fl & 8) { bg = rgb565(255, 90, 30); fg = 0xFFFF; }
            if (fl & 16) { bg = rgb565(20, 50, 100); fg = rgb565(140, 200, 255); }
            if (fl & 32) { bg = rgb565(30, 150, 80); fg = 0xFFFF; }
            if (fl & 2) { bg = mode == MODE_SELECT ? rgb565(255, 190, 50) : rgb565(200, 200, 200); fg = 0; }
            int px = rowx[y] + x * RF->w, py = rowy[y];
            fb_glyph(RF, px, py, wide || !zt_wide(c.ch) ? c.ch : ' ', fg, bg);
            if (c.attr & (A_BOLD | A_ITALIC)) fb_style(px, py, RF->w * (1 + wide), RF->h, fg, bg, c.attr & A_BOLD, c.attr & A_ITALIC);
            if (c.attr & A_UNDER) fb_fill(px, py + RF->h - 1, RF->w * (1 + wide), 1, fg);
            if (c.attr & A_STRIKE) fb_fill(px, py + RF->h / 2, RF->w * (1 + wide), 1, fg);
            x += wide;
        }
    }
    if (scrolling) {
        char label[32];
        uint16_t bg = rgb565(150, 80, 200);
        if (T.altscreen) snprintf(label, sizeof label, "SCROLL");
        else snprintf(label, sizeof label, "SCROLL %d/%d", T.view, T.sb_len);
        if (re_ok && s_total && mode == MODE_SCROLL)
            snprintf(label + strlen(label), sizeof label - strlen(label), "  [%d/%d]", s_idx, s_total);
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
    if (mode == MODE_LINK && nlk) {     /* chosen URL at the bottom; long ones end in .. */
        char line[MAXCOLS + 16];
        int room = fb_w / UI->w - 1;
        uint16_t bg = rgb565(30, 110, 60);
        int k = snprintf(line, sizeof line, "%d/%d ", lk_cur + 1, nlk), len = strlen(lk[lk_cur].url);
        if (room > (int)sizeof line - 1) room = sizeof line - 1;
        if (k + len > room) snprintf(line + k, sizeof line - k, "%.*s..", room - k - 2, lk[lk_cur].url);
        else snprintf(line + k, sizeof line - k, "%s", lk[lk_cur].url);
        fb_fill(0, fb_h - UI->h - 2, fb_w, UI->h + 2, bg);
        fb_text(UI, 3, fb_h - UI->h - 1, line, 0xFFFF, bg);
    }
    if (toast_until) {
        int w = text_cells(toast_msg) * UI->w + 8;
        int x = fb_w - w, y = fb_h - (mode == MODE_LINK ? 2 : 1) * (UI->h + 2);
        fb_fill(x, y, w, UI->h + 2, rgb565(47, 111, 235));
        fb_text(UI, x + 4, y + 1, toast_msg, 0xFFFF, rgb565(47, 111, 235));
    }
    if (prompt) {   /* search line at the bottom; shows the tail when too long */
        char line[sizeof sq + 4];
        int room = fb_w / UI->w - 3, st = sqlen > room ? sqlen - room : 0;
        uint16_t bg = sqlen && !re_ok ? rgb565(160, 40, 40) : rgb565(40, 46, 60);
        snprintf(line, sizeof line, "%c%.*s_", s_dir > 0 ? '/' : '?', sqlen - st, sq + st);
        fb_fill(0, fb_h - UI->h - 2, fb_w, UI->h + 2, bg);
        fb_text(UI, 3, fb_h - UI->h - 1, line, 0xFFFF, bg);
    }
    draw_badge();
    need = 0;
}

static int menu_sel;    /* tab picked in the menu's tab list */

/* what tab i is running: the foreground program on its pty, e.g. "bash", "vim" */
static void tab_name(int i, char *out, int n)
{
    char p[40];
    pid_t g = tcgetpgrp(tabs[i]->fd);
    FILE *f;
    out[0] = 0;
    snprintf(p, sizeof p, "/proc/%d/comm", (int)(g > 0 ? g : tabs[i]->pid));
    if ((f = fopen(p, "r"))) {
        if (fgets(out, n, f)) out[strcspn(out, "\n")] = 0;
        fclose(f);
    }
    if (!out[0]) snprintf(out, n, "sh");
}

/* the tab list as pills, wrapped over rows; returns the number of rows */
static int menu_tabs(int x0, int y, int draw)
{
    const int lh = UI->h + 1, right = fb_w - 10;
    int x = x0, rows = 1;
    for (int i = 0; i < ntab; i++) {
        char name[20], label[32];
        tab_name(i, name, sizeof name);
        snprintf(label, sizeof label, "%d %.8s%s", i + 1, name, i == ctab ? "*" : "");
        int w = text_cells(label) * UI->w + 6;
        if (x + w > right && x > x0) { x = x0; y += lh; rows++; }
        if (draw) {
            uint16_t bg = i == menu_sel ? rgb565(30, 150, 80) : rgb565(50, 60, 80);
            fb_fill(x, y, w, UI->h, bg);
            fb_text(UI, x + 3, y, label, 0xFFFF, bg);
        }
        x += w + 4;
    }
    return rows;
}

static void draw_menu(void)
{
    const uint16_t bg = rgb565(20, 26, 36), hi = rgb565(120, 180, 255);
    const int lh = UI->h + 1;
    int n = 0;
    while (menu_txt[lang][n]) n++;
    int h = (n + menu_tabs(10, 0, 0)) * lh + 8, y = (fb_h - h) / 2;
    if (y < 0) y = 0;
    fb_fill(4, y, fb_w - 8, h, bg);
    fb_fill(4, y, fb_w - 8, 1, hi);
    fb_fill(4, y + h - 1, fb_w - 8, 1, hi);
    for (int i = 0; i < n; i++)
        fb_text(UI, 10, y + 4 + i * lh, menu_txt[lang][i], i == 0 || i == n - 1 ? hi : 0xFFFF, bg);
    menu_tabs(10, y + 4 + n * lh, 1);
}

static void menu_redraw(void)
{
    fb_fill(0, 0, fb_w, fb_h, 0);
    invalidate();
    render();
    draw_menu();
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
    if (m != MODE_SCROLL) prompt = 0;
    if (m == MODE_MENU) { menu_sel = ctab; draw_menu(); }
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
            unsigned c = row[x].ch < ' ' ? ' ' : zt_cell_cp(row[x].ch);
            if (row[x].attr & A_WCONT) continue;
            chars++;
            n += zt_utf8(c, b + n);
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

/* zerobrowser takes over the screen and keyboard until it exits; meanwhile
 * the pty is still read so the program in the terminal keeps running */
static void open_url(const char *u)
{
    T.view = 0;
    set_mode(MODE_TERM);
    if (browser) return;
    browser_done = 0;
    pid_t p = fork();
    if (p == 0) {
        int nul = open("/dev/null", O_RDWR);
        if (nul >= 0) { dup2(nul, 0); dup2(nul, 1); dup2(nul, 2); }
        execlp("zerobrowser", "zerobrowser", u, (char *)NULL);
        _exit(127);
    }
    if (p > 0) { browser = p; input_reset(); }     /* also stops key repeat */
}

static void link_start(void)
{
    links_scan();
    if (!nlk) { toast(TR(S_NOLINK), 1200); return; }
    lk_cur = nlk - 1;   /* the newest one, nearest the prompt */
    set_mode(MODE_LINK);
    toast(TR(S_LINK), 2500);
}

/* a program asked for a URL to be opened (ztopen / $BROWSER): confirm first */
static void osc_open(const char *u, int n)
{
    if (browser || n > 4000 || (strncmp(u, "https://", 8) && strncmp(u, "http://", 7) && strncmp(u, "file:///", 8))) return;
    for (int i = 0; i < n; i++) if ((unsigned char)u[i] <= ' ' || u[i] == 0x7F) return;
    while (nlk) free(lk[--nlk].url);
    link_add(u, n, -1, 0, -1, 0);
    if (!nlk) return;
    lk_cur = 0;
    T.view = 0;
    set_mode(MODE_LINK);
    toast(TR(S_LINK), 2500);
}

static void link_key(struct keyev k)
{
    int c = k.key;
    switch (c) {
    case '\t': lk_cur += k.mods & M_SHIFT ? -1 : 1; break;
    case K_DOWN: case K_RIGHT: case 'x': case 'c': case 'n': case '>': lk_cur++; break;
    case K_UP: case K_LEFT: case 'f': case 'z': case 'N': case '<': lk_cur--; break;
    case '\r': case 'o': open_url(lk[lk_cur].url); return;
    case 'y': {
        char m[80];
        if (clip_add(lk[lk_cur].url, strlen(lk[lk_cur].url)) == 0) snprintf(m, sizeof m, TR(S_COPIED), (int)strlen(lk[lk_cur].url));
        else snprintf(m, sizeof m, "%s", TR(S_EMPTY));
        T.view = 0;
        set_mode(MODE_TERM);
        toast(m, 1400);
        return;
    }
    case 27: case 'q': T.view = 0; set_mode(MODE_TERM); return;
    default: return;
    }
    lk_cur = (lk_cur + nlk) % nlk;
    need = 1;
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
static void search_open(int dir);
static void tab_new(void);
static void tab_switch(int i);
static void tab_show(int i);
static void tab_close(int i);

/* returns 1 when the key was an application shortcut */
static int shortcut(int c)
{
    switch (c) {
    case 'z': case 'k':     /* vnimed owns these keys (Vietnamese on/off, Telex/VNI) */
        return input_vnimed();
    case 't': tab_new(); return 1;
    case 'n': tab_switch(ctab + 1); return 1;
    case 'p': tab_switch(ctab - 1); return 1;
    case 'q': do_qr(); return 1;
    case 's': sel_start(); return 1;
    case 'u': scroll_start(); return 1;
    case 'f': search_open(1); return 1;
    case 'o': if (mode == MODE_MENU || mode == MODE_QR) set_mode(MODE_TERM); link_start(); return 1;
    case 'v': if (mode != MODE_TERM) set_mode(MODE_TERM); do_paste(); return 1;
    case '1': case '-': if (mode != MODE_TERM) set_mode(MODE_TERM); font_step(-1); return 1;
    case '2': case '=': case '+': if (mode != MODE_TERM) set_mode(MODE_TERM); font_step(1); return 1;
    }
    return 0;
}

static void send_key(struct keyev k)
{
    char b[16];
    int n = 0, c = k.key, m = 1 + (k.mods & M_SHIFT ? 1 : 0) + (k.mods & M_ALT ? 2 : 0) + (k.mods & M_CTRL ? 4 : 0);
    if (c < 0x10000) {
        if (c == '\t' && (k.mods & M_SHIFT)) { pty_write("\033[Z", 3); return; }
        /* an app that asked for text zoom (zedit) gets Ctrl+1 / Ctrl+2 as their own keys
           (xterm modifyOtherKeys form); a shell still gets Ctrl+2 as NUL */
        if ((k.mods & (M_CTRL | M_ALT)) == M_CTRL && (c == '1' || c == '2') && zoom_live(tabs[ctab])) {
            n = snprintf(b, sizeof b, "\033[27;5;%d~", c);
            pty_write(b, n);
            return;
        }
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

static void search_open(int dir)
{
    if (mode != MODE_SCROLL) set_mode(MODE_SCROLL);
    prompt = 1; s_dir = dir; sqlen = 0;
    search_compile();
    s_oview = T.view;
    s_oline = T.nlines + (dir > 0 ? T.rows - 1 - T.view : -T.view);
    s_ox = dir > 0 ? T.cols : -1;
    toast_until = 0;
    invalidate();
}

static void search_step(int dir)
{
    if (!re_ok) return;
    if (search_go(dir)) search_show();
    else toast(TR(S_NOTFOUND), 1200);
    invalidate();
}

static void prompt_key(struct keyev k)
{
    int c = k.key;
    if (c == 27 || ((c == 127 || c == '\b') && !sqlen)) {     /* cancel */
        prompt = 0; sqlen = 0;
        search_compile();
        term_scroll_view(&T, s_oview - T.view);
        invalidate();
        return;
    }
    if (c == '\r') {
        prompt = 0;
        if (sqlen && (!re_ok || !s_total)) toast(TR(S_NOTFOUND), 1200);
        invalidate();
        return;
    }
    if (c == '<' || c == '>') {     /* step through matches without leaving the prompt */
        search_step(c == '<' ? 1 : -1);
        /* further typing continues from here, keeping the current match */
        s_oline = s_line; s_ox = s_x0 + s_dir;
        s_oview = T.view;
        return;
    }
    if (c == 127 || c == '\b') {
        do sqlen--; while (sqlen > 0 && (sq[sqlen] & 0xC0) == 0x80);
    } else if ((k.mods & M_CTRL) && (c == 'u' || c == 'U')) {
        sqlen = 0;
    } else if (c >= ' ' && c < 0x10000 && !(k.mods & (M_CTRL | M_ALT)) && sqlen < (int)sizeof sq - 4) {
        if (c < 0x80) sq[sqlen++] = c;
        else if (c < 0x800) { sq[sqlen++] = 0xC0 | c >> 6; sq[sqlen++] = 0x80 | (c & 0x3F); }
        else { sq[sqlen++] = 0xE0 | c >> 12; sq[sqlen++] = 0x80 | (c >> 6 & 0x3F); sq[sqlen++] = 0x80 | (c & 0x3F); }
    } else return;
    sq[sqlen] = 0;
    /* incremental: search again from where typing started */
    search_compile();
    s_line = s_oline; s_x0 = s_ox; s_total = 0;
    if (search_go(s_dir)) search_show();
    else term_scroll_view(&T, s_oview - T.view);
    invalidate();
}

static void scroll_key(struct keyev k)
{
    int page = T.rows - 1;
    if (prompt) { prompt_key(k); return; }
    switch (k.key) {
    case '/': search_open(1); break;
    case '?': search_open(-1); break;
    case 'n': case 'N': search_step(k.key == 'n' ? s_dir : -s_dir); break;
    case 'o': link_start(); break;
    case '<': search_step(1); break;       /* towards older lines */
    case '>': search_step(-1); break;      /* towards newer lines */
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
    if (c >= K_VNOFF && c <= K_VNVNI) {
        char m[80];
        ext_ime = c - K_VNOFF;
        if (ext_ime) snprintf(m, sizeof m, TR(S_VNON), ext_ime == 2 ? "VNI" : "Telex");
        else snprintf(m, sizeof m, "%s", TR(S_VNOFF));
        toast(m, 1200);
        return;
    }
    if (mode == MODE_SELECT) { sel_key(k); return; }
    if (mode == MODE_SCROLL) { scroll_key(k); return; }
    if (mode == MODE_LINK) { link_key(k); return; }
    if (mode == MODE_QR) {
        if (lower == 'x') { http_stop(); set_mode(MODE_TERM); toast(TR(S_WEBOFF), 1200); }
        else set_mode(MODE_TERM);
        return;
    }
    if (mode == MODE_MENU) {
        if (lower == 'x') { quit = 1; return; }
        if (lower == 'l') { lang = (lang + 1) % NLANG; cfg_save(); menu_redraw(); return; }
        if (c == K_LEFT || c == K_UP || c == K_RIGHT || c == K_DOWN || c == '\t') {
            menu_sel += c == K_LEFT || c == K_UP || (k.mods & M_SHIFT) ? -1 : 1;
            menu_sel = (menu_sel + ntab) % ntab;
            draw_menu();
            return;
        }
        if (c == '\r') { tab_show(menu_sel); return; }
        if (lower == 'w') { tab_close(menu_sel); return; }     /* closing the pty hangs up what runs in it */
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
static volatile pid_t dead[16];     /* exited shells, filled in by the signal handler */

static void on_signal(int s)
{
    if (s == SIGCHLD) {
        int st;
        pid_t p;
        while ((p = waitpid(-1, &st, WNOHANG)) > 0) {
            if (p == browser) { browser_st = st; browser_done = 1; continue; }
            for (int i = 0; i < 16; i++) if (!dead[i]) { dead[i] = p; break; }
        }
    } else quit = 1;
}

static void reply_cb(const char *s, int n) { tab_write(tw ? tw : tabs[ctab], s, n); }
static void clip_cb(const char *s, int n) { clip_add(s, n); }
static void open_cb(const char *s, int n)
{
    for (int i = 0; i < ntab; i++)      /* a background tab asking: bring it up */
        if (tabs[i] == tw && i != ctab) tab_switch(i);
    osc_open(s, n);
}
/* a program asked for bigger/smaller text: only the tab on screen */
static int font_req;     /* applied after the output is parsed, not mid-sequence */
/* OSC 7770;zoom;TOP;BOTTOM;STEPS (laid out after the output is parsed) or 7770;zoom;off */
static void zoom_cb(const char *a)
{
    struct tab *b = tw ? tw : tabs[ctab];
    int t, bo, n;
    if (!strncmp(a, "off", 3)) b->zon = 0;
    else if (sscanf(a, "%d;%d;%d", &t, &bo, &n) == 3 && t >= 0 && bo >= 0 && t + bo <= 6 && n >= 0 && n < 8) {
        b->zon = 1; b->zt = t; b->zb = bo; b->zn = n;
        b->zlaid = -1;           /* lay out (and reply) again even if nothing changed */
    }
}
static void font_cb(int d)
{
    if (!tw || tw == tabs[ctab]) font_req += d;
}

/* starts a shell (or cmd) on a new pty in dir; -1 on failure */
static int spawn(struct tab *b, char **cmd, const char *dir)
{
    struct winsize ws = { .ws_row = b->t.rows, .ws_col = b->t.cols, .ws_xpixel = fb_w, .ws_ypixel = fb_h };
    b->pid = forkpty(&b->fd, NULL, NULL, &ws);
    if (b->pid < 0) return -1;
    if (b->pid == 0) {
        struct passwd *pw = getpwuid(getuid());
        const char *sh = getenv("SHELL"), *home = getenv("HOME");
        char a0[64];
        if (!sh || !*sh) sh = pw && pw->pw_shell && *pw->pw_shell ? pw->pw_shell : "/bin/sh";
        if (!home && pw) setenv("HOME", home = pw->pw_dir, 1);
        setenv("SHELL", sh, 1);
        setenv("TERM", "xterm-256color", 1);
        setenv("ZEROTERM", VERSION, 1);
        setenv("BROWSER", "ztopen", 1);     /* xdg-open and friends end up in zerobrowser */
        if (ttyname(0)) setenv("ZEROTERM_TTY", ttyname(0), 1);
        unsetenv("COLUMNS"); unsetenv("LINES");
        signal(SIGPIPE, SIG_DFL);
        signal(SIGCHLD, SIG_DFL);
        if (cmd) { execvp(cmd[0], cmd); perror(cmd[0]); _exit(127); }
        if ((!dir || chdir(dir) < 0) && home && chdir(home) < 0) {}
        const char *base = strrchr(sh, '/');
        snprintf(a0, sizeof a0, "-%s", base ? base + 1 : sh);    /* login shell */
        execl(sh, a0, (char *)NULL);
        perror(sh);
        _exit(127);
    }
    fcntl(b->fd, F_SETFL, fcntl(b->fd, F_GETFL) | O_NONBLOCK);
    fcntl(b->fd, F_SETFD, FD_CLOEXEC);
    return 0;
}

static void tab_toast(void)
{
    char m[40];
    snprintf(m, sizeof m, TR(S_TAB), ctab + 1, ntab);
    toast(m, 900);
}

static void tab_show(int i)
{
    ctab = i;
    apply_font(tabs[i]->fi, 0);
    T.view = 0;
    prompt = 0; sqlen = 0;
    search_compile();
    set_mode(MODE_TERM);
    tab_toast();
}

static void tab_switch(int i)
{
    if (ntab < 2) { if (mode != MODE_TERM) set_mode(MODE_TERM); tab_toast(); return; }
    tab_show((i + ntab) % ntab);
}

static struct tab *tab_alloc(void)
{
    struct tab *b = calloc(1, sizeof *b);   /* zeroed: term_init expects that */
    if (!b) return NULL;
    term_init(&b->t, ntab ? T.cols : 1, ntab ? T.rows : 1);
    if (!b->t.sb) { free(b); return NULL; }
    b->fd = -1;
    b->fi = fi;
    b->t.reply = reply_cb;
    b->t.setclip = clip_cb;
    b->t.openurl = open_cb;
    b->t.setfont = font_cb;
    b->t.setzoom = zoom_cb;
    return b;
}

static void tab_free(struct tab *b)
{
    if (hq.tab == b) { hq.len = hq.nseg = 0; hq.tab = NULL; }
    if (b->fd >= 0) close(b->fd);
    free(b->t.sb);
    free(b->wq);
    free(b);
}

/* a new shell in the directory of the current one */
static void tab_new(void)
{
    char dir[512], link[32];
    ssize_t n = -1;
    if (ntab >= MAXTAB) {
        char m[40];
        snprintf(m, sizeof m, TR(S_TABMAX), MAXTAB);
        if (mode != MODE_TERM) set_mode(MODE_TERM);
        toast(m, 1200);
        return;
    }
    snprintf(link, sizeof link, "/proc/%d/cwd", (int)tabs[ctab]->pid);
    n = readlink(link, dir, sizeof dir - 1);
    dir[n > 0 ? n : 0] = 0;
    struct tab *b = tab_alloc();
    if (b && spawn(b, NULL, n > 0 ? dir : NULL) < 0) { tab_free(b); b = NULL; }
    if (!b) { if (mode != MODE_TERM) set_mode(MODE_TERM); toast(TR(S_TABFAIL), 1500); return; }
    tabs[ntab++] = b;
    tab_show(ntab - 1);
}

static void tab_close(int i)
{
    struct tab *b = tabs[i];
    int was = i == ctab;
    if (b == tw) tw = NULL;
    if (b->pid > 0) kill(b->pid, SIGHUP);
    tab_free(b);
    memmove(tabs + i, tabs + i + 1, (ntab - i - 1) * sizeof *tabs);
    tabs[--ntab] = NULL;
    if (!ntab) { quit = 1; return; }
    if (i < ctab) ctab--;
    if (ctab >= ntab) ctab = ntab - 1;
    if (mode == MODE_MENU) {    /* closed from the tab list: stay in the menu */
        if (was) apply_font(tabs[ctab]->fi, 0);
        if (menu_sel >= ntab) menu_sel = ntab - 1;
        menu_redraw();
    } else if (was) tab_show(ctab);
    else need = 1;
}

static int cli_copy(void)
{
    char *b = malloc(CLIP_MAX);
    int n = 0, r;
    while (b && n < CLIP_MAX && (r = read(0, b + n, CLIP_MAX - n)) > 0) n += r;
    return b && n > 0 && clip_add(b, n) == 0 ? 0 : 1;
}

/* Hands a URL to the zeroterm we run in. Writes to the terminal device by
 * name, since browser launchers are often detached from the controlling tty. */
static int cli_open(const char *u)
{
    const char *tty = getenv("ZEROTERM_TTY");
    static char fu[4200];
    if (!u || !*u) { fprintf(stderr, "usage: ztopen URL|FILE\n"); return 2; }
    if (!tty || !getenv("ZEROTERM")) { fprintf(stderr, "ztopen: not running inside zeroterm\n"); return 1; }
    if (strncmp(u, "https://", 8) && strncmp(u, "http://", 7) && strncmp(u, "file:///", 8)) {
        /* a local file (image, PDF, HTML...): open it as file:// */
        char *rp = realpath(u, NULL);
        if (!rp) { perror(u); return 1; }
        int n = snprintf(fu, sizeof fu, "file://");
        for (const unsigned char *c = (const unsigned char *)rp; *c && n < (int)sizeof fu - 4; c++)
            n += (isalnum(*c) || strchr("/._-~", *c)) ? snprintf(fu + n, 2, "%c", *c) : snprintf(fu + n, 4, "%%%02X", *c);
        free(rp);
        u = fu;
    }
    for (const char *c = u; *c; c++) if ((unsigned char)*c <= ' ' || *c == 0x7F) return 1;
    int fd = open(tty, O_WRONLY | O_NOCTTY);
    if (fd < 0) { perror(tty); return 1; }
    dprintf(fd, "\033]7770;open;%s\007", u);
    close(fd);
    return 0;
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
    if (!strcmp(me, "ztopen")) return cli_open(argv[1]);
    if (argc > 1 && !strcmp(argv[1], "--open")) return cli_open(argv[2]);
    if (argc > 1 && !strcmp(argv[1], "-e") && argc > 2) cmd = argv + 2;
    else if (argc > 1) {
        printf("zeroterm " VERSION " - terminal for the M5 CardputerZero\n"
               "  zeroterm [-e command args...]   run on the framebuffer\n"
               "  zeroterm --copy | ztcopy        stdin -> clipboard\n"
               "  zeroterm --paste | ztpaste      clipboard -> stdout\n"
               "  zeroterm --open URL | ztopen    open URL or file (image...) in zerobrowser (asks first)\n");
        return strcmp(argv[1], "--help") && strcmp(argv[1], "-h");
    }

    const char *fbdev = getenv("ZEROTERM_FB");
    if (!fbdev) fbdev = getenv("APPLAUNCH_LINUX_FBDEV_DEVICE");
    if (!fbdev) fbdev = getenv("LV_LINUX_FBDEV_DEVICE");
    if (!fbdev || !*fbdev) fbdev = "/dev/fb0";
    if (fb_open(fbdev) < 0) return 1;
    if (!setlocale(LC_CTYPE, "C.UTF-8")) setlocale(LC_CTYPE, "");     /* UTF-8 aware regex */
    fb_pal_init();

    for (int i = 0; i < zt_nfonts; i++) if (!strcmp(zt_fonts[i].name, "6x12")) fi = i;
    UI = &zt_fonts[fi];
    cfg_load();
    ext_ime_load();

    struct sigaction sa = { .sa_handler = on_signal };
    sigaction(SIGCHLD, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGHUP, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);

    if (!(tabs[0] = tab_alloc())) return 1;
    ntab = 1;
    apply_font(fi, 0);
    if (spawn(tabs[0], cmd, NULL) < 0) { perror("forkpty"); return 1; }
    input_init(getenv("ZEROTERM_INPUT"));

    long last_render = 0;
    while (!quit) {
        struct pollfd p[MAXTAB + 24];
        struct tab *pt[MAXTAB];
        int ifd[8], hfd[12], ni, nh, n = 0, np = ntab;
        short hev[12];
        long now = now_ms();

        for (int i = 0; i < 16; i++) {      /* shells that exited */
            if (!dead[i]) continue;
            for (int j = 0; j < ntab; j++) if (tabs[j]->pid == dead[i]) { tabs[j]->pid = 0; tab_close(j); break; }
            dead[i] = 0;
        }
        if (quit) break;
        np = ntab;
        for (int i = 0; i < np; i++) {
            /* the screen being picked from must not change under the cursor */
            int hold = i == ctab && (mode == MODE_SELECT || mode == MODE_LINK);
            pt[i] = tabs[i];
            p[n].fd = tabs[i]->fd;
            p[n].events = (hold ? 0 : POLLIN) | (tabs[i]->wlen ? POLLOUT : 0);
            n++;
        }
        ni = browser ? 0 : input_fds(ifd, 8);  /* the browser owns the keyboard */
        for (int i = 0; i < ni; i++) { p[n].fd = ifd[i]; p[n].events = POLLIN; n++; }
        if (http_running() && now - http_last_ms > HTTP_IDLE_MS) { http_stop(); invalidate(); }
        nh = http_fds(hfd, hev, 12);
        for (int i = 0; i < nh; i++) { p[n].fd = hfd[i]; p[n].events = hev[i]; n++; }

        int to = http_running() ? 5000 : -1, r;
#define SOONER(v) do { long v_ = (v); if (v_ < 0) v_ = 0; if (to < 0 || v_ < to) to = (int)v_; } while (0)
        if (need && !browser && mode != MODE_MENU && mode != MODE_QR) SOONER(last_render + FRAME_MS - now);
        if (toast_until) SOONER(toast_until - now);
        if ((r = input_repeat_due()) >= 0) SOONER(r);
        if (hq.nseg) SOONER(HQ_GAP);

        if (poll(p, n, to) < 0 && errno != EINTR) break;
        if (quit) break;
        hq_tick(0);

        /* pty output; a tab whose pty is gone gets closed */
        for (int i = 0; i < np; i++) {
            struct tab *b = pt[i];
            int gone = 0;
            if (p[i].revents & POLLOUT) pty_flush(b);
            if (p[i].revents & POLLIN) {
                char buf[4096];
                tw = b;
                for (int r8 = 0; r8 < 8 && tw; r8++) {
                    ssize_t k = read(b->fd, buf, sizeof buf);
                    if (k > 0) { term_write(&b->t, buf, k); if (b == tabs[ctab]) need = 1; }
                    else { if (k == 0 || (errno != EAGAIN && errno != EINTR)) gone = 1; break; }
                }
                if (!tw) continue;      /* closed while parsing */
                tw = NULL;
            } else if (p[i].revents & (POLLHUP | POLLERR)) gone = 1;
            if (gone)
                for (int j = 0; j < ntab; j++) if (tabs[j] == b) { tab_close(j); break; }
            if (quit) break;
        }
        if (quit) break;
        if (font_req) { apply_font(fi + (font_req > 0 ? 1 : -1), 1); font_req = 0; need = 1; }
        for (int i = 0; i < ntab; i++) {      /* zoom asked for, or the app left the alternate screen */
            struct tab *b = tabs[i];
            if (b->zon && !b->t.altscreen && b->zlaid != -1) b->zon = 0;
            if (b->zlaid != zoom_live(b)) {
                if (i == ctab) { apply_font(fi, 0); need = 1; }
                else if (b->zlaid == -1) { b->zlaid = 0; zoom_reply(b); }
            }
        }

        struct keyev ev[32];
        for (int i = 0; i < ni; i++) {
            if (!(p[np + i].revents & (POLLIN | POLLHUP | POLLERR))) continue;
            int k = input_read(ifd[i], ev, 32);
            for (int j = 0; j < k && !quit; j++) on_key(ev[j]);
        }
        if (!browser && input_repeat(ev)) on_key(ev[0]);
        for (int i = 0; i < nh; i++)
            if (p[np + ni + i].revents) http_handle(hfd[i], p[np + ni + i].revents);

        if (browser_done) {
            int st = browser_st;
            browser = 0; browser_done = 0;
            input_reset();
            fb_fill(0, 0, fb_w, fb_h, 0);
            invalidate();
            if (WIFEXITED(st) && WEXITSTATUS(st) == 127) toast(TR(S_NOBROWSER), 2000);
        }
        now = now_ms();
        if (toast_until && now >= toast_until) { toast_until = 0; invalidate(); }
        int badge = input_sticky() | http_running() << 8 | ntab << 12 | ctab << 16 | ext_ime << 24 | input_vnimed() << 26;
        if (badge != last_badge) { last_badge = badge; invalidate(); }
        if (need && !browser && mode != MODE_MENU && mode != MODE_QR && now - last_render >= FRAME_MS) {
            render();
            last_render = now;
        }
    }
    http_stop();
    for (int i = 0; i < ntab; i++) if (tabs[i]->pid > 0) kill(tabs[i]->pid, SIGHUP);
    if (browser) kill(browser, SIGTERM);
    fb_fill(0, 0, fb_w, fb_h, 0);
    return 0;
}
