/* stb_image - v2.28 - public domain image loader - http://nothings.org/stb
                                  no warranty implied; use at your own risk
   
   QUICK NOTES:
      Primarily of interest to game developers and other people who can
          avoid problematic images and only need the trivial interface

      JPEG baseline & progressive (12 bpc/arithmetic not supported, same as stock IJG lib)
      PNG 1/2/4/8/16-bit-per-channel

      TGA (not sure what subset, if a subset)
      BMP non-1bpp, non-RLE
      PSD (composited view only, no extra channels, 8/16 bit-per-channel)

      GIF (*comp always reports as 4-channel)
      HDR (radiance rgbE format)
      PIC (Softimage PIC)
      PNM (PPM and PGM binary only)

   USAGE:
      #define STB_IMAGE_IMPLEMENTATION before including to create implementation
*/

#ifndef STBI_INCLUDE_STB_IMAGE_H
#define STBI_INCLUDE_STB_IMAGE_H

#ifndef STBI_NO_STDIO
#include <stdio.h>
#endif

#define STBI_VERSION 1

enum
{
   STBI_default = 0,
   STBI_grey       = 1,
   STBI_grey_alpha = 2,
   STBI_rgb        = 3,
   STBI_rgb_alpha  = 4
};

#include <stdlib.h>

typedef unsigned char stbi_uc;
typedef unsigned short stbi_us;

#ifdef __cplusplus
extern "C" {
#endif

#ifndef STBIDEF
#define STBIDEF extern
#endif

STBIDEF stbi_uc *stbi_load(char const *filename, int *x, int *y, int *channels_in_file, int desired_channels);
STBIDEF stbi_uc *stbi_load_from_memory(stbi_uc const *buffer, int len, int *x, int *y, int *channels_in_file, int desired_channels);
STBIDEF void     stbi_image_free(void *retval_from_stbi_load);
STBIDEF const char *stbi_failure_reason(void);

#ifdef __cplusplus
}
#endif

#endif // STBI_INCLUDE_STB_IMAGE_H

#ifdef STB_IMAGE_IMPLEMENTATION

#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <math.h>

#ifndef STBI_ASSERT
#include <assert.h>
#define STBI_ASSERT(x) assert(x)
#endif

typedef unsigned char stbi__uint8;
typedef unsigned short stbi__uint16;
typedef   signed short stbi__int16;
typedef unsigned int   stbi__uint32;
typedef   signed int   stbi__int32;

#ifdef _MSC_VER
typedef unsigned __int64 stbi__uint64;
#else
#include <stdint.h>
typedef uint64_t stbi__uint64;
#endif

#define STBI_NOTUSED(v)  (void)(v)

static int stbi__err(const char *str)
{
   return 0;
}

static const char *stbi__g_failure_reason;

STBIDEF const char *stbi_failure_reason(void)
{
   return stbi__g_failure_reason;
}

static int stbi__errpf(const char *str)
{
   stbi__g_failure_reason = str;
   return 0;
}

#define stbi__errpuc(x) ((unsigned char *)(size_t) (stbi__errpf(x)?0:0))

STBIDEF void stbi_image_free(void *retval_from_stbi_load)
{
   free(retval_from_stbi_load);
}

typedef struct
{
   stbi__uint32 img_x, img_y;
   int img_n, img_out_n;
   void *io_user_data;
   int read_from_callbacks;
   int buflen;
   stbi__uint8 buffer_start[128];
   int callback_already_read;
   stbi__uint8 *img_buffer, *img_buffer_end;
   stbi__uint8 *img_buffer_original, *img_buffer_original_end;
} stbi__context;

static void stbi__refill_buffer(stbi__context *s);

static void stbi__start_mem(stbi__context *s, stbi__uint8 const *buffer, int len)
{
   s->io_user_data = NULL;
   s->read_from_callbacks = 0;
   s->callback_already_read = 0;
   s->img_buffer = s->img_buffer_original = (stbi__uint8 *) buffer;
   s->img_buffer_end = s->img_buffer_original_end = (stbi__uint8 *) buffer+len;
}

static void stbi__start_file(stbi__context *s, FILE *f)
{
   int n = (int)fread(s->buffer_start, 1, sizeof(s->buffer_start), f);
   s->io_user_data = f;
   s->read_from_callbacks = 1;
   s->buflen = sizeof(s->buffer_start);
   s->img_buffer = s->img_buffer_original = s->buffer_start;
   s->img_buffer_end = s->img_buffer_original_end = s->buffer_start + n;
   s->callback_already_read = 0;
}

static int stbi__at_eof(stbi__context *s)
{
   if (s->read_from_callbacks) {
      if (s->io_user_data == NULL) return 1;
      if (feof((FILE*)s->io_user_data)) return 1;
      return 0;
   }
   return s->img_buffer >= s->img_buffer_end;
}

static stbi__uint8 stbi__get8(stbi__context *s)
{
   if (s->img_buffer < s->img_buffer_end)
      return *s->img_buffer++;
   if (s->read_from_callbacks) {
      stbi__refill_buffer(s);
      return *s->img_buffer++;
   }
   return 0;
}

static void stbi__refill_buffer(stbi__context *s)
{
   int n;
   if (s->io_user_data == NULL) return;
   n = (int)fread(s->buffer_start, 1, s->buflen, (FILE*)s->io_user_data);
   s->callback_already_read += (int)(s->img_buffer - s->img_buffer_original);
   if (n == 0) {
      s->read_from_callbacks = 0;
      s->img_buffer = s->img_buffer_end - 1;
      *s->img_buffer = 0;
   } else {
      s->img_buffer = s->buffer_start;
      s->img_buffer_end = s->buffer_start + n;
   }
}

static int stbi__get16be(stbi__context *s)
{
   int z = stbi__get8(s);
   return (z << 8) + stbi__get8(s);
}

static stbi__uint32 stbi__get32be(stbi__context *s)
{
   stbi__uint32 z = stbi__get16be(s);
   return (z << 16) + stbi__get16be(s);
}

static void stbi__skip(stbi__context *s, int n)
{
   if (n == 0) return;
   if (n < 0) { s->img_buffer = s->img_buffer_end; return; }
   if (s->read_from_callbacks) {
      int blen = (int)(s->img_buffer_end - s->img_buffer);
      if (blen < n) {
         s->img_buffer = s->img_buffer_end;
         fseek((FILE*)s->io_user_data, n - blen, SEEK_CUR);
         return;
      }
   }
   s->img_buffer += n;
}

static int stbi__getn(stbi__context *s, stbi__uint8 *buffer, int n)
{
   if (s->read_from_callbacks) {
      int blen = (int)(s->img_buffer_end - s->img_buffer);
      if (blen < n) {
         int count, res;
         memcpy(buffer, s->img_buffer, blen);
         count = (int)fread(buffer + blen, 1, n - blen, (FILE*)s->io_user_data);
         res = (count == n - blen);
         s->img_buffer = s->img_buffer_end;
         return res;
      }
   }
   if (s->img_buffer + n <= s->img_buffer_end) {
      memcpy(buffer, s->img_buffer, n);
      s->img_buffer += n;
      return 1;
   }
   return 0;
}

// PNG implementation
static int stbi__check_png_header(stbi__context *s)
{
   static const stbi__uint8 png_sig[8] = { 137,80,78,71,13,10,26,10 };
   int i;
   for (i = 0; i < 8; ++i) {
      if (stbi__get8(s) != png_sig[i]) return stbi__err("bad png sig");
   }
   return 1;
}

typedef struct
{
   stbi__context *s;
   stbi__uint8 *idata, *expanded, *out;
   int depth;
} stbi__png;

typedef struct
{
   stbi__uint32 length;
   stbi__uint32 type;
} stbi__pngchunk;

static stbi__pngchunk stbi__get_chunk_header(stbi__context *s)
{
   stbi__pngchunk c;
   c.length = stbi__get32be(s);
   c.type   = stbi__get32be(s);
   return c;
}

// Minimal zlib decompression
static int stbi__zexpand(stbi__uint8 **out, int *outlen, int n)
{
   int newlen = *outlen * 2;
   if (newlen < *outlen + n) newlen = *outlen + n;
   stbi__uint8 *newbuf = (stbi__uint8*)realloc(*out, newlen);
   if (!newbuf) return 0;
   *out = newbuf;
   *outlen = newlen;
   return 1;
}

// Simple inflate implementation using miniz-style approach
#include <zlib.h>

static stbi__uint8 *stbi__zlib_decode_malloc(stbi__uint8 *buffer, int len, int *outlen)
{
   z_stream stream;
   memset(&stream, 0, sizeof(stream));
   
   int ret = inflateInit(&stream);
   if (ret != Z_OK) return NULL;
   
   int bufsize = len * 4;
   stbi__uint8 *outbuf = (stbi__uint8*)malloc(bufsize);
   if (!outbuf) { inflateEnd(&stream); return NULL; }
   
   stream.next_in = buffer;
   stream.avail_in = len;
   stream.next_out = outbuf;
   stream.avail_out = bufsize;
   
   while (1) {
      ret = inflate(&stream, Z_NO_FLUSH);
      if (ret == Z_STREAM_END) break;
      if (ret != Z_OK && ret != Z_BUF_ERROR) {
         free(outbuf);
         inflateEnd(&stream);
         return NULL;
      }
      if (stream.avail_out == 0) {
         int newsize = bufsize * 2;
         stbi__uint8 *newbuf = (stbi__uint8*)realloc(outbuf, newsize);
         if (!newbuf) { free(outbuf); inflateEnd(&stream); return NULL; }
         outbuf = newbuf;
         stream.next_out = outbuf + bufsize;
         stream.avail_out = bufsize;
         bufsize = newsize;
      }
   }
   
   *outlen = (int)stream.total_out;
   inflateEnd(&stream);
   return outbuf;
}

static int stbi__paeth(int a, int b, int c)
{
   int p = a + b - c;
   int pa = abs(p - a);
   int pb = abs(p - b);
   int pc = abs(p - c);
   if (pa <= pb && pa <= pc) return a;
   if (pb <= pc) return b;
   return c;
}

static int stbi__create_png_image_raw(stbi__png *a, stbi__uint8 *raw, stbi__uint32 raw_len,
   int out_n, stbi__uint32 x, stbi__uint32 y, int depth, int color)
{
   int bytes = (depth == 16 ? 2 : 1);
   stbi__uint32 i,j,stride = x*out_n*bytes;
   stbi__uint32 img_len, img_width_bytes;
   int k;
   int img_n = a->s->img_n;
   int output_bytes = out_n*bytes;
   int filter_bytes = img_n*bytes;
   int width = x;

   a->out = (stbi__uint8*)malloc(x * y * output_bytes);
   if (!a->out) return stbi__errpf("outofmem");

   img_width_bytes = (((img_n * x * depth) + 7) >> 3);
   img_len = (img_width_bytes + 1) * y;

   if (raw_len < img_len) return stbi__errpf("not enough pixels");

   for (j = 0; j < y; ++j) {
      stbi__uint8 *cur = a->out + stride*j;
      stbi__uint8 *prior;
      int filter = *raw++;

      if (filter > 4) return stbi__errpf("invalid filter");

      if (depth < 8) {
         if (img_width_bytes > x) return stbi__errpf("invalid width");
         cur += x*out_n - img_width_bytes;
         filter_bytes = 1;
         width = img_width_bytes;
      }
      prior = cur - stride;

      if (j == 0) filter = (filter >= 3) ? filter - 2 : filter;

      for (k = 0; k < filter_bytes; ++k) {
         switch (filter) {
            case 0: cur[k] = raw[k]; break;
            case 1: cur[k] = raw[k]; break;
            case 2: cur[k] = raw[k] + (j ? prior[k] : 0); break;
            case 3: cur[k] = raw[k] + ((j ? prior[k] : 0) >> 1); break;
            case 4: cur[k] = raw[k] + (j ? stbi__paeth(0, prior[k], 0) : 0); break;
         }
      }

      if (depth == 8) {
         if (img_n != out_n) {
            cur[img_n] = 255;
         }
         raw += img_n;
         cur += out_n;
         prior += out_n;
         if (filter == 0) {
            for (i = x - 1; i >= 1; --i, cur += out_n, prior += out_n, raw += img_n) {
               for (k = 0; k < img_n; ++k) cur[k] = raw[k];
               if (img_n != out_n) cur[img_n] = 255;
            }
         } else {
            for (i = x - 1; i >= 1; --i, cur += out_n, prior += out_n, raw += img_n) {
               for (k = 0; k < filter_bytes; ++k) {
                  switch (filter) {
                     case 1: cur[k] = raw[k] + cur[k - out_n]; break;
                     case 2: cur[k] = raw[k] + prior[k]; break;
                     case 3: cur[k] = raw[k] + ((prior[k] + cur[k - out_n]) >> 1); break;
                     case 4: cur[k] = raw[k] + stbi__paeth(cur[k - out_n], prior[k], prior[k - out_n]); break;
                  }
               }
               if (img_n != out_n) cur[img_n] = 255;
            }
         }
      } else {
         raw += width;
      }
   }

   return 1;
}

static int stbi__parse_png_file(stbi__png *z, int scan, int req_comp)
{
   stbi__uint8 palette[1024], pal_img_n = 0;
   stbi__uint8 has_trans = 0, tc[3] = {0};
   stbi__uint16 tc16[3];
   stbi__uint32 ioff = 0, idata_limit = 0, i, pal_len = 0;
   int first = 1, k, interlace = 0, color = 0;
   stbi__context *s = z->s;

   z->expanded = NULL;
   z->idata = NULL;
   z->out = NULL;

   if (!stbi__check_png_header(s)) return 0;

   if (scan == 1) return 1;

   for (;;) {
      stbi__pngchunk c = stbi__get_chunk_header(s);
      switch (c.type) {
         case 0x49484452: { // IHDR
            int comp, filter;
            if (!first) return stbi__errpf("multiple IHDR");
            first = 0;
            if (c.length != 13) return stbi__errpf("bad IHDR len");
            s->img_x = stbi__get32be(s);
            s->img_y = stbi__get32be(s);
            if (s->img_y > (1 << 24) || s->img_x > (1 << 24)) return stbi__errpf("too large");
            z->depth = stbi__get8(s);
            if (z->depth != 1 && z->depth != 2 && z->depth != 4 && z->depth != 8 && z->depth != 16)
               return stbi__errpf("bad depth");
            color = stbi__get8(s);
            if (color > 6 || (color == 3 && z->depth == 16))
               return stbi__errpf("bad ctype");
            if (color == 3) pal_img_n = 3;
            else if (color & 1) return stbi__errpf("bad ctype");
            comp = stbi__get8(s);
            if (comp) return stbi__errpf("bad comp method");
            filter = stbi__get8(s);
            if (filter) return stbi__errpf("bad filter method");
            interlace = stbi__get8(s);
            if (interlace > 1) return stbi__errpf("bad interlace method");
            if (!s->img_x || !s->img_y) return stbi__errpf("0-pixel image");
            if (!pal_img_n) {
               s->img_n = (color & 2 ? 3 : 1) + (color & 4 ? 1 : 0);
               if ((1 << 30) / s->img_x / s->img_n < s->img_y)
                  return stbi__errpf("too large");
            } else {
               s->img_n = 1;
               if ((1 << 30) / s->img_x / 4 < s->img_y)
                  return stbi__errpf("too large");
            }
            break;
         }

         case 0x504c5445: { // PLTE
            if (first) return stbi__errpf("first not IHDR");
            if (c.length > 256*3) return stbi__errpf("invalid PLTE");
            pal_len = c.length / 3;
            if (pal_len * 3 != c.length) return stbi__errpf("invalid PLTE");
            for (i = 0; i < pal_len; ++i) {
               palette[i*4+0] = stbi__get8(s);
               palette[i*4+1] = stbi__get8(s);
               palette[i*4+2] = stbi__get8(s);
               palette[i*4+3] = 255;
            }
            break;
         }

         case 0x74524e53: { // tRNS
            if (first) return stbi__errpf("first not IHDR");
            if (z->idata) return stbi__errpf("tRNS after IDAT");
            if (pal_img_n) {
               if (pal_len == 0) return stbi__errpf("tRNS before PLTE");
               if (c.length > pal_len) return stbi__errpf("bad tRNS len");
               pal_img_n = 4;
               for (i = 0; i < c.length; ++i)
                  palette[i*4+3] = stbi__get8(s);
            } else {
               if (!(s->img_n & 1)) return stbi__errpf("tRNS with alpha");
               if (c.length != (stbi__uint32)s->img_n*2) return stbi__errpf("bad tRNS len");
               has_trans = 1;
               if (z->depth == 16) {
                  for (k = 0; k < s->img_n; ++k)
                     tc16[k] = (stbi__uint16)stbi__get16be(s);
               } else {
                  for (k = 0; k < s->img_n; ++k)
                     tc[k] = (stbi__uint8)(stbi__get16be(s) & 255);
               }
            }
            break;
         }

         case 0x49444154: { // IDAT
            if (first) return stbi__errpf("first not IHDR");
            if (pal_img_n && !pal_len) return stbi__errpf("no PLTE");
            if (ioff + c.length < ioff) return 0;
            if (ioff + c.length > idata_limit) {
               stbi__uint32 idata_limit_old = idata_limit;
               if (idata_limit == 0) idata_limit = c.length > 4096 ? c.length : 4096;
               while (ioff + c.length > idata_limit)
                  idata_limit *= 2;
               stbi__uint8 *p = (stbi__uint8*)realloc(z->idata, idata_limit);
               if (p == NULL) return stbi__errpf("outofmem");
               z->idata = p;
            }
            if (!stbi__getn(s, z->idata + ioff, c.length)) return stbi__errpf("outofdata");
            ioff += c.length;
            break;
         }

         case 0x49454e44: { // IEND
            stbi__uint32 raw_len, bpl;
            if (first) return stbi__errpf("first not IHDR");
            if (scan != 0) {
               s->img_n = pal_img_n;
               return 1;
            }
            if (ioff == 0) return stbi__errpf("no IDAT");
            bpl = (s->img_x * z->depth + 7) / 8;
            raw_len = bpl * s->img_y * s->img_n + s->img_y;
            z->expanded = stbi__zlib_decode_malloc(z->idata, ioff, (int*)&raw_len);
            if (z->expanded == NULL) return 0;
            free(z->idata);
            z->idata = NULL;
            if ((req_comp == s->img_n+1 && req_comp != 3 && !pal_img_n) || has_trans)
               s->img_out_n = s->img_n + 1;
            else
               s->img_out_n = s->img_n;
            if (!stbi__create_png_image_raw(z, z->expanded, raw_len, s->img_out_n, s->img_x, s->img_y, z->depth, color))
               return 0;
            if (pal_img_n) {
               s->img_n = pal_img_n;
               s->img_out_n = pal_img_n;
               if (req_comp >= 3) s->img_out_n = req_comp;
               // expand palette
               stbi__uint8 *temp = z->out;
               z->out = (stbi__uint8*)malloc(s->img_x * s->img_y * s->img_out_n);
               if (!z->out) { free(temp); return stbi__errpf("outofmem"); }
               for (i = 0; i < s->img_x * s->img_y; ++i) {
                  int idx = temp[i];
                  z->out[i*s->img_out_n+0] = palette[idx*4+0];
                  z->out[i*s->img_out_n+1] = palette[idx*4+1];
                  z->out[i*s->img_out_n+2] = palette[idx*4+2];
                  if (s->img_out_n == 4) z->out[i*4+3] = palette[idx*4+3];
               }
               free(temp);
            }
            free(z->expanded);
            z->expanded = NULL;
            return 1;
         }

         default:
            if (first) return stbi__errpf("first not IHDR");
            if ((c.type & (1 << 29)) == 0) return stbi__errpf("invalid chunk");
            stbi__skip(s, c.length);
            break;
      }
      stbi__get32be(s); // CRC
   }
}

static void *stbi__do_png(stbi__png *p, int *x, int *y, int *n, int req_comp)
{
   void *result = NULL;
   if (req_comp < 0 || req_comp > 4) return stbi__errpuc("bad req_comp");
   if (stbi__parse_png_file(p, 0, req_comp)) {
      if (p->depth <= 8) {
         result = p->out;
      }
      *x = p->s->img_x;
      *y = p->s->img_y;
      if (n) *n = p->s->img_n;
   }
   free(p->expanded);
   free(p->idata);
   return result;
}

static void *stbi__png_load(stbi__context *s, int *x, int *y, int *comp, int req_comp)
{
   stbi__png p;
   p.s = s;
   return stbi__do_png(&p, x, y, comp, req_comp);
}

STBIDEF stbi_uc *stbi_load_from_memory(stbi_uc const *buffer, int len, int *x, int *y, int *comp, int req_comp)
{
   stbi__context s;
   stbi__start_mem(&s, buffer, len);
   return (stbi_uc*)stbi__png_load(&s, x, y, comp, req_comp);
}

STBIDEF stbi_uc *stbi_load(char const *filename, int *x, int *y, int *comp, int req_comp)
{
   FILE *f = fopen(filename, "rb");
   if (!f) return stbi__errpuc("can't open file");
   
   fseek(f, 0, SEEK_END);
   long len = ftell(f);
   fseek(f, 0, SEEK_SET);
   
   stbi_uc *buffer = (stbi_uc*)malloc(len);
   if (!buffer) { fclose(f); return stbi__errpuc("outofmem"); }
   
   fread(buffer, 1, len, f);
   fclose(f);
   
   stbi_uc *result = stbi_load_from_memory(buffer, (int)len, x, y, comp, req_comp);
   free(buffer);
   return result;
}

#endif // STB_IMAGE_IMPLEMENTATION
