/* zeroterm - tiny framebuffer terminal for the M5 CardputerZero (320x170). */
#ifndef ZT_H
#define ZT_H
#include <stdint.h>
#include <stddef.h>

#define MAXCOLS 64          /* 320 / 5 */
#define MAXROWS 18          /* 170 / 9 */
#define SCROLLBACK 600      /* lines kept above the screen */
#define CLIP_MAX (256 * 1024)
#define CLIP_KEEP 30        /* history entries kept on disk */

/* ---- fonts (src/fonts.c, generated) ---- */
struct font {
    const char *name;
    uint8_t w, h;
    uint16_t n;
    const uint16_t *cp;     /* sorted code points */
    const uint8_t *bm;      /* n * h * ((w+7)/8) bytes, MSB = left pixel */
};
extern const struct font zt_fonts[];
extern const int zt_nfonts;

/* ---- terminal emulator (term.c) ---- */
/* A_WIDE: left half of a double-width character; A_WCONT: its right half */
enum { A_BOLD = 1, A_UNDER = 2, A_REV = 4, A_DEFFG = 8, A_DEFBG = 16, A_DIM = 32, A_WIDE = 64, A_WCONT = 128,
       A_ITALIC = 256, A_STRIKE = 512 };
struct cell { uint16_t ch; uint8_t fg, bg; uint16_t attr; };

/* Emoji U+1F300..U+1FAFF live in 16-bit cells as U+E000..U+E7FF (private use
 * code points from programs are stored as U+FFFD, so the range is free). */
#define EMO_LO 0x1F300
#define EMO_HI 0x1FAFF
#define EMO_CELL 0xE000
static inline int zt_emo_cell(uint32_t c) { return c >= EMO_CELL && c <= EMO_CELL + (EMO_HI - EMO_LO); }
static inline uint32_t zt_cell_cp(uint32_t c) { return zt_emo_cell(c) ? c - EMO_CELL + EMO_LO : c; }
static inline int zt_utf8(uint32_t c, char *o)
{
    if (c < 0x80) { o[0] = c; return 1; }
    if (c < 0x800) { o[0] = 0xC0 | c >> 6; o[1] = 0x80 | (c & 0x3F); return 2; }
    if (c < 0x10000) { o[0] = 0xE0 | c >> 12; o[1] = 0x80 | (c >> 6 & 0x3F); o[2] = 0x80 | (c & 0x3F); return 3; }
    o[0] = 0xF0 | c >> 18; o[1] = 0x80 | (c >> 12 & 0x3F); o[2] = 0x80 | (c >> 6 & 0x3F); o[3] = 0x80 | (c & 0x3F);
    return 4;
}

struct term {
    int cols, rows;
    int cx, cy;                 /* cursor */
    int top, bot;               /* scroll region, inclusive */
    int wrapnext, cursor_on, altscreen, insert, origin, autowrap;
    int appcursor, appkeypad, bracketed;
    int mouse, mouse_sgr;       /* app asked for mouse reports (1000/1002/1003, 1006) */
    struct cell pen;
    int sx, sy; struct cell spen;   /* saved cursor */
    int g[2], gsel;             /* charsets: 0 = ASCII, 1 = DEC graphics */
    struct cell scr[MAXROWS][MAXCOLS];
    struct cell alt[MAXROWS][MAXCOLS];
    struct cell (*sb)[MAXCOLS]; /* scrollback ring */
    int sb_head, sb_len;        /* next write slot, used lines */
    int view;                   /* lines scrolled back (0 = live) */
    uint8_t dirty[MAXROWS];
    int alldirty;
    /* parser */
    int st; uint32_t u8cp; int u8left;
    int par[16]; uint8_t sub[16]; int npar; char priv, inter;
    char osc[CLIP_MAX / 3 * 4 + 64]; int osclen;
    uint16_t lastch;
    void (*reply)(const char *, int);       /* bytes back to the pty */
    void (*setclip)(const char *, int);     /* OSC 52 */
    void (*openurl)(const char *, int);     /* OSC 7770;open;URL (sent by ztopen) */
    void (*setfont)(int);                    /* OSC 7770;font;+ / - (text size, e.g. from zedit) */
    void (*setzoom)(const char *);           /* OSC 7770;zoom;TOP;BOTTOM;STEPS or 7770;zoom;off */
    long nlines;                /* lines ever pushed to scrollback: nlines + y is a stable line id */
};
void term_init(struct term *t, int cols, int rows);
void term_resize(struct term *t, int cols, int rows);
void term_write(struct term *t, const char *buf, int n);
void term_scroll_view(struct term *t, int delta);
int zt_wide(uint32_t cp);               /* occupies two cells */
/* row y of the current view (view offset applied) */
const struct cell *term_row(struct term *t, int y);

/* ---- framebuffer (fb.c) ---- */
extern int fb_w, fb_h;
int fb_open(const char *path);
void fb_fill(int x, int y, int w, int h, uint16_t c);
/* draws one character, returns the number of cells it used (1 or 2) */
int fb_glyph(const struct font *f, int x, int y, uint32_t ch, uint16_t fg, uint16_t bg);
int fb_text(const struct font *f, int x, int y, const char *utf8, uint16_t fg, uint16_t bg);
/* fake bold / italic on a cell already drawn with fg on bg */
void fb_style(int x, int y, int w, int h, uint16_t fg, uint16_t bg, int bold, int italic);
uint16_t rgb565(int r, int g, int b);
extern uint16_t zt_pal[256];
void fb_pal_init(void);

/* ---- keyboard (input.c) ---- */
enum {
    K_NONE = 0, K_UP = 0x10000, K_DOWN, K_LEFT, K_RIGHT, K_HOME, K_END, K_PGUP, K_PGDN,
    K_INS, K_DEL, K_F1, K_F12 = K_F1 + 11, K_HELP, K_SHOT, K_BRUP, K_BRDN, K_VOLUP, K_VOLDN, K_MUTE,
    K_VNOFF, K_VNTELEX, K_VNVNI    /* vnimed state changes */
};
enum { M_SHIFT = 1, M_CTRL = 2, M_ALT = 4 };
struct keyev { int key; int mods; };    /* key: unicode char or K_* */
void input_init(const char *extra);
int input_fds(int *fds, int max);
/* reads events from fd; returns number of decoded keys in out */
int input_read(int fd, struct keyev *out, int max);
/* software auto-repeat: ms until next repeat (-1 none); input_repeat emits it */
int input_repeat_due(void);
int input_repeat(struct keyev *out);
void input_rescan(void);
int input_sticky(void);                 /* latched M_* bits, <<4 when locked */
void input_reset(void);                 /* drop queued events and modifier state */
int input_vnimed(void);                 /* the system-wide input method (vnimed) is running */

/* ---- clipboard (clip.c) ---- */
int clip_add(const char *data, int len);            /* new current entry */
char *clip_get(int id, int *len);                   /* id 0 = current; malloc'd */
int clip_list(int *ids, int max);                   /* newest first */
int clip_del(int id);
int clip_use(int id);                               /* promote to current */

/* ---- QR (qr.c) ---- */
/* returns module count (0 on failure); m[y*n+x] != 0 means dark; caller frees */
int qr_encode(const char *text, uint8_t **m);

/* ---- http (http.c) ---- */
extern int http_port;
extern char http_token[12];
extern long http_last_ms;
int http_start(int port);
void http_stop(void);
int http_running(void);
int http_url(char *buf, int n);         /* 0 when there is no network */
int http_fds(int *fds, short *events, int max);
void http_handle(int fd, short revents);
void http_type(const char *s, int n);   /* implemented in main.c: paste into the pty */
const char *zt_lang(void);              /* main.c: "en", "vi", "zh", "ja", "ko" */

long now_ms(void);
#endif
