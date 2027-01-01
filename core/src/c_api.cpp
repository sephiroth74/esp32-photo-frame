#include "photoframe.h"
#include "photoframe/pfr.h"
#include "photoframe/render.h"
#include "photoframe/small.h"
#include <cstring>
#include <new>

using namespace pf;

struct pf_image {
  const Panel *panel;
  uint8_t rotation;
  int width; // of the incoming photo
  Frame frame;
  Renderer renderer;
  Buffer<uint8_t> row, out;
  PfrDetails details = {};
  uint8_t drawn = 0;
};

void pf_default_options(pf_options *options, const char *panel_id) {
  const Panel *panel = find_panel(panel_id);
  const RenderOptions from = panel ? suggested_options(*panel) : RenderOptions{};
  *options = {};
  options->exif = from.exif;
  options->dither = int32_t(from.dither);
  options->strength = from.strength;
  options->brightness = from.brightness;
  options->contrast = from.contrast;
  options->saturation = from.saturation;
}

pf_image *pf_image_create(const char *panel_id, int rotation) {
  const Panel *panel = find_panel(panel_id);
  pf_image *image = panel ? new (std::nothrow) pf_image{panel, uint8_t(rotation & 3), 0, {}, {}, {}, {}} : nullptr;
  if (image && image->frame.create(*panel) != Status::Ok) {
    delete image;
    return nullptr;
  }
  return image;
}

void pf_image_free(pf_image *image) { delete image; }
int pf_image_width(const pf_image *image) { return image->panel->viewer(image->rotation).w; }
int pf_image_height(const pf_image *image) { return image->panel->viewer(image->rotation).h; }

int pf_image_begin(pf_image *image, int width, int height, const pf_options *o) {
  if (o->dither < 0 || o->dither > int(Dither::Ordered))
    return int(Status::BadArgument);
  RenderOptions options;
  options.rotation = image->rotation;
  options.exif = o->exif < 1 || o->exif > 8 ? 1 : uint8_t(o->exif);
  options.dest = {o->dest_x, o->dest_y, o->dest_w, o->dest_h};
  options.focus = {o->focus_x, o->focus_y, o->focus_w, o->focus_h};
  options.palette = o->measured_palette ? image->panel->measured : nullptr;
  options.dither = Dither(o->dither);
  options.strength = o->strength;
  options.brightness = o->brightness;
  options.contrast = o->contrast;
  options.saturation = o->saturation;
  const Status status = image->renderer.begin(*image->panel, {width, height}, options, image->frame);
  if (status == Status::Ok && !image->row.resize(size_t(width) * 3))
    return int(Status::OutOfMemory);
  image->width = width;
  return int(status);
}

int pf_image_rows(pf_image *image, const uint8_t *pixels, int rows, int channels) {
  if (channels != 3 && channels != 4)
    return int(Status::BadArgument);
  for (int y = 0; y < rows; y++, pixels += size_t(image->width) * channels) {
    const uint8_t *rgb = pixels;
    if (channels == 4) { // transparent parts become white, like paper
      uint8_t *out = image->row.data();
      for (int x = 0; x < image->width; x++) {
        const uint8_t *p = pixels + size_t(x) * 4;
        for (int k = 0; k < 3; k++)
          *out++ = uint8_t((p[k] * p[3] + 255 * (255 - p[3]) + 127) / 255);
      }
      rgb = image->row.data();
    }
    image->renderer.push(rgb);
  }
  return int(Status::Ok);
}

int pf_image_complete(const pf_image *image) { return image->renderer.complete(); }

int pf_image_open(pf_image *image, const uint8_t *file, size_t size) {
  PfrReader reader(image->frame, image->panel);
  Status status = reader.feed(file, size);
  if (status == Status::Ok)
    status = reader.finish();
  if (status == Status::Ok)
    image->rotation = reader.header().rotation & 3;
  return int(status);
}

int pf_image_describe(pf_image *image, const char *file, int year, int month, int day) {
  return int(image->details.add(file, {year, month, day, 0}) ? Status::Ok : Status::BadArgument);
}

void pf_image_set_drawn(pf_image *image, int drawn) { image->drawn = uint8_t(drawn & (kDateDrawn | kNameDrawn)); }

const uint8_t *pf_image_encode(pf_image *image, size_t *size) {
  PfrHeader header = pfr_header_for(image->frame, image->rotation);
  header.drawn = image->drawn;
  JpegWriter small;
  PfrThumbnail thumbnail;
  if (shrink_frame(image->frame, image->rotation, *image->panel, small) == Status::Ok)
    thumbnail = {small.data(), small.bytes()};
  if (!pfr_encode(image->frame, header, image->out, image->details, thumbnail))
    return nullptr;
  *size = image->out.size();
  return image->out.data();
}

const uint8_t *pf_image_preview(pf_image *image, size_t *size) {
  const Size view = image->panel->viewer(image->rotation);
  if (!image->out.resize(size_t(view.w) * view.h * 4))
    return nullptr;
  uint8_t *out = image->out.data();
  for (int y = 0; y < view.h; y++)
    for (int x = 0; x < view.w; x++) {
      const Point p = to_native({x, y}, image->panel->native(), image->rotation);
      const InkColor &c = image->panel->ideal->find(image->frame.get(p.x, p.y));
      *out++ = c.r, *out++ = c.g, *out++ = c.b, *out++ = 255;
    }
  *size = image->out.size();
  return image->out.data();
}

const char *pf_error(int code) { return to_string(Status(code)); }
void *pf_alloc(size_t size) { return allocate(size); }
void pf_free(void *ptr) { release(ptr); }
