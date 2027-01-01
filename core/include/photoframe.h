/* C interface of the engine, for the browser (WebAssembly) and for native apps.
   Usage: create, then begin and rows for each photo, finally encode. Two photos with different dest make a pair. */
#ifndef PHOTOFRAME_H
#define PHOTOFRAME_H
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct pf_image pf_image;

typedef struct {
  int32_t exif;                         /* orientation 1..8; 1 if the photo is already upright */
  int32_t dest_x, dest_y, dest_w, dest_h; /* area to fill, as seen by the viewer; w = 0: whole screen */
  float focus_x, focus_y, focus_w, focus_h; /* area not to cut off, in fractions 0..1; w = 0: center */
  int32_t dither;                       /* 0 Floyd-Steinberg, 1 Atkinson, 2 Stucki, 3 Jarvis, 4 ordered */
  int32_t measured_palette;             /* 1 = real colors of the panel, if known */
  float strength, brightness, contrast, saturation;
} pf_options;

/* Suggested values for a panel. Brightness, contrast, saturation and strength: 1 = unchanged. */
void pf_default_options(pf_options *options, const char *panel);

/* Blank screen for a panel, for example "GDEP073E01". rotation: 0..3 quarter turns. NULL if there is no such panel. */
pf_image *pf_image_create(const char *panel, int rotation);
void pf_image_free(pf_image *image);
int pf_image_width(const pf_image *image); /* as seen by the viewer */
int pf_image_height(const pf_image *image);

/* Starts a photo of width x height. 0 = ok, otherwise an error code. */
int pf_image_begin(pf_image *image, int width, int height, const pf_options *options);
/* Adds rows from top to bottom. channels: 3 = RGB, 4 = RGBA (like the browser canvas). */
int pf_image_rows(pf_image *image, const uint8_t *pixels, int rows, int channels);
int pf_image_complete(const pf_image *image); /* 1 when the whole photo has arrived */

/* Opens a finished .pfr1 file, to see it with pf_image_preview. The image turns as the file says, so its width and height may
   change. 0 = ok, otherwise an error code. */
int pf_image_open(pf_image *image, const uint8_t *file, size_t size);

/* Which photo this is, or the two of a pair: file is the original name without folders, in UTF-8; year 0 = unknown date. The
   frame writes them over the image, unless drawn says that they are already there. */
int pf_image_describe(pf_image *image, const char *file, int year, int month, int day);
enum { PF_DATE_DRAWN = 1, PF_NAME_DRAWN = 2 };
void pf_image_set_drawn(pf_image *image, int drawn);
/* Finished .pfr1 file. The pointer is valid until the next call on the same image. NULL if memory runs out. */
const uint8_t *pf_image_encode(pf_image *image, size_t *size);
/* RGBA preview, width x height as seen by the viewer. Same lifetime. */
const uint8_t *pf_image_preview(pf_image *image, size_t *size);

const char *pf_error(int code);
void *pf_alloc(size_t size); /* to pass data from the browser */
void pf_free(void *ptr);

#ifdef __cplusplus
}
#endif
#endif
