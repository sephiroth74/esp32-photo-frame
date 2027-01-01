#include "photo.h"
#import <Foundation/Foundation.h>
#import <ImageIO/ImageIO.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#import <Vision/Vision.h>
#include <algorithm>
#include <cstdio>

static CGImageSourceRef open_source(const std::filesystem::path &file) {
  NSURL *url = [NSURL fileURLWithFileSystemRepresentation:file.c_str() isDirectory:NO relativeToURL:nil];
  return CGImageSourceCreateWithURL((__bridge CFURLRef)url, nullptr);
}

static bool read_properties(CGImageSourceRef source, Photo &photo) {
  NSDictionary *info = CFBridgingRelease(CGImageSourceCopyPropertiesAtIndex(source, 0, nullptr));
  photo.stored = {[info[(__bridge NSString *)kCGImagePropertyPixelWidth] intValue],
                  [info[(__bridge NSString *)kCGImagePropertyPixelHeight] intValue]};
  const int orientation = [info[(__bridge NSString *)kCGImagePropertyOrientation] intValue];
  photo.exif = orientation >= 1 && orientation <= 8 ? uint8_t(orientation) : 1;
  NSString *taken = info[(__bridge NSString *)kCGImagePropertyExifDictionary][(__bridge NSString *)kCGImagePropertyExifDateTimeOriginal];
  pf::Date date;
  if (taken && std::sscanf(taken.UTF8String, "%4d:%2d:%2d", &date.year, &date.month, &date.day) == 3)
    photo.taken = date;
  return photo.stored.w > 0 && photo.stored.h > 0;
}

bool is_photo(const std::filesystem::path &file) {
  @autoreleasepool {
    NSString *ext = [NSString stringWithUTF8String:file.extension().c_str()];
    if (ext.length < 2)
      return false;
    UTType *type = [UTType typeWithFilenameExtension:[ext substringFromIndex:1]];
    return [type conformsToType:UTTypeImage] && ![type conformsToType:UTTypeSVG];
  }
}

bool probe_photo(const std::filesystem::path &file, Photo &photo) {
  @autoreleasepool {
    CGImageSourceRef source = open_source(file);
    if (!source)
      return false;
    const bool ok = CGImageSourceGetCount(source) > 0 && read_properties(source, photo);
    CFRelease(source);
    return ok;
  }
}

// Area containing all the faces, on the upright photo.
static pf::RectF find_all_faces(CGImageRef image, uint8_t exif) {
  VNDetectFaceRectanglesRequest *request = [[VNDetectFaceRectanglesRequest alloc] init];
  VNImageRequestHandler *handler = [[VNImageRequestHandler alloc] initWithCGImage:image
                                                                     orientation:CGImagePropertyOrientation(exif)
                                                                         options:@{}];
  CGRect all = CGRectNull;
  if ([handler performRequests:@[ request ] error:nil])
    for (VNFaceObservation *face in request.results)
      all = CGRectUnion(all, face.boundingBox);
  if (CGRectIsNull(all))
    return {};
  // Vision measures from the bottom, we measure from the top.
  return {float(all.origin.x), float(1 - all.origin.y - all.size.height), float(all.size.width), float(all.size.height)};
}

bool load_photo(const std::filesystem::path &file, bool find_faces, Photo &photo) {
  @autoreleasepool {
    CGImageSourceRef source = open_source(file);
    if (!source)
      return false;
    CGImageRef image = CGImageSourceGetCount(source) > 0 && read_properties(source, photo)
                           ? CGImageSourceCreateImageAtIndex(source, 0, nullptr)
                           : nullptr;
    // A file cut in half still gives an image, gray in the missing part: better to reject it.
    const bool whole = image && CGImageSourceGetStatusAtIndex(source, 0) == kCGImageStatusComplete;
    CFRelease(source);
    if (!whole) {
      CGImageRelease(image);
      return false;
    }
    const int w = photo.stored.w = int(CGImageGetWidth(image)), h = photo.stored.h = int(CGImageGetHeight(image));
    std::vector<uint8_t> rgbx(size_t(w) * h * 4);
    CGColorSpaceRef srgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB); // iPhone photos are in Display P3
    CGContextRef context = CGBitmapContextCreate(rgbx.data(), w, h, 8, size_t(w) * 4, srgb, uint32_t(kCGImageAlphaNoneSkipLast));
    CGColorSpaceRelease(srgb);
    if (context) {
      CGContextSetRGBFillColor(context, 1, 1, 1, 1);
      CGContextFillRect(context, CGRectMake(0, 0, w, h));
      CGContextDrawImage(context, CGRectMake(0, 0, w, h), image);
      CGContextRelease(context);
      photo.rgb.resize(size_t(w) * h * 3);
      for (size_t i = 0; i < size_t(w) * h; i++)
        std::copy_n(&rgbx[i * 4], 3, &photo.rgb[i * 3]);
      if (find_faces)
        photo.faces = find_all_faces(image, photo.exif);
    }
    CGImageRelease(image);
    return context != nullptr;
  }
}
