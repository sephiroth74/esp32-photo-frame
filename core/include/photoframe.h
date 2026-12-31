/* Interfaccia C del motore, per il browser (WebAssembly) e per le app native.
   Uso: create, poi per ogni foto begin e righe, infine encode. Due foto con dest diverse fanno una coppia. */
#ifndef PHOTOFRAME_H
#define PHOTOFRAME_H
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct pf_image pf_image;

typedef struct {
  int32_t exif;                         /* orientamento 1..8; 1 se la foto è già dritta */
  int32_t dest_x, dest_y, dest_w, dest_h; /* zona da riempire, vista da chi guarda; w = 0: tutto lo schermo */
  float focus_x, focus_y, focus_w, focus_h; /* zona da non tagliare, in frazioni 0..1; w = 0: centro */
  int32_t dither;                       /* 0 Floyd-Steinberg, 1 Atkinson, 2 Stucki, 3 Jarvis, 4 ordered */
  int32_t measured_palette;             /* 1 = colori reali del pannello, se si conoscono */
  float strength, brightness, contrast, saturation;
} pf_options;

void pf_default_options(pf_options *options);

/* Schermo bianco per un pannello, per esempio "GDEP073E01". rotation: 0..3 quarti di giro. NULL se non esiste. */
pf_image *pf_image_create(const char *panel, int rotation);
void pf_image_free(pf_image *image);
int pf_image_width(const pf_image *image); /* viste da chi guarda */
int pf_image_height(const pf_image *image);

/* Inizia una foto larga width e alta height. 0 = ok, altrimenti un codice di errore. */
int pf_image_begin(pf_image *image, int width, int height, const pf_options *options);
/* Aggiunge righe dall'alto al basso. channels: 3 = RGB, 4 = RGBA (come il canvas del browser). */
int pf_image_rows(pf_image *image, const uint8_t *pixels, int rows, int channels);
int pf_image_complete(const pf_image *image); /* 1 quando la foto è arrivata tutta */

/* File .pfr1 pronto. Il puntatore vale fino alla prossima chiamata sulla stessa immagine. NULL se manca memoria. */
const uint8_t *pf_image_encode(pf_image *image, size_t *size);
/* Anteprima RGBA, width x height come la vede chi guarda. Stessa durata. */
const uint8_t *pf_image_preview(pf_image *image, size_t *size);

const char *pf_error(int code);
void *pf_alloc(size_t size); /* per passare dati dal browser */
void pf_free(void *ptr);

#ifdef __cplusplus
}
#endif
#endif
