/* Spec 068 (research R2): the JPEG and PNG encoders of stb_image_write, vendored unmodified in
 * third_party/stb. Its memory comes from the image work area, whose img_alloc never returns 0. The
 * JPEG encoder computes in float with + - * / only; with -ffp-contract=off the bytes are the same on
 * every platform (the golden cases of tests/cases/image hold their hashes). */
#include "image.h"

static int abs(int x) /* (the PNG filter choice; not in the shim) */
{
    return x < 0 ? -x : x;
}
#define frexp(v, e) (*(e) = 0, (v)) /* only the HDR writer calls it: dead code here */

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#define STBI_WRITE_NO_STDIO
#define STBIW_ASSERT(x) ((void)0)
#define STBIW_MALLOC(n) img_alloc(n)
#define STBIW_REALLOC_SIZED(p, old, n) img_realloc(p, old, n)
#define STBIW_FREE(p) ((void)(p))
#include "../third_party/stb/stb_image_write.h"

int img_enc_jpeg(ImgPut *put, int w, int h, const uint8_t *rgb)
{
    return stbi_write_jpg_to_func(put, 0, w, h, 3, rgb, 85);
}

int img_enc_png(ImgPut *put, int w, int h, int channels, const uint8_t *px)
{
    return stbi_write_png_to_func(put, 0, w, h, channels, px, w * channels);
}
