/* x90c author. (to)dall.
 *   sudo apt install libfreetype-dev fonts-nanum pkg-config
 *   ./bgr_mgraph 4
 *   
 */
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <linux/kd.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <termios.h>
#include <unistd.h>
#include <ft2build.h>
#include <time.h>
#include "./fse.c"
#include "./strtoo.c"
#include FT_FREETYPE_H
#define SCR_WIDTH  1024
#define SCR_HEIGHT  768
#define LONG_BITS (8 * sizeof(long))
#define NLONGS(x) (((x) + LONG_BITS - 1) / LONG_BITS)
typedef struct {
int fd;
unsigned char *mem;
unsigned int size;
struct fb_var_screeninfo vi;
struct fb_fix_screeninfo fi;
} FB;
static FB fb = { .fd = -1, .mem = NULL };
typedef struct {
FB *fb;
FT_Library lib;
FT_Face face;
int line_height;
int ascender;
unsigned char fg[3], bg[3];
int ready;
} Text;
static Text text;
/*proto types*/
static int put_bmp_file(const char *filename, int x, int y, int width, int height);
static int fb_open(FB *fb, const char *dev);
static void fb_close(FB *fb);
static unsigned int fb_pack(const FB *fb, unsigned char r, unsigned char g, unsigned char b);
static inline unsigned char *fb_ptr(const FB *fb, int x, int y);
static void fb_putpixel(FB *fb, int x, int y, unsigned int px);
static unsigned long fb_getpixel(const FB *fb, int x, int y);
static void fb_rect(FB *fb, int x0, int y0, int w, int h, unsigned char r, unsigned char g, unsigned char b);
static void fb_fill(FB *fb, unsigned char r, unsigned char g, unsigned char b);
static int utf8_next(const unsigned char *s, unsigned int *cp);
static int text_init(Text *t, FB *fb, const char *font_path, int px_size);
static void text_done(Text *t);
static void text_color(Text *t, unsigned char fr, unsigned char fg, unsigned char fbcolor, unsigned char br, unsigned char bg, unsigned char bb);
static void draw_bitmap(Text *t, const FT_Bitmap *bm, int x, int y);
static int text_draw(Text *t, int x0, int y, const char *utf8);
static void cursor_show(int x, int y);
static void cursor_hide(void);
static int find_mouse();
static void cleanup(int sig);
static const char *find_font(void);
static void draw_status(int mx, int my, int l, int r, int m);
static int is_number(const char *s);
unsigned char to8(unsigned int pixel, const struct fb_bitfield *bf);
int capture_screen(const char *fbdev, const char *out_path);
int put_bmp_file(const char *filename, int x, int y, int width, int height);
/* framebuffer, FREETYPE font */
static int fb_open(FB *fb, const char *dev){
fb->fd = open(dev, O_RDWR);
ioctl(fb->fd, FBIOGET_VSCREENINFO, &fb->vi);
ioctl(fb->fd, FBIOGET_FSCREENINFO, &fb->fi);
fb->vi.xres = fb->vi.xres_virtual = SCR_WIDTH;
fb->vi.yres = fb->vi.yres_virtual = SCR_HEIGHT;
fb->vi.bits_per_pixel = 32;
fb->vi.xoffset = fb->vi.yoffset = 0;
ioctl(fb->fd, FBIOGET_VSCREENINFO, &fb->vi);
ioctl(fb->fd, FBIOGET_FSCREENINFO, &fb->fi);
fb->size = fb->fi.smem_len;
fb->mem = mmap(NULL, fb->size, PROT_READ | PROT_WRITE, MAP_SHARED, fb->fd, 0);
}
static void fb_close(FB *fb){
if (fb->mem) { munmap(fb->mem, fb->size); fb->mem = NULL; }
if (fb->fd >= 0) { close(fb->fd); fb->fd = -1; }
}
static unsigned int fb_pack(const FB *fb, unsigned char r, unsigned char g, unsigned char b){
const struct fb_var_screeninfo *v = &fb->vi;
return ((unsigned int)(r >> (8 - v->red.length))   << v->red.offset)   |
((unsigned int)(g >> (8 - v->green.length)) << v->green.offset) |
((unsigned int)(b >> (8 - v->blue.length))  << v->blue.offset);
}
static inline unsigned char *fb_ptr(const FB *fb, int x, int y){
return fb->mem + (size_t)(y + fb->vi.yoffset) * fb->fi.line_length +
(size_t)(x + fb->vi.xoffset) * (fb->vi.bits_per_pixel / 8);
}
static void fb_putpixel(FB *fb, int x, int y, unsigned int px){
if (x < 0 || y < 0 || x >= (int)fb->vi.xres || y >= (int)fb->vi.yres)
return;
unsigned char* p = fb_ptr(fb, x, y);
switch (fb->vi.bits_per_pixel) {
case 16: *(unsigned short *)p = (unsigned short)px; break;
case 24: p[0] = px & 0xff; p[1] = (px >> 8) & 0xff; p[2] = (px >> 16) & 0xff; break;
case 32: *(unsigned int *)p = px; break;
}
}
static unsigned long fb_getpixel(const FB *fb, int x, int y){
if (x < 0 || y < 0 || x >= (int)fb->vi.xres || y >= (int)fb->vi.yres)
return 0;
const unsigned char *p = fb_ptr(fb, x, y);
switch (fb->vi.bits_per_pixel) {
case 16: return *(const uint16_t *)p;
case 24: return p[0] | (p[1] << 8) | (p[2] << 16);
default: return *(const uint32_t *)p;
}
}
static void fb_rect(FB *fb, int x0, int y0, int w, int h, 
unsigned char r, unsigned char g, unsigned char b){
unsigned int px = fb_pack(fb, r, g, b);
for (int y = y0; y < y0 + h; y++)
for (int x = x0; x < x0 + w; x++)
fb_putpixel(fb, x, y, px);
}
static void fb_fill(FB *fb, unsigned char r, unsigned char g, unsigned char b){
fb_rect(fb, 0, 0, fb->vi.xres, fb->vi.yres, r, g, b);
}
static int utf8_next(const unsigned char *s, unsigned int *cp){
if (s[0] < 0x80) { *cp = s[0]; return 1; }
if ((s[0] & 0xE0) == 0xC0 && (s[1] & 0xC0) == 0x80) {
*cp = ((s[0] & 0x1F) << 6) | (s[1] & 0x3F);
return 2;
}
if ((s[0] & 0xF0) == 0xE0 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80) {
*cp = ((s[0] & 0x0F) << 12) | ((s[1] & 0x3F) << 6) | (s[2] & 0x3F);
return 3;
}
if ((s[0] & 0xF8) == 0xF0 && (s[1] & 0xC0) == 0x80 &&
(s[2] & 0xC0) == 0x80 && (s[3] & 0xC0) == 0x80) {
*cp = ((s[0] & 0x07) << 18) | ((s[1] & 0x3F) << 12) |
((s[2] & 0x3F) << 6) | (s[3] & 0x3F);
return 4;
}
*cp = 0xFFFD;
return 1;
}
static int text_init(Text *t, FB *fb, const char *font_path, int px_size){
t->fb = fb;
t->ready = 0;
FT_Init_FreeType(&t->lib);
FT_New_Face(t->lib, font_path, 0, &t->face);
FT_Select_Charmap(t->face, FT_ENCODING_UNICODE);
FT_Set_Pixel_Sizes(t->face, 0, px_size);
t->line_height = (int)(t->face->size->metrics.height >> 6);
t->ascender    = (int)(t->face->size->metrics.ascender >> 6);
if (t->line_height < px_size) t->line_height = px_size + px_size / 4;
t->fg[0] = t->fg[1] = t->fg[2] = 255;
t->bg[0] = t->bg[1] = t->bg[2] = 0;
t->ready = 1;
return 0;
}
static void text_done(Text *t){
if (!t->ready) return;
FT_Done_Face(t->face);
FT_Done_FreeType(t->lib);
t->ready = 0;
}
static void text_color(Text *t, unsigned char fr, unsigned char fg, unsigned char fbcolor,
                     unsigned char br, unsigned char bg, unsigned char bb){
t->fg[0] = fr; t->fg[1] = fg; t->fg[2] = fbcolor;
t->bg[0] = br; t->bg[1] = bg; t->bg[2] = bb;
}
static void draw_bitmap(Text *t, const FT_Bitmap *bm, int x, int y){
for (unsigned row = 0; row < bm->rows; row++) {
for (unsigned col = 0; col < bm->width; col++) {
unsigned int a;
if (bm->pixel_mode == FT_PIXEL_MODE_GRAY)
a = bm->buffer[row * bm->pitch + col];
else if (bm->pixel_mode == FT_PIXEL_MODE_MONO)
a = (bm->buffer[row * bm->pitch + (col >> 3)] & (0x80 >> (col & 7))) ? 255 : 0;
else
continue;
if (!a) continue;
unsigned char r = (t->fg[0] * a + t->bg[0] * (255 - a)) / 255;
unsigned char g = (t->fg[1] * a + t->bg[1] * (255 - a)) / 255;
unsigned char b = (t->fg[2] * a + t->bg[2] * (255 - a)) / 255;
fb_putpixel(t->fb, x + col, y + row, fb_pack(t->fb, r, g, b));
}
}
}
static int text_draw(Text *t, int x0, int y, const char *utf8){
const unsigned char *s = (const unsigned char *)utf8;
int x = x0;
while (*s) {
unsigned int cp;
s += utf8_next(s, &cp);
if (cp == '\n') { x = x0; y += t->line_height; continue; }
if (cp == '\r') { x = x0; continue; }
if (cp == '\t') { x += 4 * (int)(t->face->size->metrics.max_advance >> 6) / 2; continue; }
FT_UInt gi = FT_Get_Char_Index(t->face, cp);
if (FT_Load_Glyph(t->face, gi, FT_LOAD_RENDER | FT_LOAD_TARGET_NORMAL))
continue;
FT_GlyphSlot g = t->face->glyph;
int adv = (int)(g->advance.x >> 6);
if (x + adv > (int)t->fb->vi.xres) {
x = x0;
y += t->line_height;
}
draw_bitmap(t, &g->bitmap, x + g->bitmap_left,
y + t->ascender - g->bitmap_top);
x += adv;
}
return y + t->line_height;
}
#define MCW 14
#define MCH 16 
static const unsigned char cursor[MCH][MCW] = {
{1,0,0,0,0,0,0,0,0,0,0,0,0,0},
{1,1,0,0,0,0,0,0,0,0,0,0,0,0},
{1,1,1,0,0,0,0,0,0,0,0,0,0,0},
{1,1,1,1,0,0,0,0,0,0,0,0,0,0},
{1,1,1,1,1,0,0,0,0,0,0,0,0,0},
{1,1,1,1,1,1,0,0,0,0,0,0,0,0},
{1,1,1,1,1,1,1,0,0,0,0,0,0,0},
{1,1,1,1,1,1,1,1,0,0,0,0,0,0},
{1,1,1,1,1,1,1,1,1,0,0,0,0,0},
{1,1,1,1,1,1,1,1,1,1,0,0,0,0},
{1,1,1,1,1,1,1,1,1,1,1,0,0,0},
{1,1,1,1,1,1,0,0,0,0,0,0,0,0},
{1,1,1,0,1,1,1,0,0,0,0,0,0,0},
{1,1,0,0,0,1,1,1,0,0,0,0,0,0},
{1,0,0,0,0,0,1,1,0,0,0,0,0,0},
{0,0,0,0,0,0,0,1,1,0,0,0,0,0}
};
static unsigned int bg_buf[MCW * MCH];
static int cursor_visible = 0;
static int cur_x, cur_y;
static void cursor_show(int x, int y){
for (int cy = 0; cy < MCH; cy++)
for (int cx = 0; cx < MCW; cx++)
bg_buf[cy * MCW + cx] = fb_getpixel(&fb, x + cx, y + cy);
unsigned int red = fb_pack(&fb, 255, 0, 0);
for (int cy = 0; cy < MCH; cy++)
for (int cx = 0; cx < MCW; cx++)
if (cursor[cy][cx]) fb_putpixel(&fb, x + cx, y + cy, red);
cur_x = x; cur_y = y;
cursor_visible = 1;
}
static void cursor_hide(void){
if (!cursor_visible) return;
for (int cy = 0; cy < MCH; cy++)
for (int cx = 0; cx < MCW; cx++)
fb_putpixel(&fb, cur_x + cx, cur_y + cy, bg_buf[cy * MCW + cx]);
cursor_visible = 0;
}
static int ttyfd = -1, mouse_fd = -1;
static struct termios oldt;
static struct input_absinfo absx, absy;
static int term_saved = 0;
static int is_abs = 0;
static int test_bit(int bit, const unsigned long *a)
{
return (a[bit / LONG_BITS] >> (bit % LONG_BITS)) & 1;
}
static int find_mouse(){
int best_fd = -1, best_abs = 0;
char path[64];
for (int i = 0; i < 32; i++) {
snprintf(path, sizeof(path), "/dev/input/event%d", i);
int fd = open(path, O_RDONLY | O_NONBLOCK);
if (fd < 0) continue;
unsigned long ev[NLONGS(EV_MAX + 1)]   = {0};
unsigned long ab[NLONGS(ABS_MAX + 1)]  = {0};
unsigned long rl[NLONGS(REL_MAX + 1)]  = {0};
unsigned long ky[NLONGS(KEY_MAX + 1)]  = {0};
char name[128] = "?";
ioctl(fd, EVIOCGNAME(sizeof(name)), name);
ioctl(fd, EVIOCGBIT(0, sizeof(ev)), ev);
ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(ab)), ab);
ioctl(fd, EVIOCGBIT(EV_REL, sizeof(rl)), rl);
ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(ky)), ky);
int has_btn = test_bit(BTN_LEFT, ky) || test_bit(BTN_TOUCH, ky);
int abs_ok  = test_bit(EV_ABS, ev) && test_bit(ABS_X, ab) &&
test_bit(ABS_Y, ab) && has_btn;
int rel_ok  = test_bit(EV_REL, ev) && test_bit(REL_X, rl) &&
test_bit(REL_Y, rl) && test_bit(BTN_LEFT, ky);
int take = 0;
if (abs_ok && !best_abs) take = 1;
else if (rel_ok && best_fd < 0) take = 1;
if (take) {
if (best_fd >= 0) close(best_fd);
best_fd = fd;
best_abs = abs_ok;
if (abs_ok) {
ioctl(fd, EVIOCGABS(ABS_X), &absx);
ioctl(fd, EVIOCGABS(ABS_Y), &absy);
}
} else {
close(fd);
}
}
is_abs = best_abs;
return best_fd;
}
static void cleanup(int sig){
(void)sig;
if (ttyfd >= 0) { ioctl(ttyfd, KDSETMODE, KD_TEXT); close(ttyfd); ttyfd = -1; }
text_done(&text);
fb_close(&fb);
if (mouse_fd >= 0) close(mouse_fd);
if (term_saved) tcsetattr(STDIN_FILENO, TCSANOW, &oldt);
exit(0);
}
static const char *default_fonts[] = {
"/usr/share/fonts/truetype/nanum/NanumGothic.ttf",
"/usr/share/fonts/truetype/nanum/NanumBarunGothic.ttf",
"/usr/share/fonts/nanum/NanumGothic.ttf",
"/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
"/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
"/usr/share/fonts/truetype/unifont/unifont.ttf",
NULL
};
static const char *find_font(void)
{
for (int i = 0; default_fonts[i]; i++)
if (access(default_fonts[i], R_OK) == 0)
return default_fonts[i];
return NULL;
}
#define BG_R 16
#define BG_G 24
#define BG_B 48
static void draw_status(int mx, int my, int l, int r, int m){
char buf[96];
int h = text.line_height + 10;
int y0 = (int)fb.vi.yres - h;
cursor_hide();
fb_rect(&fb, 0, y0, fb.vi.xres, h, BG_R, BG_G, BG_B);
text_color(&text, 255, 220, 120, BG_R, BG_G, BG_B);
snprintf(buf, sizeof(buf), "X=%4d Y=%4d  L=%d R=%d M=%d", mx, my, l, r, m);
text_draw(&text, 20, y0 + 5, buf);
cursor_show(mx, my);
}
static int is_number(const char *s){
if (!s || !*s) return 0;
for (; *s; s++) if (*s < '0' || *s > '9') return 0;
return 1;
}
int main(int argc, char **argv){
struct termios newt;
const char *font = NULL;
const char *dev  = "/dev/fb0";
int size = 24;
int sw, sh;
int y = 0;
int mx, my;
int left = 0, right = 0, middle = 0;
int x = atoi(argv[1]);
int button2, button3;
button2 = button3 = 0;
if (!font) font = find_font();
if (size < 8) size = 16;
signal(SIGINT, cleanup);
signal(SIGTERM, cleanup);
fb_open(&fb, dev);
text_init(&text, &fb, font, size);
sw = (int)fb.vi.xres;
sh = (int)fb.vi.yres;
mx = sw / 2;
my = sh / 2;
mouse_fd = find_mouse();
if (mouse_fd < 0) fprintf(stderr, "mouse error fail\n");
else if (is_abs) printf("abs_is  X[%d..%d] Y[%d..%d]\n",
absx.minimum, absx.maximum, absy.minimum, absy.maximum);
else printf("no mouse\n");
printf("font %s (%dpx)\n", font, size);
fflush(stdout);
if (tcgetattr(STDIN_FILENO, &oldt) == 0) {
term_saved = 1;
newt = oldt;
newt.c_lflag &= ~(ICANON | ECHO);
tcsetattr(STDIN_FILENO, TCSANOW, &newt);
}
ttyfd = open("/dev/tty1", O_RDWR);
if (ttyfd < 0) ttyfd = open("/dev/tty", O_RDWR);
if (ttyfd >= 0) ioctl(ttyfd, KDSETMODE, KD_GRAPHICS); // GRAPHIC MODE CHANG.
fb_fill(&fb, BG_R, BG_G, BG_B);
y = 20;
text_color(&text, 255, 255, 255, BG_R, BG_G, BG_B);
y = text_draw(&text, 20, y, "한국인 개발자 해커 정경주님의 쇼. korean hacker programmer. :)\n");
if (x == 1) {
if(strcmp(argv[2], "run") == 0 && strcmp(argv[3], "camchat") == 0){
system("/tera/cc2/legacy/app/app_camchat server 12345");
system("pkill -9 app_camchat");
}
}
if (x == 2) y = text_draw(&text, 20, y+20, "Test texts internet world\n");
if (x == 3) y = text_draw(&text, 20, y+30, "TTEEE\n");
if (x == 4){
int i = 0;
char str[6][128];
int ca_id[6], ca_layer[6];
char ca_str[6][32];
char str2[6][32];
char unpack_str[6][128];
load_cache();
for(i = 0; i < 6; i++){
gettem(i+1, str[i]);
//  sscanf(str[i], "%d \"%s\" %d", &ca_id[i], &ca_str[i], &ca_layer[i]);
UNPaCK_L3(str[i], ca_id[i], ca_str[i], str2[i]);
sprintf(unpack_str[i], "%d#%s#%s#%d", ca_id[i], ca_str[i], str2[i], cache[i].layers);
//      y = text_draw(&g_text, 20, y+50, unpack_str[i]);
if(/*ca_str[i][1] == '1' &&*/ (strncmp(str2[i], "a.bmp", 5) == 0)){ // BG(1)
        if(cache[i].layers == 3){
put_bmp_file(str2[i], 10, 10, 1000, 700);
sleep(3);
continue;
     }
}
if(/*ca_str[i][1] == '1' &&*/ (strncmp(str2[i], "b.bmp", 5) == 0)){ //BACK){
if(cache[i].layers == 3){
put_bmp_file(str2[i], 10, 10, 1000, 700);
sleep(3);
continue;
}
}
if(/*ca_str[i][1] == '1' &&*/ (strncmp(str2[i], "c.bmp", 5) == 0)){
if(cache[i].layers == 3){
put_bmp_file(str2[i], 10, 10, 1000, 700);
sleep(3);
}
}
if(strncmp(str2[i], "d.bmp", 5) == 0){
if(cache[i].layers == 3){
put_bmp_file(str2[i], 10, 10, 1000, 700);
sleep(3);
}
}
if(strncmp(str2[i], "e.bmp", 5) == 0){
if(cache[i].layers == 3){
put_bmp_file(str2[i], 10, 10, 1000, 700);
sleep(3);
}
}
if(strncmp(str2[i], "f.bmp", 5) == 0){
if(cache[i].layers == 3){
put_bmp_file(str2[i], 10, 10, 1000, 700);
sleep(3);
}
}
}
}
if (x == 5){
y = text_draw(&text, 20, y+50, "Test OS nope.\n");
capture_screen(NULL, "/tera/cc2/5.bmp");
}
if (x == 100){
y = text_draw(&text, 30, y+30, "gui screenshot testing 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25\n");
capture_screen(NULL, "/tera/cc2/6.bmp");
}
if (x == 120){ 
button2 = 1; 
button3 = 1; 
}
char info[160];
//    //cursor_show(mx, my);
cursor_hide();
fb_rect(&fb, 300, 300, 300, 150, 255, 255, 255); // button1
if(x == 120){
fb_rect(&fb, 200, 200, 50, 30, 255, 0, 255); // button2 (shadow-)
if(button2 == 1) fb_rect(&fb, 500, 200, 30, 50, 255, 255, 0);
if(button3 == 1) fb_rect(&fb, 600, 200, 30, 50, 255, 255, 0);
}
text_color(&text, 0, 0, 255, BG_R, BG_G, BG_B);
y = text_draw(&text, 320, 320, "enter showmanship\n");
draw_status(mx, my, left, right, middle);
struct pollfd pfds[2] = {
{ .fd = mouse_fd,     .events = POLLIN }, 
{ .fd = STDIN_FILENO, .events = POLLIN },
};
while (1) {
if (poll(pfds, 2, -1) < 0) { if (errno == EINTR) continue; break; }
if (pfds[1].revents & (POLLIN | POLLHUP)) {
char c;
int rn = read(STDIN_FILENO, &c, 1);
if (rn == 1 && (c == 'q' || c == 27)) break;
if (rn == 0) pfds[1].fd = -1; 
}
if (mouse_fd < 0 || !(pfds[0].revents & POLLIN)) continue;
struct input_event evs[64];
int n = read(mouse_fd, evs, sizeof(evs));
if (n < (ssize_t)sizeof(struct input_event)) continue;
int cnt = n / sizeof(struct input_event);
int changed = 0;
for (int i = 0; i < cnt; i++) {
struct input_event *e = &evs[i];
if (e->type == EV_ABS) {
if (e->code == ABS_X) {
long r = absx.maximum - absx.minimum;
if (r > 0) mx = (int)((long)(e->value - absx.minimum) * (sw - 1) / r);
changed = 1;
} else if (e->code == ABS_Y) {
long r = absy.maximum - absy.minimum;
if (r > 0) my = (int)((long)(e->value - absy.minimum) * (sh - 1) / r);
changed = 1;
}
} else if (e->type == EV_REL) {
if (e->code == REL_X)      { mx += e->value; changed = 1; }
else if (e->code == REL_Y) { my += e->value; changed = 1; }
} else if (e->type == EV_KEY) {
if (e->code == BTN_LEFT)   {
left   = e->value; changed = 1; 
if(mx > 300 && my > 300 && mx < 600 && my < 450){
fb_rect(&fb, 303, 303, 297, 147, 200, 200, 200); // button1
usleep(200000);
kill(0, SIGINT);
}
}
if (e->code == BTN_RIGHT)  { right  = e->value; changed = 1; 
fb_rect(&fb, 10, 50, 490, 50, 100, 100, 0);
}
if (e->code == BTN_MIDDLE) { middle = e->value; changed = 1; }
}
}
if (mx < 0) mx = 0;
if (my < 0) my = 0;
if (mx >= sw) mx = sw - 1;
if (my >= sh) my = sh - 1;
if (changed)
draw_status(mx, my, left, right, middle);
}
cleanup(0);
return 0;
}
#pragma pack(push, 1)
typedef struct {
unsigned short  bfType;
unsigned int    bfSize;
unsigned short  bfReserved1;
unsigned short  bfReserved2;
unsigned int    bfOffBits;
} BmpFileHeader;
typedef struct {
unsigned int    biSize;
int             biWidth;
int             biHeight;
unsigned short  biPlanes;
unsigned short  biBitCount;
unsigned int    biCompression;
unsigned int    biSizeImage;
int             biXPelsPerMeter;
int             biYPelsPerMeter;
unsigned int    biClrUsed;
unsigned int    biClrImportant;
} BmpInfoHeader;
#pragma pack(pop)
unsigned char to8(unsigned int pixel, const struct fb_bitfield *bf){
unsigned int len = bf->length, v;
if (len == 0) return 0;
v = (pixel >> bf->offset) & ((1u << len) - 1u);
if (len == 8) return (unsigned char)v;
if (len > 8) return (unsigned char)(v >> (len - 8));
return (unsigned char)((v * 255u) / ((1u << len) - 1u));
}
int capture_screen(const char *fbdev, const char *out_path){
struct fb_var_screeninfo vinfo;
struct fb_fix_screeninfo finfo;
char autoname[64];
unsigned char *fbmem = MAP_FAILED, *row = NULL;
int maplen, fb_start, need;
unsigned int W, H, BPP, rowsize, imgsize;
BmpFileHeader fh;
BmpInfoHeader ih;
FILE *fp = NULL;
int fd, ret = -1;
if (!fbdev) fbdev = "/dev/fb0";
if (!out_path) {
time_t now = time(NULL);
struct tm tmv;
localtime_r(&now, &tmv);
strftime(autoname, sizeof(autoname), "capture_%Y%m%d_%H%M%S.bmp", &tmv);
out_path = autoname;
}
fd = open(fbdev, O_RDONLY);
if (fd < 0) {
fprintf(stderr, "open(%s) 실패: %s\n", fbdev, strerror(errno));
return -1;
}
ioctl(fd, FBIOGET_VSCREENINFO, &vinfo);
ioctl(fd, FBIOGET_FSCREENINFO, &finfo);
if (vinfo.bits_per_pixel != 16 && vinfo.bits_per_pixel != 24 &&
vinfo.bits_per_pixel != 32) {
fprintf(stderr, "지원하지 않는 bpp: %u\n", vinfo.bits_per_pixel);
goto out;
}
W   = vinfo.xres;
H   = vinfo.yres;
BPP = vinfo.bits_per_pixel / 8;

fb_start = (int)vinfo.yoffset * finfo.line_length +
(int)vinfo.xoffset * BPP;
need   = fb_start + (int)(H - 1) * finfo.line_length + (int)W * BPP;
maplen = finfo.smem_len > need ? finfo.smem_len : need;
fbmem = mmap(NULL, maplen, PROT_READ, MAP_SHARED, fd, 0);
rowsize = (W * 3 + 3) & ~3u;
imgsize = rowsize * H;
memset(&fh, 0, sizeof(fh));
memset(&ih, 0, sizeof(ih));
fh.bfType      = 0x4D42;
fh.bfOffBits   = sizeof(fh) + sizeof(ih);
fh.bfSize      = fh.bfOffBits + imgsize;
ih.biSize      = sizeof(ih);
ih.biWidth     = (int)W;
ih.biHeight    = (int)H; 
ih.biPlanes    = 1;
ih.biBitCount  = 24;
ih.biSizeImage = imgsize;
fp = fopen(out_path, "wb");
if (!fp) {
fprintf(stderr, "fopen(%s) 실패: %s\n", out_path, strerror(errno));
goto out;
}
row = calloc(1, rowsize);
if (fwrite(&fh, sizeof(fh), 1, fp) != 1 ||
fwrite(&ih, sizeof(ih), 1, fp) != 1) {
fprintf(stderr, "헤더 쓰기 실패: %s\n", strerror(errno));
goto out;
}
for (int y = (int)H - 1; y >= 0; y--) {
const unsigned char *src = fbmem + fb_start + (int)y * finfo.line_length;
for (unsigned int x = 0; x < W; x++) {
unsigned int pix = 0;
memcpy(&pix, src + (int)x * BPP, BPP);
row[x * 3 + 0] = to8(pix, &vinfo.blue);
row[x * 3 + 1] = to8(pix, &vinfo.green);
row[x * 3 + 2] = to8(pix, &vinfo.red);
}
if (fwrite(row, rowsize, 1, fp) != 1) {
fprintf(stderr, "쓰기 실패: %s\n", strerror(errno));
goto out;
}
}
ret = 0;
out:
free(row);
if (fp)
fclose(fp);
if (fbmem != MAP_FAILED)
munmap(fbmem, maplen);
close(fd);
return ret;
}
int put_bmp_file(const char *filename, int x, int y, int width, int height){
int fb_fd = -1, bmp_fd = -1;
struct fb_var_screeninfo vinfo;
struct fb_fix_screeninfo finfo;
unsigned char *fbp = NULL;
unsigned char *bmp = NULL;
long screensize = 0;
int ret = -1;
if (width <= 0 || height <= 0) return -1;
bmp_fd = open(filename, O_RDONLY);
unsigned char hdr[54];
if (read(bmp_fd, hdr, 54) != 54) {
perror("read header");
goto done;
}
if (hdr[0] != 'B' || hdr[1] != 'M') {
fprintf(stderr, "not a BMP\n");
goto done;
}
unsigned int    data_offset = hdr[10] | (hdr[11]<<8) | (hdr[12]<<16) | (hdr[13]<<24);
int             bmp_w       = (int32_t)(hdr[18] | (hdr[19]<<8) | (hdr[20]<<16) | (hdr[21]<<24));
int             bmp_h       = (int32_t)(hdr[22] | (hdr[23]<<8) | (hdr[24]<<16) | (hdr[25]<<24));
unsigned short  bpp         = hdr[28] | (hdr[29]<<8);
unsigned int    comp        = hdr[30] | (hdr[31]<<8) | (hdr[32]<<16) | (hdr[33]<<24);
if (comp != 0 || (bpp != 24 && bpp != 32)) {
fprintf(stderr, "only uncompressed 24/32-bit BMP supported (got bpp=%u, comp=%u)\n", bpp, comp);
goto done;
}
int abs_h = abs(bmp_h);
int src_bpp = bpp / 8;
int row_bytes = ((bmp_w * bpp + 31) / 32) * 4;
int bmp_bytes = (int)row_bytes * abs_h;
bmp = malloc(bmp_bytes);
if (lseek(bmp_fd, data_offset, SEEK_SET) < 0 ||
read(bmp_fd, bmp, bmp_bytes) != (int)bmp_bytes) {
perror("read pixel data");
goto done;
}
fb_fd = open("/dev/fb0", O_RDWR);
ioctl(fb_fd, FBIOGET_VSCREENINFO, &vinfo);
ioctl(fb_fd, FBIOGET_FSCREENINFO, &finfo);
screensize = finfo.smem_len;
fbp = mmap(NULL, screensize, PROT_READ | PROT_WRITE, MAP_SHARED, fb_fd, 0);
int fb_bytes = vinfo.bits_per_pixel / 8;
int line_len = finfo.line_length;
int r_shift = vinfo.red.offset;
int g_shift = vinfo.green.offset;
int b_shift = vinfo.blue.offset;
int64_t x_ratio = ((int64_t)bmp_w << 16) / width;
int64_t y_ratio = ((int64_t)abs_h << 16) / height;
for (int dy = 0; dy < height; dy++) {
int py = y + dy;
if (py < 0 || py >= (int)vinfo.yres) continue;
int64_t sy16 = (int64_t)dy * y_ratio + 0x8000;   /* +0.5 반올림 */
int sy = (int)(sy16 >> 16);
if (sy < 0) sy = 0;
if (sy >= abs_h) sy = abs_h - 1;
if (bmp_h > 0) sy = abs_h - 1 - sy;
unsigned char *src_row = bmp + (int)sy * row_bytes;
unsigned char *dst_row = fbp + (int)py * line_len;
for (int dx = 0; dx < width; dx++) {
int px = x + dx;
if (px < 0 || px >= (int)vinfo.xres) continue;
int64_t sx16 = (int64_t)dx * x_ratio + 0x8000;
int sx = (int)(sx16 >> 16);
if (sx < 0) sx = 0;
if (sx >= bmp_w) sx = bmp_w - 1;
unsigned char *p = src_row + sx * src_bpp;
unsigned char b = p[0];
unsigned char g = p[1];
unsigned char r = p[2];
unsigned char *dst = dst_row + px * fb_bytes;
if (fb_bytes == 4) {
unsigned int pixel = 0;
pixel |= ((unsigned int)r << r_shift);
pixel |= ((unsigned int)g << g_shift);
pixel |= ((unsigned int)b << b_shift);
pixel |= 0xFF000000;
*(unsigned int *)dst = pixel;
} else if (fb_bytes == 3) {
dst[0] = b;
dst[1] = g;
dst[2] = r;
} else if (fb_bytes == 2) {
/* RGB565 */
unsigned short pixel = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
*(unsigned short *)dst = pixel;
}
}
}
ret = 0;
done:
if (fbp && fbp != MAP_FAILED) munmap(fbp, screensize);
if (bmp) free(bmp);
if (fb_fd >= 0) close(fb_fd);
if (bmp_fd >= 0) close(bmp_fd);
return ret;
}
