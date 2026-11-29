/* Spec 068: what src/image.c shares with the two files that include vendored code (src/image_wuffs.c,
 * src/image_stbw.c). Those are compiled without vo.h, so this header stands alone. */
#ifndef VO_IMAGE_H
#define VO_IMAGE_H
#include <stddef.h>
#include <stdint.h>

#define IMG_JPEG 1
#define IMG_PNG 2

/* The work area (image.c). img_alloc never returns 0: when the area is full the call in progress ends
   with image_too_large (a non-local exit), which is what lets the encoder run unchecked. */
void *img_alloc(size_t n);
void *img_realloc(void *p, size_t old, size_t n);

/* The decoder (image_wuffs.c). A message is the decoder's own text ("#jpeg: bad SOS marker"). */
typedef struct ImgHead {
    uint32_t w, h; /* as stored in the file */
    int alpha;     /* whether a pixel can be less than opaque */
    uint64_t work; /* the work buffer the decoder asks for, in bytes */
} ImgHead;
extern const char img_more[]; /* img_dec_frame: give more of the input */
size_t img_dec_size(void);
/* Reads the header of in[0..n) into the state dec (img_dec_size bytes, zeroed): 0, or a message. */
const char *img_dec_head(void *dec, int format, const uint8_t *in, size_t n, ImgHead *head);
/* Decodes into px (w * h * (alpha ? 4 : 3) bytes, RGB or RGBA) with the input visible up to `upto`
   bytes: 0 when the picture is complete, img_more when it needs input beyond upto, or a message. */
const char *img_dec_frame(void *dec, uint8_t *px, size_t pxn, uint8_t *work, size_t workn, size_t upto);

/* The encoder (image_stbw.c): 1 when written. JPEG calls put with pieces in order; PNG calls it once. */
typedef void ImgPut(void *ctx, void *data, int n);
int img_enc_jpeg(ImgPut *put, int w, int h, const uint8_t *rgb);
int img_enc_png(ImgPut *put, int w, int h, int channels, const uint8_t *px);
#endif
