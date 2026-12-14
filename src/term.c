/* VT100/xterm subset: enough for bash, vim, htop, tmux, Claude Code. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "zt.h"

enum { S_GROUND, S_ESC, S_CSI, S_OSC, S_OSC_ESC, S_STR, S_STR_ESC, S_CHARSET };

static struct cell blank(struct term *t)
{
    struct cell c = t->pen;
    c.ch = ' ';
    c.attr &= (A_DEFBG | A_DEFFG);  /* erased cells keep only the colours */
    return c;
}

static void dirty_all(struct term *t) { t->alldirty = 1; }

static void clear_cells(struct term *t, int y, int x0, int x1)
{
    struct cell b = blank(t);
    if (y < 0 || y >= t->rows) return;
    if (x0 < 0) x0 = 0;
    if (x1 > t->cols) x1 = t->cols;
    for (int x = x0; x < x1; x++) t->scr[y][x] = b;
    t->dirty[y] = 1;
}

static void sb_push(struct term *t, const struct cell *row)
{
    if (!t->sb) return;
    memcpy(t->sb[t->sb_head], row, sizeof(struct cell) * MAXCOLS);
    t->sb_head = (t->sb_head + 1) % SCROLLBACK;
    t->nlines++;
    if (t->sb_len < SCROLLBACK) t->sb_len++;
    if (t->view && t->view < t->sb_len) t->view++;  /* keep the viewed text still */
}

static void scroll_up(struct term *t, int top, int bot, int n)
{
    if (n <= 0 || top > bot) return;
    if (n > bot - top + 1) n = bot - top + 1;
    if (top == 0 && !t->altscreen)
        for (int i = 0; i < n; i++) sb_push(t, t->scr[i]);
    memmove(t->scr[top], t->scr[top + n], sizeof(t->scr[0]) * (bot - top + 1 - n));
    for (int y = bot - n + 1; y <= bot; y++) clear_cells(t, y, 0, t->cols);
    dirty_all(t);
}

static void scroll_down(struct term *t, int top, int bot, int n)
{
    if (n <= 0 || top > bot) return;
    if (n > bot - top + 1) n = bot - top + 1;
    memmove(t->scr[top + n], t->scr[top], sizeof(t->scr[0]) * (bot - top + 1 - n));
    for (int y = top; y < top + n; y++) clear_cells(t, y, 0, t->cols);
    dirty_all(t);
}

static void move_to(struct term *t, int x, int y)
{
    int lo = 0, hi = t->rows - 1;
    if (t->origin) { lo = t->top; hi = t->bot; y += t->top; }
    if (x < 0) x = 0;
    if (x >= t->cols) x = t->cols - 1;
    if (y < lo) y = lo;
    if (y > hi) y = hi;
    t->dirty[t->cy] = 1;
    t->cx = x; t->cy = y; t->wrapnext = 0;
    t->dirty[t->cy] = 1;
}

static void move_rel(struct term *t, int dx, int dy)
{
    int x = t->cx + dx, y = t->cy + dy;
    /* vertical moves stop at the scroll region when starting inside it */
    if (dy < 0 && t->cy >= t->top && y < t->top) y = t->top;
    if (dy > 0 && t->cy <= t->bot && y > t->bot) y = t->bot;
    if (x < 0) x = 0;
    if (x >= t->cols) x = t->cols - 1;
    if (y < 0) y = 0;
    if (y >= t->rows) y = t->rows - 1;
    t->dirty[t->cy] = 1;
    t->cx = x; t->cy = y; t->wrapnext = 0;
    t->dirty[t->cy] = 1;
}

static void linefeed(struct term *t)
{
    t->dirty[t->cy] = 1;
    if (t->cy == t->bot) scroll_up(t, t->top, t->bot, 1);
    else if (t->cy < t->rows - 1) t->cy++;
    t->wrapnext = 0;
    t->dirty[t->cy] = 1;
}

static void rev_linefeed(struct term *t)
{
    t->dirty[t->cy] = 1;
    if (t->cy == t->top) scroll_down(t, t->top, t->bot, 1);
    else if (t->cy > 0) t->cy--;
    t->wrapnext = 0;
    t->dirty[t->cy] = 1;
}

static const uint16_t dec_gfx[] = {  /* '`' .. '~' */
    0x25C6, 0x2592, 0x2409, 0x240C, 0x240D, 0x240A, 0x00B0, 0x00B1, 0x2424, 0x240B,
    0x2518, 0x2510, 0x250C, 0x2514, 0x253C, 0x23BA, 0x23BB, 0x2500, 0x23BC, 0x23BD,
    0x251C, 0x2524, 0x2534, 0x252C, 0x2502, 0x2264, 0x2265, 0x03C0, 0x2260, 0x00A3, 0x00B7
};

/* BMP symbols with emoji presentation (East Asian Width W, Unicode 15.1) */
static const uint16_t wide_sym[][2] = {
    {0x231A, 0x231B}, {0x2329, 0x232A}, {0x23E9, 0x23EC}, {0x23F0, 0x23F0}, {0x23F3, 0x23F3},
    {0x25FD, 0x25FE}, {0x2614, 0x2615}, {0x2648, 0x2653}, {0x267F, 0x267F}, {0x2693, 0x2693},
    {0x26A1, 0x26A1}, {0x26AA, 0x26AB}, {0x26BD, 0x26BE}, {0x26C4, 0x26C5}, {0x26CE, 0x26CE},
    {0x26D4, 0x26D4}, {0x26EA, 0x26EA}, {0x26F2, 0x26F3}, {0x26F5, 0x26F5}, {0x26FA, 0x26FA},
    {0x26FD, 0x26FD}, {0x2705, 0x2705}, {0x270A, 0x270B}, {0x2728, 0x2728}, {0x274C, 0x274C},
    {0x274E, 0x274E}, {0x2753, 0x2755}, {0x2757, 0x2757}, {0x2795, 0x2797}, {0x27B0, 0x27B0},
    {0x27BF, 0x27BF}, {0x2B1B, 0x2B1C}, {0x2B50, 0x2B50}, {0x2B55, 0x2B55},
};

int zt_wide(uint32_t c)
{
    if (c >= 0x231A && c <= 0x2B55)
        for (unsigned i = 0; i < sizeof wide_sym / sizeof wide_sym[0]; i++)
            if (c >= wide_sym[i][0] && c <= wide_sym[i][1]) return 1;
    return (c >= 0x1100 && c <= 0x115F) || (c >= 0x2E80 && c <= 0xA4CF) ||
           (c >= 0xAC00 && c <= 0xD7A3) || (c >= 0xF900 && c <= 0xFAFF) ||
           (c >= 0xFE30 && c <= 0xFE6F) || (c >= 0xFF00 && c <= 0xFF60) ||
           (c >= 0xFFE0 && c <= 0xFFE6) || (c >= 0x1F300 && c <= 0x1FAFF) ||
           (c >= 0x20000 && c <= 0x3FFFD);
}

static int is_zero(uint32_t c)
{
    return (c >= 0x300 && c <= 0x36F) || (c >= 0x200B && c <= 0x200F) ||
           (c >= 0xFE00 && c <= 0xFE0F) || c == 0xFEFF || (c >= 0x1AB0 && c <= 0x1AFF) ||
           (c >= 0x20D0 && c <= 0x20FF) || (c >= 0xE0100 && c <= 0xE01EF);
}

static void put_cell(struct term *t, uint16_t ch, int extra)
{
    if (t->wrapnext && t->autowrap) {
        t->cx = 0;
        linefeed(t);
    }
    t->wrapnext = 0;
    if (t->insert && t->cx < t->cols - 1)
        memmove(&t->scr[t->cy][t->cx + 1], &t->scr[t->cy][t->cx],
                sizeof(struct cell) * (t->cols - 1 - t->cx));
    struct cell c = t->pen, *old = &t->scr[t->cy][t->cx];
    /* overwriting half of a double-width character blanks the other half */
    if ((old->attr & A_WCONT) && t->cx > 0) { old[-1].ch = ' '; old[-1].attr &= ~A_WIDE; }
    if ((old->attr & A_WIDE) && t->cx + 1 < t->cols) { old[1].ch = ' '; old[1].attr &= ~A_WCONT; }
    c.ch = ch;
    c.attr |= extra;
    *old = c;
    t->dirty[t->cy] = 1;
    if (t->cx < t->cols - 1) t->cx++;
    else t->wrapnext = 1;
}

static void put_char(struct term *t, uint32_t cp)
{
    if (is_zero(cp)) return;
    if (cp < 0x7F && cp >= 0x60 && t->g[t->gsel] == 1) cp = dec_gfx[cp - 0x60];
    if (zt_emo_cell(cp)) cp = 0xFFFD;
    if (zt_wide(cp)) {
        int ok = cp <= 0xFFFF || (cp >= EMO_LO && cp <= EMO_HI);
        if (cp > 0xFFFF && ok) cp = cp - EMO_LO + EMO_CELL;
        if (t->cx >= t->cols - 1 && !t->wrapnext && t->autowrap) put_cell(t, ' ', 0);
        put_cell(t, ok ? (uint16_t)cp : 0xFFFD, ok ? A_WIDE : 0);
        put_cell(t, ' ', ok ? A_WCONT : 0);
        t->lastch = 0;
        return;
    }
    if (cp > 0xFFFF) cp = 0xFFFD;
    t->lastch = (uint16_t)cp;
    put_cell(t, (uint16_t)cp, 0);
}

static int nearest256(int r, int g, int b)
{
    if (r == g && g == b) {
        if (r < 8) return 16;
        if (r > 248) return 231;
        return 232 + (r - 8) * 24 / 247;
    }
    return 16 + 36 * (r * 5 / 255) + 6 * (g * 5 / 255) + (b * 5 / 255);
}

static void sgr(struct term *t)
{
    if (t->npar == 0) { t->par[0] = 0; t->sub[0] = 0; t->npar = 1; }
    for (int i = 0; i < t->npar; i++) {
        int p = t->par[i];
        if (t->sub[i]) continue;    /* stray sub-parameter (e.g. 4:3) */
        if (p == 38 || p == 48 || p == 58) {
            int v[8], n = 0, col = -1;
            if (i + 1 < t->npar && t->sub[i + 1]) {         /* 38:2::r:g:b */
                while (i + 1 < t->npar && t->sub[i + 1]) { if (n < 8) v[n++] = t->par[i + 1]; i++; }
                if (n >= 2 && v[0] == 5) col = v[1] & 255;
                else if (n >= 4 && v[0] == 2) col = nearest256(v[n - 3], v[n - 2], v[n - 1]);
            } else if (i + 2 < t->npar && t->par[i + 1] == 5) {
                col = t->par[i + 2] & 255; i += 2;
            } else if (i + 4 < t->npar && t->par[i + 1] == 2) {
                col = nearest256(t->par[i + 2], t->par[i + 3], t->par[i + 4]); i += 4;
            } else break;
            if (col < 0) continue;
            if (p == 38) { t->pen.fg = col; t->pen.attr &= ~A_DEFFG; }
            else if (p == 48) { t->pen.bg = col; t->pen.attr &= ~A_DEFBG; }
            continue;
        }
        if (p == 0) { t->pen.attr = A_DEFFG | A_DEFBG; t->pen.fg = 7; t->pen.bg = 0; }
        else if (p == 1) t->pen.attr |= A_BOLD;
        else if (p == 2) t->pen.attr |= A_DIM;
        else if (p == 4) {
            if (i + 1 < t->npar && t->sub[i + 1] && t->par[i + 1] == 0) t->pen.attr &= ~A_UNDER;
            else t->pen.attr |= A_UNDER;
        }
        else if (p == 3) t->pen.attr |= A_ITALIC;
        else if (p == 9) t->pen.attr |= A_STRIKE;
        else if (p == 23) t->pen.attr &= ~A_ITALIC;
        else if (p == 29) t->pen.attr &= ~A_STRIKE;
        else if (p == 7) t->pen.attr |= A_REV;
        else if (p == 21) t->pen.attr |= A_UNDER;
        else if (p == 22) t->pen.attr &= ~(A_BOLD | A_DIM);
        else if (p == 24) t->pen.attr &= ~A_UNDER;
        else if (p == 27) t->pen.attr &= ~A_REV;
        else if (p >= 30 && p <= 37) { t->pen.fg = p - 30; t->pen.attr &= ~A_DEFFG; }
        else if (p == 39) t->pen.attr |= A_DEFFG;
        else if (p >= 40 && p <= 47) { t->pen.bg = p - 40; t->pen.attr &= ~A_DEFBG; }
        else if (p == 49) t->pen.attr |= A_DEFBG;
        else if (p >= 90 && p <= 97) { t->pen.fg = p - 90 + 8; t->pen.attr &= ~A_DEFFG; }
        else if (p >= 100 && p <= 107) { t->pen.bg = p - 100 + 8; t->pen.attr &= ~A_DEFBG; }
    }
}

static void swap_screen(struct term *t, int alt)
{
    if (!!alt == !!t->altscreen) return;
    for (int y = 0; y < MAXROWS; y++) {
        struct cell tmp[MAXCOLS];
        memcpy(tmp, t->scr[y], sizeof tmp);
        memcpy(t->scr[y], t->alt[y], sizeof tmp);
        memcpy(t->alt[y], tmp, sizeof tmp);
    }
    t->altscreen = !!alt;
    t->view = 0;
    dirty_all(t);
}

static void save_cursor(struct term *t) { t->sx = t->cx; t->sy = t->cy; t->spen = t->pen; }
static void restore_cursor(struct term *t)
{
    t->pen = t->spen;
    t->cx = t->sx < t->cols ? t->sx : t->cols - 1;
    t->cy = t->sy < t->rows ? t->sy : t->rows - 1;
    t->wrapnext = 0;
    dirty_all(t);
}

static void set_mode(struct term *t, int on)
{
    for (int i = 0; i < t->npar; i++) {
        int p = t->par[i];
        if (t->priv == '?') switch (p) {
        case 1: t->appcursor = on; break;
        case 6: t->origin = on; move_to(t, 0, 0); break;
        case 7: t->autowrap = on; break;
        case 25: t->cursor_on = on; t->dirty[t->cy] = 1; break;
        case 47: case 1047: swap_screen(t, on); break;
        case 1048: if (on) save_cursor(t); else restore_cursor(t); break;
        case 1049:
            if (on) { save_cursor(t); swap_screen(t, 1);
                      for (int y = 0; y < t->rows; y++) clear_cells(t, y, 0, t->cols); }
            else { swap_screen(t, 0); restore_cursor(t); }
            break;
        case 1000: case 1002: case 1003: t->mouse = on; break;
        case 1006: t->mouse_sgr = on; break;
        case 2004: t->bracketed = on; break;
        } else if (t->priv == 0 && p == 4) t->insert = on;
    }
}

static void csi(struct term *t, char f)
{
    int *p = t->par;
    int n = p[0] ? p[0] : 1;        /* most commands default to 1 */
    char buf[32];

    if (t->inter) return;           /* DECSCUSR, DECRQM etc.: ignore */
    if (t->priv && t->priv != '?') {
        if (t->priv == '>' && f == 'c' && t->reply) t->reply("\033[>0;10;1c", 10);
        return;
    }
    if (t->priv == '?' && f != 'h' && f != 'l' && f != 'J' && f != 'K') return;

    switch (f) {
    case 'A': move_rel(t, 0, -n); break;
    case 'B': case 'e': move_rel(t, 0, n); break;
    case 'C': case 'a': move_rel(t, n, 0); break;
    case 'D': move_rel(t, -n, 0); break;
    case 'E': move_rel(t, 0, n); t->cx = 0; break;
    case 'F': move_rel(t, 0, -n); t->cx = 0; break;
    case 'G': case '`': move_to(t, n - 1, t->cy - (t->origin ? t->top : 0)); break;
    case 'd': move_to(t, t->cx, n - 1); break;
    case 'H': case 'f': move_to(t, (p[1] ? p[1] : 1) - 1, n - 1); break;
    case 'I': move_to(t, ((t->cx / 8) + n) * 8, t->cy - (t->origin ? t->top : 0)); break;
    case 'Z': move_to(t, t->cx > 0 ? ((t->cx - 1) / 8) * 8 : 0, t->cy - (t->origin ? t->top : 0)); break;
    case 'J':
        if (p[0] == 0) {
            clear_cells(t, t->cy, t->cx, t->cols);
            for (int y = t->cy + 1; y < t->rows; y++) clear_cells(t, y, 0, t->cols);
        } else if (p[0] == 1) {
            for (int y = 0; y < t->cy; y++) clear_cells(t, y, 0, t->cols);
            clear_cells(t, t->cy, 0, t->cx + 1);
        } else if (p[0] == 2) {
            for (int y = 0; y < t->rows; y++) clear_cells(t, y, 0, t->cols);
        } else if (p[0] == 3) {
            t->sb_len = 0; t->view = 0; dirty_all(t);
        }
        break;
    case 'K':
        if (p[0] == 0) clear_cells(t, t->cy, t->cx, t->cols);
        else if (p[0] == 1) clear_cells(t, t->cy, 0, t->cx + 1);
        else if (p[0] == 2) clear_cells(t, t->cy, 0, t->cols);
        break;
    case 'L': if (t->cy >= t->top && t->cy <= t->bot) scroll_down(t, t->cy, t->bot, n); break;
    case 'M': if (t->cy >= t->top && t->cy <= t->bot) {
                  int save = t->altscreen; t->altscreen = 1;   /* no scrollback push */
                  scroll_up(t, t->cy, t->bot, n); t->altscreen = save; }
              break;
    case 'S': scroll_up(t, t->top, t->bot, n); break;
    case 'T': scroll_down(t, t->top, t->bot, n); break;
    case '@': {
        if (n > t->cols - t->cx) n = t->cols - t->cx;
        memmove(&t->scr[t->cy][t->cx + n], &t->scr[t->cy][t->cx],
                sizeof(struct cell) * (t->cols - t->cx - n));
        clear_cells(t, t->cy, t->cx, t->cx + n);
        break; }
    case 'P': {
        if (n > t->cols - t->cx) n = t->cols - t->cx;
        memmove(&t->scr[t->cy][t->cx], &t->scr[t->cy][t->cx + n],
                sizeof(struct cell) * (t->cols - t->cx - n));
        clear_cells(t, t->cy, t->cols - n, t->cols);
        break; }
    case 'X': clear_cells(t, t->cy, t->cx, t->cx + n); break;
    case 'b': if (t->lastch) for (int i = 0; i < n && i < MAXCOLS * MAXROWS; i++) put_cell(t, t->lastch, 0); break;
    case 'm': sgr(t); break;
    case 'r': {
        int a = n - 1, b = (p[1] ? p[1] : t->rows) - 1;
        if (b >= t->rows) b = t->rows - 1;
        if (a < b) { t->top = a; t->bot = b; move_to(t, 0, 0); }
        break; }
    case 's': save_cursor(t); break;
    case 'u': restore_cursor(t); break;
    case 'h': set_mode(t, 1); break;
    case 'l': set_mode(t, 0); break;
    case 'n':
        if (!t->reply) break;
        if (p[0] == 5) t->reply("\033[0n", 4);
        else if (p[0] == 6) {
            int l = snprintf(buf, sizeof buf, "\033[%d;%dR", t->cy - (t->origin ? t->top : 0) + 1, t->cx + 1);
            t->reply(buf, l);
        }
        break;
    case 'c': if (t->reply && p[0] == 0) t->reply("\033[?62;22c", 9); break;
    case 'g': case 't': case 'q': default: break;
    }
}

static int b64val(int c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+' || c == '-') return 62;
    if (c == '/' || c == '_') return 63;
    return -1;
}

static void osc_done(struct term *t)
{
    t->osc[t->osclen] = 0;
    if (!strncmp(t->osc, "7770;open;", 10) && t->openurl) { t->openurl(t->osc + 10, t->osclen - 10); return; }
    if (!strncmp(t->osc, "7770;font;", 10) && t->setfont) { t->setfont(t->osc[10] == '-' ? -1 : 1); return; }
    if (!strncmp(t->osc, "7770;zoom;", 10) && t->setzoom) { t->setzoom(t->osc + 10); return; }
    if (strncmp(t->osc, "52;", 3) || !t->setclip) return;
    char *d = strchr(t->osc + 3, ';');
    if (!d || d[1] == '?') return;      /* reading the clipboard back is refused */
    d++;
    char *out = d;                       /* decode in place */
    unsigned acc = 0; int bits = 0, n = 0;
    for (char *s = d; *s; s++) {
        int v = b64val((unsigned char)*s);
        if (v < 0) continue;
        acc = acc << 6 | v; bits += 6;
        if (bits >= 8) { bits -= 8; out[n++] = (acc >> bits) & 0xFF; }
    }
    if (n > 0) t->setclip(out, n);
}

static void reset(struct term *t)
{
    int c = t->cols, r = t->rows;
    void *sb = t->sb; int h = t->sb_head, l = t->sb_len;
    void (*rp)(const char *, int) = t->reply, (*sc)(const char *, int) = t->setclip, (*ou)(const char *, int) = t->openurl;
    void (*sf)(int) = t->setfont;
    void (*sz)(const char *) = t->setzoom;
    memset(t, 0, offsetof(struct term, osc));
    t->sb = sb; t->sb_head = h; t->sb_len = l; t->reply = rp; t->setclip = sc; t->openurl = ou; t->setfont = sf; t->setzoom = sz;
    t->cols = c; t->rows = r; t->top = 0; t->bot = r - 1;
    t->cursor_on = 1; t->autowrap = 1;
    t->pen.attr = A_DEFFG | A_DEFBG; t->pen.fg = 7; t->pen.ch = ' ';
    t->spen = t->pen;
    for (int y = 0; y < MAXROWS; y++)
        for (int x = 0; x < MAXCOLS; x++) t->scr[y][x] = t->alt[y][x] = t->pen;
    dirty_all(t);
}

static void feed(struct term *t, uint32_t c)
{
    switch (t->st) {
    case S_GROUND:
    ground:
        if (c >= 0x20 && c != 0x7F) { put_char(t, c); return; }
        switch (c) {
        case '\r': t->dirty[t->cy] = 1; t->cx = 0; t->wrapnext = 0; break;
        case '\n': case 0x0B: case 0x0C: linefeed(t); break;
        case '\b': if (t->cx > 0) { t->cx--; t->dirty[t->cy] = 1; } t->wrapnext = 0; break;
        case '\t': { int x = (t->cx / 8 + 1) * 8; t->cx = x < t->cols ? x : t->cols - 1; t->dirty[t->cy] = 1; break; }
        case 0x0E: t->gsel = 1; break;
        case 0x0F: t->gsel = 0; break;
        case 0x1B: t->st = S_ESC; break;
        }
        return;
    case S_ESC:
        t->st = S_GROUND;
        switch (c) {
        case '[': t->st = S_CSI; t->npar = 0; t->priv = t->inter = 0;
                  memset(t->par, 0, sizeof t->par); memset(t->sub, 0, sizeof t->sub); break;
        case ']': t->st = S_OSC; t->osclen = 0; break;
        case 'P': case '_': case '^': case 'X': t->st = S_STR; break;
        case '(': t->st = S_CHARSET; t->inter = 0; break;
        case ')': t->st = S_CHARSET; t->inter = 1; break;
        case '*': case '+': case '#': case '%': case ' ': t->st = S_CHARSET; t->inter = 2; break;
        case '7': save_cursor(t); break;
        case '8': restore_cursor(t); break;
        case 'D': linefeed(t); break;
        case 'E': t->cx = 0; linefeed(t); break;
        case 'M': rev_linefeed(t); break;
        case 'c': reset(t); break;
        case '=': t->appkeypad = 1; break;
        case '>': t->appkeypad = 0; break;
        case 0x1B: t->st = S_ESC; break;
        }
        return;
    case S_CHARSET:
        if (t->inter < 2) t->g[(int)t->inter] = (c == '0');
        t->st = S_GROUND;
        return;
    case S_CSI:
        if (c >= '0' && c <= '9') {
            if (t->npar == 0) t->npar = 1;
            if (t->par[t->npar - 1] < 100000) t->par[t->npar - 1] = t->par[t->npar - 1] * 10 + (c - '0');
        } else if (c == ';' || c == ':') {
            if (t->npar == 0) t->npar = 1;
            if (t->npar < 16) { t->npar++; t->sub[t->npar - 1] = (c == ':'); }
        } else if (c >= 0x3C && c <= 0x3F) t->priv = c;
        else if (c >= 0x20 && c <= 0x2F) t->inter = c;
        else if (c >= 0x40 && c <= 0x7E) { t->st = S_GROUND; csi(t, c); }
        else if (c == 0x1B) t->st = S_ESC;
        else if (c < 0x20) { int s = t->st; t->st = S_GROUND; feed(t, c); if (t->st == S_GROUND) t->st = s; }
        return;
    case S_OSC:
        if (c == 7) { t->st = S_GROUND; osc_done(t); }
        else if (c == 0x1B) t->st = S_OSC_ESC;
        else if (t->osclen < (int)sizeof(t->osc) - 1 && c < 0x80) t->osc[t->osclen++] = c;
        return;
    case S_OSC_ESC:
        t->st = S_GROUND;
        osc_done(t);
        if (c != '\\') { t->st = S_ESC; feed(t, c); }
        return;
    case S_STR:
        if (c == 0x1B) t->st = S_STR_ESC;
        else if (c == 7) t->st = S_GROUND;
        return;
    case S_STR_ESC:
        if (c == '\\') t->st = S_GROUND;
        else if (c != 0x1B) t->st = S_STR;
        return;
    }
    t->st = S_GROUND;
    goto ground;
}

void term_write(struct term *t, const char *buf, int n)
{
    /* new output does not jump back down: sb_push keeps the viewed text still */
    for (int i = 0; i < n; i++) {
        unsigned char b = buf[i];
        if (t->u8left) {
            if ((b & 0xC0) == 0x80) {
                t->u8cp = t->u8cp << 6 | (b & 0x3F);
                if (--t->u8left == 0) feed(t, t->u8cp);
                continue;
            }
            t->u8left = 0;
            feed(t, 0xFFFD);
        }
        if (b < 0x80) feed(t, b);
        else if ((b & 0xE0) == 0xC0) { t->u8cp = b & 0x1F; t->u8left = 1; }
        else if ((b & 0xF0) == 0xE0) { t->u8cp = b & 0x0F; t->u8left = 2; }
        else if ((b & 0xF8) == 0xF0) { t->u8cp = b & 0x07; t->u8left = 3; }
        else feed(t, 0xFFFD);
    }
}

void term_init(struct term *t, int cols, int rows)
{
    /* t is static (already zero); avoid touching the big OSC buffer */
    t->sb = calloc(SCROLLBACK, sizeof(struct cell) * MAXCOLS);
    t->cols = cols; t->rows = rows;
    reset(t);
}

void term_resize(struct term *t, int cols, int rows)
{
    if (cols > MAXCOLS) cols = MAXCOLS;
    if (rows > MAXROWS) rows = MAXROWS;
    if (cols == t->cols && rows == t->rows) return;
    struct cell b = { ' ', 7, 0, A_DEFFG | A_DEFBG };
    /* cells outside the old size may hold stale text from an earlier size */
    for (int y = 0; y < MAXROWS; y++)
        for (int x = 0; x < MAXCOLS; x++)
            if (y >= t->rows || x >= t->cols) t->scr[y][x] = t->alt[y][x] = b;
    /* keep the cursor line visible: push surplus top lines into scrollback */
    if (!t->altscreen && t->cy >= rows) {
        int n = t->cy - rows + 1;
        for (int i = 0; i < n; i++) sb_push(t, t->scr[i]);
        memmove(t->scr[0], t->scr[n], sizeof(t->scr[0]) * (MAXROWS - n));
        for (int y = MAXROWS - n; y < MAXROWS; y++)
            for (int x = 0; x < MAXCOLS; x++) t->scr[y][x] = b;
        t->cy -= n;
        t->sy = t->sy >= n ? t->sy - n : 0;
    }
    t->cols = cols; t->rows = rows;
    t->top = 0; t->bot = rows - 1;
    if (t->cx >= cols) t->cx = cols - 1;
    if (t->cy >= rows) t->cy = rows - 1;
    t->wrapnext = 0; t->view = 0;
    dirty_all(t);
}

void term_scroll_view(struct term *t, int delta)
{
    int v = t->view + delta;
    if (t->altscreen) v = 0;
    if (v > t->sb_len) v = t->sb_len;
    if (v < 0) v = 0;
    if (v != t->view) { t->view = v; dirty_all(t); }
}

const struct cell *term_row(struct term *t, int y)
{
    int i = y - t->view;
    if (i >= 0) return t->scr[i];
    /* i = -1 is the newest scrollback line */
    return t->sb[((t->sb_head + i) % SCROLLBACK + SCROLLBACK) % SCROLLBACK];
}
