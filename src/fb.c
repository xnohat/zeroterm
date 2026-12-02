/* RGB565 framebuffer output. Also accepts a plain file (off-screen testing). */
#include <fcntl.h>
#include <linux/fb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>
#include "zt.h"

int fb_w = 320, fb_h = 170;
static uint16_t *fbp;
static int stride = 320;    /* pixels per line */
uint16_t zt_pal[256];

uint16_t rgb565(int r, int g, int b) { return (r >> 3) << 11 | (g >> 2) << 5 | (b >> 3); }

void fb_pal_init(void)
{
    static const uint8_t base[16][3] = {
        {0, 0, 0}, {205, 49, 49}, {13, 188, 121}, {229, 229, 16}, {59, 120, 255}, {188, 63, 188},
        {17, 168, 205}, {204, 204, 204}, {102, 102, 102}, {241, 76, 76}, {35, 209, 139},
        {245, 245, 67}, {90, 150, 255}, {214, 112, 214}, {41, 184, 219}, {255, 255, 255} };
    static const uint8_t lv[6] = {0, 95, 135, 175, 215, 255};
    for (int i = 0; i < 16; i++) zt_pal[i] = rgb565(base[i][0], base[i][1], base[i][2]);
    for (int i = 0; i < 216; i++) zt_pal[16 + i] = rgb565(lv[i / 36], lv[i / 6 % 6], lv[i % 6]);
    for (int i = 0; i < 24; i++) zt_pal[232 + i] = rgb565(8 + i * 10, 8 + i * 10, 8 + i * 10);
}

int fb_open(const char *path)
{
    struct fb_var_screeninfo v;
    struct fb_fix_screeninfo f;
    size_t len;
    int fd = open(path, O_RDWR | O_CLOEXEC);
    if (fd < 0) fd = open(path, O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (fd < 0) { perror(path); return -1; }
    if (ioctl(fd, FBIOGET_VSCREENINFO, &v) == 0 && ioctl(fd, FBIOGET_FSCREENINFO, &f) == 0) {
        if (v.bits_per_pixel != 16) {
            fprintf(stderr, "zeroterm: %s is %d bpp, need 16\n", path, v.bits_per_pixel);
            return -1;
        }
        fb_w = v.xres; fb_h = v.yres; stride = f.line_length / 2;
        len = (size_t)f.line_length * v.yres;
    } else {
        len = (size_t)fb_w * fb_h * 2;
        if (ftruncate(fd, len) < 0) { perror(path); return -1; }
    }
    fbp = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if (fbp == MAP_FAILED) { perror("mmap fb"); return -1; }
    return 0;
}

void fb_fill(int x, int y, int w, int h, uint16_t c)
{
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > fb_w) w = fb_w - x;
    if (y + h > fb_h) h = fb_h - y;
    for (int j = 0; j < h; j++) {
        uint16_t *p = fbp + (size_t)(y + j) * stride + x;
        for (int i = 0; i < w; i++) p[i] = c;
    }
}

static const uint8_t *glyph(const struct font *f, uint32_t ch)
{
    int lo = 0, hi = f->n - 1, gs = ((f->w + 7) / 8) * f->h;
    while (lo <= hi) {
        int m = (lo + hi) / 2;
        if (f->cp[m] == ch) return f->bm + (size_t)m * gs;
        if (f->cp[m] < ch) lo = m + 1; else hi = m - 1;
    }
    return NULL;
}

/* Double-width glyph files (tools/mkwide.py), mapped on first use. Sizes with
 * no file of their own reuse the half-height file and double every pixel. */
struct wide { int w, h, tried, gw, gh, n, scale; const uint16_t *cp; const uint8_t *bm; };
static struct wide wides[8];

static int wide_map(struct wide *wd, int gw, int gh, int scale)
{
    static const char *const dirs[] = { NULL, "/usr/share/zeroterm", "data" };
    for (unsigned i = 0; i < sizeof dirs / sizeof dirs[0]; i++) {
        const char *d = i ? dirs[i] : getenv("ZEROTERM_DATA");
        char p[300];
        struct stat st;
        if (!d) continue;
        snprintf(p, sizeof p, "%s/wide-%dx%d.bin", d, gw, gh);
        int fd = open(p, O_RDONLY | O_CLOEXEC);
        if (fd < 0) continue;
        const uint8_t *m = fstat(fd, &st) == 0 && st.st_size > 8
                         ? mmap(NULL, st.st_size, PROT_READ, MAP_PRIVATE, fd, 0) : MAP_FAILED;
        close(fd);
        if (m == MAP_FAILED) continue;
        int n = m[6] | m[7] << 8;
        if (memcmp(m, "ZTW1", 4) || m[4] != gw || m[5] != gh ||
            (size_t)st.st_size < 8 + (size_t)n * (2 + (size_t)((gw + 7) / 8) * gh)) {
            munmap((void *)m, st.st_size);
            continue;
        }
        wd->gw = gw; wd->gh = gh; wd->n = n; wd->scale = scale;
        wd->cp = (const uint16_t *)(m + 8);
        wd->bm = m + 8 + (size_t)n * 2;
        return 1;
    }
    return 0;
}

static const uint8_t *wide_glyph(const struct font *f, uint32_t ch, struct wide **out)
{
    struct wide *wd = NULL;
    for (int i = 0; i < 8 && !wd; i++)
        if (!wides[i].w || (wides[i].w == f->w && wides[i].h == f->h)) wd = &wides[i];
    if (!wd) return NULL;
    if (!wd->tried) {
        wd->w = f->w; wd->h = f->h; wd->tried = 1;
        if (!wide_map(wd, f->w * 2, f->h, 1) && f->h % 2 == 0) wide_map(wd, f->w, f->h / 2, 2);
    }
    *out = wd;
    int lo = 0, hi = wd->n - 1;
    while (lo <= hi) {
        int m = (lo + hi) / 2;
        if (wd->cp[m] == ch) return wd->bm + (size_t)m * ((wd->gw + 7) / 8) * wd->gh;
        if (wd->cp[m] < ch) lo = m + 1; else hi = m - 1;
    }
    return NULL;
}

static void narrow_glyph(const struct font *f, int x, int y, uint32_t ch, uint16_t fg, uint16_t bg)
{
    const uint8_t *g = ch <= 0x20 ? NULL : glyph(f, ch);
    int bpr = (f->w + 7) / 8;
    if (!g && ch > 0x20) g = glyph(f, 0xFFFD);
    if (x < 0 || y < 0 || x + f->w > fb_w || y + f->h > fb_h) return;
    for (int r = 0; r < f->h; r++) {
        uint16_t *p = fbp + (size_t)(y + r) * stride + x;
        for (int i = 0; i < f->w; i++)
            p[i] = (g && (g[r * bpr + (i >> 3)] & (0x80 >> (i & 7)))) ? fg : bg;
    }
}

void fb_style(int x, int y, int w, int h, uint16_t fg, uint16_t bg, int bold, int italic)
{
    if (x < 0 || y < 0 || x + w > fb_w || y + h > fb_h) return;
    for (int r = 0; r < h; r++) {
        uint16_t *p = fbp + (size_t)(y + r) * stride + x;
        if (bold)       /* smear one pixel to the right */
            for (int i = w - 1; i > 0; i--) if (p[i - 1] == fg) p[i] = fg;
        if (italic && r < h * 2 / 5) {     /* lean: top rows one pixel right */
            for (int i = w - 1; i > 0; i--) p[i] = p[i - 1];
            p[0] = bg;
        }
    }
}

int fb_glyph(const struct font *f, int x, int y, uint32_t ch, uint16_t fg, uint16_t bg)
{
    if (ch >= EMO_LO && ch <= EMO_HI) ch = ch - EMO_LO + EMO_CELL;
    if (zt_wide(ch) || zt_emo_cell(ch)) {
        struct wide *wd = NULL;
        const uint8_t *g = wide_glyph(f, ch, &wd);
        if (x < 0 || y < 0 || x + 2 * f->w > fb_w || y + f->h > fb_h) return 2;
        if (!g) {   /* no double-width bitmap: centre the narrow glyph (or U+FFFD) */
            fb_fill(x, y, 2 * f->w, f->h, bg);
            if (ch != 0x3000) narrow_glyph(f, x + f->w / 2, y, ch, fg, bg);
            return 2;
        }
        int bpr = (wd->gw + 7) / 8, sc = wd->scale;
        for (int r = 0; r < f->h; r++) {
            uint16_t *p = fbp + (size_t)(y + r) * stride + x;
            const uint8_t *row = g + (r / sc) * bpr;
            for (int i = 0; i < 2 * f->w; i++) {
                int s = i / sc;
                p[i] = (row[s >> 3] & (0x80 >> (s & 7))) ? fg : bg;
            }
        }
        return 2;
    }
    narrow_glyph(f, x, y, ch, fg, bg);
    return 1;
}

int fb_text(const struct font *f, int x, int y, const char *s, uint16_t fg, uint16_t bg)
{
    while (*s) {
        uint32_t c = (unsigned char)*s++;
        int n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
        if (n) c &= 0x3F >> n;
        while (n-- && (*s & 0xC0) == 0x80) c = c << 6 | (*s++ & 0x3F);
        x += f->w * fb_glyph(f, x, y, c, fg, bg);
    }
    return x;
}
