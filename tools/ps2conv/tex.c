/* Quake 2's images as the GS's paletted textures, made before: every image
   of the paks the refresh loads as a texture (ref_gl/gl_image.c), into one
   file the game maps (ref_gl's GL_FindImage takes an image from it before
   its file): nothing is decoded, scaled or mipmapped when a level loads, and
   the pages are read from the file when first touched and given up without
   a write when memory is short.

   Each image is made as the refresh makes it (GL_LoadPic, GL_Upload8,
   GL_Upload32, gl_round_down 1, gl_picmip 0): a skin's background flood
   filled (R_FloodFillSkin), the transparent index (255) given a neighbour's
   colour and alpha 0, the sides made powers of two (rounded down for the
   mipmapped kinds, up for the sky; at most 256) by GL_ResampleTexture,
   then each level the 2 x 2 mean of the one before. A picture (pics/) is
   not scaled (the refresh made 320 x 240 into 256 x 256): its texels as they
   are at the top left of a texture of the next powers of two (up to 1024),
   its last column and row repeated into the rest (bilinear filtering at its
   edges reads its own colours), and the game draws that part of it. GL_LightScaleTexture
   (gl_intensity, the gamma) is the game's, at load: a texture's CLUT is
   stored without it and the game makes it (flags).

   As T8 textures (libgl's paletted textures; it has no T4):
     - a wall (.wal) whose texels are the game's palette and opaque: the
       shared palette's indices (exact, as libgl keeps them now), its levels
       the nearest entries of the means;
     - any other: its own palette, from level 0 (exact when it has 256
       colours or fewer; else Wu's quantizer and k-means, as Quake III's
       tools/ps2conv: quant.c), its levels the nearest entries of the means.
       Better than or as good as libgl's CT16 or CT32 of the refresh's RGBA
       (2026-11-29: the sky 57 dB against CT16's 42, the skins 56 dB of
       CT32's exact ones, chosen so).
   Left out (the refresh loads them as before): the pictures smaller than 64
   on both sides (its scrap), and the images whose texture has a side under
   8 (libgl takes those as RGBA).

   ps2tex.bin (little-endian):

     head (32 bytes): char magic[4] "PTEX"; u32 version 1; u32 count;
         u32 off_index; u32 size (of the file); u32 pad[3]
     index: count entries of 128 bytes, sorted by name (bytes, lower case, as
         the game asks for it: "textures/e1u1/floor1_1.wal"):
         char name[64]
         u32  off_clut                  256 entries of R, G, B, A in index
                                        order; 0: the game's palette
         u32  off_level[7]              the levels, one after the other, each
                                        64-byte aligned and as long as maxsdk's
                                        mx_tex_level_bytes says (libgl reads
                                        the upper ones from here as they lie)
         u16  w, h                      level 0's texels (powers of two, 8 or
                                        more)
         u16  pic_w, pic_h              the image's own size (image_t's
                                        width, height)
         u8   levels                    w x h down, at most 7
         u8   flags                     1: alpha (some entry below 255);
                                        2: the game's palette (no CLUT here);
                                        4: the CLUT takes gl_intensity and the
                                        gamma (a mipmapped kind: wall, skin,
                                        sprite); 8: the gamma only (the sky
                                        when it was scaled); 16: a picture at
                                        the top left of a larger texture (the
                                        game draws pic_w / w, pic_h / h of it)
         u8   type                      ref_gl's imagetype_t (skin 0, sprite 1,
                                        wall 2, pic 3, sky 4)
         u16  colours                   the CLUT's entries used
         then pad to 128
     then each texture: its CLUT (1 KiB, unless the game's palette) and its
     levels, 64-byte aligned, in the index's order (a level's textures lie
     together). */
#include "conv.h"

#include <stdio.h>

#include "quant.c"

enum { IT_SKIN, IT_SPRITE, IT_WALL, IT_PIC, IT_SKY };
#define MAX_LEVELS 7
#define F_ALPHA 1
#define F_SHARED 2
#define F_LIGHT 4
#define F_GAMMA 8
#define F_PADDED 16

static u8 game_pal[256][4]; /* d_8to24table: colormap.pcx's, entry 255 alpha 0 */

static u32 rd16(const u8 *p) { return p[0] | p[1] << 8; }
static u32 rd32(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }
static void put16(u8 *p, u32 v) { p[0] = (u8)v, p[1] = (u8)(v >> 8); }
static void put32(u8 *p, u32 v) { p[0] = (u8)v, p[1] = (u8)(v >> 8), p[2] = (u8)(v >> 16), p[3] = (u8)(v >> 24); }

/* ---- decoding (as ref_gl's LoadPCX, GL_LoadWal, LoadTGA) ---- */

/* indices (malloc'd); the pcx's palette in *pal when asked */
static u8 *pcx(const u8 *d, u32 n, int *w, int *h, const u8 **pal) {
  if (n < 128 + 769 || d[0] != 0x0a || d[1] != 5 || d[2] != 1 || d[3] != 8)
    return 0;
  int xmax = (int)rd16(d + 8), ymax = (int)rd16(d + 10);
  int bpl = (int)rd16(d + 66);
  *w = xmax + 1, *h = ymax + 1;
  if (*w > 640 || *h > 480 || bpl < *w)
    return 0;
  u8 *out = malloc((size_t)(*w) * (*h));
  const u8 *p = d + 128, *end = d + n - 769;
  for (int y = 0; y < *h; y++)
    for (int x = 0; x < bpl;) {
      int v = p < end ? *p++ : 0, run = 1;
      if ((v & 0xC0) == 0xC0)
        run = v & 0x3F, v = p < end ? *p++ : 0;
      while (run-- > 0) {
        if (x < *w)
          out[y * (*w) + x] = (u8)v;
        x++;
      }
    }
  if (pal)
    *pal = d + n - 768;
  return out;
}

static u8 *wal(const u8 *d, u32 n, int *w, int *h) {
  if (n < 100)
    return 0;
  *w = (int)rd32(d + 32), *h = (int)rd32(d + 36);
  u32 off = rd32(d + 40);
  if (*w <= 0 || *h <= 0 || off + (u32)(*w) * (u32)(*h) > n)
    return 0;
  u8 *out = malloc((size_t)(*w) * (*h));
  memcpy(out, d + off, (size_t)(*w) * (*h));
  return out;
}

/* RGBA (malloc'd): types 2 and 10, 24 or 32 bits, the rows from the bottom
   up as LoadTGA writes them (whatever the origin bit says) */
static u8 *tga(const u8 *d, u32 n, int *w, int *h) {
  if (n < 18)
    return 0;
  int idl = d[0], type = d[2], bpp = d[16];
  *w = (int)rd16(d + 12), *h = (int)rd16(d + 14);
  if ((type != 2 && type != 10) || (bpp != 24 && bpp != 32) || *w <= 0 || *h <= 0)
    return 0;
  int bp = bpp / 8;
  u8 *out = malloc((size_t)(*w) * (*h) * 4);
  const u8 *p = d + 18 + idl, *end = d + n;
  for (int row = *h - 1; row >= 0; row--) {
    u8 *o = out + (size_t)row * (*w) * 4;
    for (int x = 0; x < *w;) {
      int run = 1, raw = 1;
      if (type == 10) {
        int c = p < end ? *p++ : 0;
        run = (c & 0x7f) + 1, raw = !(c & 0x80);
      }
      u8 px[4] = {0, 0, 0, 255};
      for (int k = 0; k < run; k++) {
        if (raw || k == 0) {
          if (p + bp > end)
            break;
          px[2] = p[0], px[1] = p[1], px[0] = p[2], px[3] = bp == 4 ? p[3] : 255;
          p += bp;
        }
        if (x < *w)
          memcpy(o + 4 * x, px, 4);
        x++;
        /* a run that goes past a row's end goes on in the row above (LoadTGA) */
        if (x == *w && k + 1 < run && row > 0)
          x = 0, row--, o = out + (size_t)row * (*w) * 4;
      }
    }
  }
  return out;
}

/* ---- the refresh's steps ---- */

/* R_FloodFillSkin: the background (the first texel's colour, from the
   corner) filled with its neighbours' colours; the opaque black it looks
   for first is never found (it compares with 255 << 0): colour 0 */
static void flood_fill_skin(u8 *skin, int w, int h) {
  enum { FIFO = 0x1000 };
  u8 fill = skin[0];
  int filled = 0;
  if (fill == filled || fill == 255)
    return;
  static short fx[FIFO], fy[FIFO];
  int in = 0, out = 0;
  fx[in] = 0, fy[in] = 0, in = (in + 1) & (FIFO - 1);
  while (out != in) {
    int x = fx[out], y = fy[out], fdc = filled;
    u8 *pos = &skin[x + w * y];
    out = (out + 1) & (FIFO - 1);
#define STEP(off, dx, dy)                                                                                              \
  do {                                                                                                                 \
    if (pos[off] == fill) {                                                                                            \
      pos[off] = 255;                                                                                                  \
      fx[in] = (short)(x + (dx)), fy[in] = (short)(y + (dy));                                                          \
      in = (in + 1) & (FIFO - 1);                                                                                      \
    } else if (pos[off] != 255)                                                                                        \
      fdc = pos[off];                                                                                                  \
  } while (0)
    if (x > 0)
      STEP(-1, -1, 0);
    if (x < w - 1)
      STEP(1, 1, 0);
    if (y > 0)
      STEP(-w, 0, -1);
    if (y < h - 1)
      STEP(w, 0, 1);
#undef STEP
    skin[x + w * y] = (u8)fdc;
  }
}

/* GL_Upload8: the indices as RGBA, the transparent one (255) with a
   neighbour's colour (above, below, left, right, else colour 0) and alpha 0 */
static u8 *upload8(const u8 *data, int w, int h) {
  int s = w * h;
  u8 *t = malloc((size_t)s * 4);
  for (int i = 0; i < s; i++) {
    int p = data[i];
    memcpy(t + 4 * i, game_pal[p], 4);
    if (p == 255) {
      if (i > w && data[i - w] != 255)
        p = data[i - w];
      else if (i < s - w && data[i + w] != 255)
        p = data[i + w];
      else if (i > 0 && data[i - 1] != 255)
        p = data[i - 1];
      else if (i < s - 1 && data[i + 1] != 255)
        p = data[i + 1];
      else
        p = 0;
      memcpy(t + 4 * i, game_pal[p], 3);
    }
  }
  return t;
}

/* GL_ResampleTexture */
static void resample(const u8 *in, int iw, int ih, u8 *out, int ow, int oh) {
  u32 p1[1024], p2[1024];
  u32 step = (u32)iw * 0x10000 / (u32)ow, frac = step >> 2;
  for (int i = 0; i < ow; i++)
    p1[i] = 4 * (frac >> 16), frac += step;
  frac = 3 * (step >> 2);
  for (int i = 0; i < ow; i++)
    p2[i] = 4 * (frac >> 16), frac += step;
  for (int i = 0; i < oh; i++, out += ow * 4) {
    const u8 *r1 = in + iw * 4 * (int)((i + 0.25) * ih / oh), *r2 = in + iw * 4 * (int)((i + 0.75) * ih / oh);
    for (int j = 0; j < ow; j++)
      for (int c = 0; c < 4; c++)
        out[4 * j + c] = (u8)((r1[p1[j] + c] + r1[p2[j] + c] + r2[p1[j] + c] + r2[p2[j] + c]) >> 2);
  }
}

/* GL_MipMap: the 2 x 2 mean (a side of 1 stays) */
static u8 *mipmap(const u8 *a, int w, int h, int *ow, int *oh) {
  int nw = w > 1 ? w / 2 : 1, nh = h > 1 ? h / 2 : 1;
  u8 *o = malloc((size_t)nw * nh * 4);
  for (int y = 0; y < nh; y++)
    for (int x = 0; x < nw; x++) {
      int x0 = w > 1 ? 2 * x : 0, x1 = w > 1 ? 2 * x + 1 : 0, y0 = h > 1 ? 2 * y : 0, y1 = h > 1 ? 2 * y + 1 : 0;
      for (int c = 0; c < 4; c++)
        o[4 * (y * nw + x) + c] = (u8)((a[4 * (y0 * w + x0) + c] + a[4 * (y0 * w + x1) + c] + a[4 * (y1 * w + x0) + c] +
                                        a[4 * (y1 * w + x1) + c]) >> 2);
    }
  *ow = nw, *oh = nh;
  return o;
}

/* ---- one image ---- */

static int cmp(const void *a, const void *b) {
  u32 x = *(const u32 *)a, y = *(const u32 *)b;
  return x < y ? -1 : x > y;
}

struct made {
  u8 levels, flags, type;
  u16 w, h, pic_w, pic_h, colours;
  u8 clut[256][4];
  u8 *level[MAX_LEVELS];
  u32 level_bytes[MAX_LEVELS];
};

static void made_free(struct made *m) {
  for (int l = 0; l < MAX_LEVELS; l++)
    free(m->level[l]), m->level[l] = 0;
}

/* the texture of an image as the refresh makes it: from indices (src, w x
   h, 8 bits) or RGBA (32 bits); 0, or -1 when it is not made */
static int make(struct made *m, int type, const u8 *idx, const u8 *rgba_in, int w, int h) {
  memset(m, 0, sizeof *m);
  m->type = (u8)type, m->pic_w = (u16)w, m->pic_h = (u16)h;
  int mip = type != IT_PIC && type != IT_SKY;
  u8 *rgba = idx ? upload8(idx, w, h) : (u8 *)rgba_in;
  /* GL_Upload32's size */
  int sw = 1, sh = 1;
  while (sw < w)
    sw <<= 1;
  if (sw > w && mip)
    sw >>= 1;
  while (sh < h)
    sh <<= 1;
  if (sh > h && mip)
    sh >>= 1;
  int pad = type == IT_PIC && (sw != w || sh != h);
  if (!pad)
    sw = sw > 256 ? 256 : sw, sh = sh > 256 ? 256 : sh;
  if (sw > 1024 || sh > 1024) {
    if (idx)
      free(rgba);
    return -1;
  }
  int scaled = !pad && (sw != w || sh != h);
  u8 *lv0 = malloc((size_t)sw * sh * 4);
  if (pad) {
    /* as it is at the top left, its last column and row repeated */
    for (int y = 0; y < sh; y++)
      for (int x = 0; x < sw; x++)
        memcpy(lv0 + 4 * (y * sw + x), rgba + 4 * ((y < h ? y : h - 1) * w + (x < w ? x : w - 1)), 4);
  } else if (scaled)
    resample(rgba, w, h, lv0, sw, sh);
  else
    memcpy(lv0, rgba, (size_t)sw * sh * 4);
  if (idx)
    free(rgba);
  int alpha = 0;
  for (int i = 0; i < sw * sh && !alpha; i++)
    alpha = lv0[4 * i + 3] != 255;
  m->flags = (u8)((alpha ? F_ALPHA : 0) | (mip ? F_LIGHT : scaled ? F_GAMMA : 0) | (pad ? F_PADDED : 0));
  m->w = (u16)sw, m->h = (u16)sh;
  /* the levels in RGBA */
  u8 *lv[MAX_LEVELS];
  int lw[MAX_LEVELS], lh[MAX_LEVELS], nlev = 0;
  lv[0] = lv0, lw[0] = sw, lh[0] = sh, nlev = 1;
  while (nlev < MAX_LEVELS && (lw[nlev - 1] > 1 || lh[nlev - 1] > 1)) {
    lv[nlev] = mipmap(lv[nlev - 1], lw[nlev - 1], lh[nlev - 1], &lw[nlev], &lh[nlev]);
    nlev++;
  }
  m->levels = (u8)nlev;
  /* the palette: the game's for an opaque wall of its colours, else level
     0's own colours, or quantized */
  static struct nn t;
  u32 npx = (u32)sw * sh;
  int shared = 0;
  if (type == IT_WALL && idx && !scaled && !alpha) {
    shared = 1;
    for (u32 i = 0; i < npx && shared; i++)
      shared = idx[i] != 255;
  }
  int np, chans = alpha ? 4 : 3;
  if (shared) {
    for (int i = 0; i < 256; i++)
      memcpy(m->clut[i], game_pal[i], 4), m->clut[i][3] = 255;
    np = 256;
    m->flags |= F_SHARED;
  } else {
    /* its distinct colours (alpha too when it has alpha) */
    struct uc *uc = malloc((size_t)npx * sizeof *uc);
    u32 nu = 0;
    u32 *keys = malloc((size_t)npx * sizeof *keys);
    for (u32 i = 0; i < npx; i++) {
      const u8 *p = lv0 + 4 * i;
      keys[i] = (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | (alpha ? p[3] : 255);
    }
    /* sorted (a counting pass would do; the images are small) */
    u32 *sorted = malloc((size_t)npx * sizeof *sorted);
    memcpy(sorted, keys, (size_t)npx * sizeof *sorted);
    qsort(sorted, npx, sizeof *sorted, cmp);
    for (u32 i = 0; i < npx; i++) {
      if (nu && sorted[i] == ((u32)uc[nu - 1].c[0] << 24 | (u32)uc[nu - 1].c[1] << 16 | (u32)uc[nu - 1].c[2] << 8 | uc[nu - 1].c[3])) {
        uc[nu - 1].n++;
        continue;
      }
      struct uc *u = &uc[nu++];
      u->c[0] = (u8)(sorted[i] >> 24), u->c[1] = (u8)(sorted[i] >> 16), u->c[2] = (u8)(sorted[i] >> 8), u->c[3] = (u8)sorted[i];
      u->n = 1, u->first = 0;
    }
    /* the first texel of each colour (the quantizer's ties) */
    for (u32 i = npx; i-- > 0;) {
      u32 lo = 0, hi = nu;
      while (lo < hi) {
        u32 md = (lo + hi) / 2, k = (u32)uc[md].c[0] << 24 | (u32)uc[md].c[1] << 16 | (u32)uc[md].c[2] << 8 | uc[md].c[3];
        if (k < keys[i])
          lo = md + 1;
        else
          hi = md;
      }
      uc[lo].first = i;
    }
    free(sorted), free(keys);
    if (nu <= 256) {
      for (u32 i = 0; i < nu; i++)
        memcpy(m->clut[i], uc[i].c, 4);
      np = (int)nu;
    } else if (!alpha)
      palette(uc, nu, 0, 256, m->clut, &np);
    else {
      /* with alpha: the opaque colours their own entries (in RGB), the
         others a few of their own (in RGBA, 16 at most): quant.c's palette
         of all of them in RGBA (Quake III's) gives every entry Wu's alpha of
         128 and leaves the opaque texels the few entries k-means moved to
         255 (a skin with 3 texels below 255 had 35 colours: 39 dB) */
      u32 no = 0;
      for (u32 i = 0; i < nu; i++)
        if (uc[i].c[3] == 255) {
          struct uc x = uc[i];
          uc[i] = uc[no], uc[no++] = x;
        }
      u32 nt = nu - no;
      int kt = nt < 16 ? (int)nt : 16, got_o = 0, got_t = 0;
      if (no)
        palette(uc, no, 0, 256 - kt, m->clut, &got_o);
      for (int i = 0; i < got_o; i++)
        m->clut[i][3] = 255;
      if (nt) {
        static u8 pt[256][4];
        if (nt <= (u32)kt) {
          for (u32 i = 0; i < nt; i++)
            memcpy(pt[i], uc[no + i].c, 4);
          got_t = (int)nt;
        } else
          palette(uc + no, nt, 1, kt, pt, &got_t);
        memcpy(m->clut[got_o], pt, (size_t)got_t * 4);
      }
      np = got_o + got_t;
    }
    if (!alpha)
      for (int i = 0; i < np; i++)
        m->clut[i][3] = 255;
    free(uc);
  }
  m->colours = (u16)np;
  nn_init(&t, (const u8(*)[4])m->clut, shared ? 255 : np, chans); /* the shared palette's 255 is transparent */
  for (int l = 0; l < nlev; l++) {
    /* as long as maxsdk's mx_tex_level_bytes (64-byte multiples) */
    u32 k = (u32)lw[l] * lh[l], bytes = (k + 63) & ~63u;
    u8 *o = calloc(1, bytes);
    for (u32 i = 0; i < k; i++)
      o[i] = (u8)(l == 0 && shared ? idx[i] : nn_find(&t, lv[l] + 4 * i));
    m->level[l] = o, m->level_bytes[l] = bytes;
    free(lv[l]);
  }
  return 0;
}

/* the image's kind by its place, as the refresh asks for it; -1: not one */
static int kind_of(const char *n) {
  u32 l = (u32)strlen(n);
  if (l < 5 || l >= 64)
    return -1;
  const char *ext = n + l - 4;
  if (!strcmp(ext, ".wal") && !strncmp(n, "textures/", 9))
    return IT_WALL;
  if (!strcmp(ext, ".tga") && !strncmp(n, "env/", 4))
    return IT_SKY;
  if (strcmp(ext, ".pcx"))
    return -1;
  if (!strncmp(n, "models/", 7) || !strncmp(n, "players/", 8))
    return IT_SKIN;
  if (!strncmp(n, "sprites/", 8))
    return IT_SPRITE;
  if (!strncmp(n, "pics/", 5))
    return IT_PIC;
  return -1;
}

int cv_tex(const char *out, const char *gamedir) {
  pak_set *s = pak_open(gamedir);
  if (!s)
    return -1;
  /* the game's palette */
  int cm = -1;
  for (int i = 0; i < pak_count(s) && cm < 0; i++)
    if (!strcmp(pak_name(s, i), "pics/colormap.pcx"))
      cm = i;
  u32 n;
  u8 *d = cm >= 0 ? pak_read(s, cm, &n) : 0;
  int w, h;
  const u8 *pal = 0;
  u8 *ix = d ? pcx(d, n, &w, &h, &pal) : 0;
  if (!ix) {
    cv_log("no pics/colormap.pcx in %s", gamedir);
    free(d);
    pak_close(s);
    return -1;
  }
  for (int i = 0; i < 256; i++)
    game_pal[i][0] = pal[3 * i], game_pal[i][1] = pal[3 * i + 1], game_pal[i][2] = pal[3 * i + 2], game_pal[i][3] = 255;
  game_pal[255][3] = 0;
  free(ix), free(d);

  int total = 0;
  for (int i = 0; i < pak_count(s); i++)
    total += kind_of(pak_name(s, i)) >= 0;
  /* written as made, a texture at a time (the whole file does not fit the
     PS2's memory): the head and the index (room for every image) first as
     zeros, then each texture's CLUT and levels, then the head and the index
     again */
  u32 index_bytes = (u32)(total ? total : 1) * 128;
  u8 *index = calloc(1, index_bytes);
  cv_file *o = index ? cv_open(out, 1) : 0;
  u32 at = (32 + index_bytes + 63) & ~63u;
  int made = 0, done = 0, r = o ? 0 : -1;
  for (u32 k = 0; k < at && !r; k += 1024) {
    static const u8 zero[1024];
    r = cv_write(o, zero, at - k < 1024 ? at - k : 1024);
  }
  u32 src = 0, kinds[5] = {0}, shared = 0;
  static struct made m;
  for (int i = 0; i < pak_count(s) && !r; i++) {
    const char *nm = pak_name(s, i);
    int type = kind_of(nm);
    if (type < 0)
      continue;
    if (cv_cancel) {
      r = -1;
      break;
    }
    cv_progress("textures", (u32)done++, (u32)total);
    d = pak_read(s, i, &n);
    if (!d)
      continue;
    src += n;
    u8 *idx = 0, *rgba = 0;
    if (type == IT_WALL)
      idx = wal(d, n, &w, &h);
    else if (type == IT_SKY)
      rgba = tga(d, n, &w, &h);
    else
      idx = pcx(d, n, &w, &h, 0);
    free(d);
    if (!idx && !rgba) {
      cv_log("left out (not read): %s", nm);
      continue;
    }
    /* the scrap's pictures: not textures of their own */
    if (type == IT_PIC && w < 64 && h < 64) {
      free(idx);
      continue;
    }
    if (type == IT_SKIN)
      flood_fill_skin(idx, w, h);
    int ok = make(&m, type, idx, rgba, w, h) == 0;
    free(idx), free(rgba);
    if (!ok)
      continue;
    if (m.w < 8 || m.h < 8) {
      made_free(&m); /* libgl takes it as RGBA: the refresh's own way */
      continue;
    }
    u8 *x = index + 128 * made++;
    memcpy(x, nm, strlen(nm) + 1);
    if (!(m.flags & F_SHARED)) {
      put32(x + 64, at);
      r = cv_write(o, m.clut, 1024);
      at += 1024;
    }
    for (int l = 0; l < m.levels && !r; l++) {
      put32(x + 68 + 4 * l, at);
      r = cv_write(o, m.level[l], m.level_bytes[l]);
      at += m.level_bytes[l];
    }
    put16(x + 96, m.w), put16(x + 98, m.h), put16(x + 100, m.pic_w), put16(x + 102, m.pic_h);
    x[104] = m.levels, x[105] = m.flags, x[106] = m.type;
    put16(x + 108, m.colours);
    kinds[m.type]++, shared += !!(m.flags & F_SHARED);
    made_free(&m);
  }
  cv_progress("textures", (u32)total, (u32)total);
  pak_close(s);
  if (!r) {
    u8 head[32] = {0};
    memcpy(head, "PTEX", 4);
    put32(head + 4, 1), put32(head + 8, (u32)made), put32(head + 12, 32), put32(head + 16, at);
    r = cv_seek(o, 0) || cv_write(o, head, 32) || cv_write(o, index, (u32)made * 128) ? -1 : 0;
  }
  cv_close(o);
  free(index);
  if (r)
    cv_remove(out);
  else
    cv_log("%d textures (%u walls, %u skins, %u sprites, %u pictures, %u sky; %u of the game's palette): "
           "%u KB of images, %u KB made",
           made, kinds[IT_WALL], kinds[IT_SKIN], kinds[IT_SPRITE], kinds[IT_PIC], kinds[IT_SKY], shared, src / 1024,
           at / 1024);
  return r;
}
