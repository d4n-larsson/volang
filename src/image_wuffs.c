/* Spec 068 (research R1): the Wuffs decoders for JPEG and PNG, vendored unmodified in
 * third_party/wuffs and configured here: static functions, no CPU-specific code (one C path on every
 * platform), only the modules and destination pixel formats std.image uses. Wuffs allocates nothing
 * and uses no floating point; the state, the work buffer and the pixels are the caller's (image.c). */
#include "image.h"

/* Only the ..._alloc helpers call these, and nothing calls the helpers (the shim's declarations are
   read first, so the macros do not touch them). */
#include <stdlib.h>
#define calloc(n, size) ((void *)0)
#define free(p) ((void)(p))

#define WUFFS_IMPLEMENTATION
#define WUFFS_CONFIG__STATIC_FUNCTIONS
#define WUFFS_CONFIG__AVOID_CPU_ARCH
#define WUFFS_CONFIG__MODULES
#define WUFFS_CONFIG__MODULE__ADLER32
#define WUFFS_CONFIG__MODULE__BASE
#define WUFFS_CONFIG__MODULE__CRC32
#define WUFFS_CONFIG__MODULE__DEFLATE
#define WUFFS_CONFIG__MODULE__JPEG
#define WUFFS_CONFIG__MODULE__PNG
#define WUFFS_CONFIG__MODULE__ZLIB
#define WUFFS_CONFIG__DST_PIXEL_FORMAT__ENABLE_ALLOWLIST
#define WUFFS_CONFIG__DST_PIXEL_FORMAT__ALLOW_RGB
#define WUFFS_CONFIG__DST_PIXEL_FORMAT__ALLOW_RGBA_NONPREMUL
#include "../third_party/wuffs/wuffs-v0.4.c"

const char img_more[] = "more";

typedef struct Dec {
    int format;
    size_t n;
    wuffs_base__io_buffer src;
    wuffs_base__image_config ic;
    wuffs_base__pixel_buffer pb;
    int framing; /* the pixel buffer is set */
    union {
        wuffs_jpeg__decoder jpeg;
        wuffs_png__decoder png;
    } d;
} Dec;

size_t img_dec_size(void)
{
    return sizeof(Dec);
}

const char *img_dec_head(void *dec, int format, const uint8_t *in, size_t n, ImgHead *head)
{
    Dec *s = dec;
    wuffs_base__status st;
    s->format = format;
    s->n = n;
    s->src = wuffs_base__ptr_u8__reader((uint8_t *)in, n, true);
    if (format == IMG_JPEG) {
        st = wuffs_jpeg__decoder__initialize(&s->d.jpeg, sizeof s->d.jpeg, WUFFS_VERSION,
                                             WUFFS_INITIALIZE__ALREADY_ZEROED);
        if (!st.repr) st = wuffs_jpeg__decoder__decode_image_config(&s->d.jpeg, &s->ic, &s->src);
        if (!st.repr) head->work = wuffs_jpeg__decoder__workbuf_len(&s->d.jpeg).max_incl;
    } else {
        st = wuffs_png__decoder__initialize(&s->d.png, sizeof s->d.png, WUFFS_VERSION,
                                            WUFFS_INITIALIZE__ALREADY_ZEROED);
        if (!st.repr) st = wuffs_png__decoder__decode_image_config(&s->d.png, &s->ic, &s->src);
        if (!st.repr) head->work = wuffs_png__decoder__workbuf_len(&s->d.png).max_incl;
    }
    if (st.repr) return st.repr;
    head->w = wuffs_base__pixel_config__width(&s->ic.pixcfg);
    head->h = wuffs_base__pixel_config__height(&s->ic.pixcfg);
    head->alpha = !wuffs_base__image_config__first_frame_is_opaque(&s->ic);
    return 0;
}

const char *img_dec_frame(void *dec, uint8_t *px, size_t pxn, uint8_t *work, size_t workn, size_t upto)
{
    Dec *s = dec;
    wuffs_base__status st;
    if (!s->framing) {
        uint32_t w = wuffs_base__pixel_config__width(&s->ic.pixcfg);
        uint32_t h = wuffs_base__pixel_config__height(&s->ic.pixcfg);
        int alpha = !wuffs_base__image_config__first_frame_is_opaque(&s->ic);
        wuffs_base__pixel_config__set(&s->ic.pixcfg,
                                      alpha ? WUFFS_BASE__PIXEL_FORMAT__RGBA_NONPREMUL : WUFFS_BASE__PIXEL_FORMAT__RGB,
                                      WUFFS_BASE__PIXEL_SUBSAMPLING__NONE, w, h);
        st = wuffs_base__pixel_buffer__set_from_slice(&s->pb, &s->ic.pixcfg, wuffs_base__make_slice_u8(px, pxn));
        if (st.repr) return st.repr;
        s->framing = 1;
    }
    if (upto > s->n) upto = s->n;
    if (upto < s->src.meta.ri) upto = s->src.meta.ri;
    s->src.meta.wi = upto;
    s->src.meta.closed = upto == s->n;
    wuffs_base__slice_u8 wb = wuffs_base__make_slice_u8(work, workn);
    if (s->format == IMG_JPEG)
        st = wuffs_jpeg__decoder__decode_frame(&s->d.jpeg, &s->pb, &s->src, WUFFS_BASE__PIXEL_BLEND__SRC, wb, 0);
    else
        st = wuffs_png__decoder__decode_frame(&s->d.png, &s->pb, &s->src, WUFFS_BASE__PIXEL_BLEND__SRC, wb, 0);
    if (st.repr == wuffs_base__suspension__short_read && upto < s->n) return img_more;
    return st.repr;
}
