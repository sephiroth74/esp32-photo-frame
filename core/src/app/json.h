// The JSON library, with the same options in every file that uses it. Only what is needed: it also keeps the code small.
#pragma once
#define ARDUINOJSON_ENABLE_ARDUINO_STRING 0
#define ARDUINOJSON_ENABLE_ARDUINO_STREAM 0
#define ARDUINOJSON_ENABLE_ARDUINO_PRINT 0
#define ARDUINOJSON_ENABLE_STD_STREAM 0
#define ARDUINOJSON_ENABLE_STD_STRING 0
#include "arduinojson/ArduinoJson.h"
#include "photoframe/base.h"

namespace pf {

// false if memory runs out. The text ends with a zero, included in text.size().
template <typename Document> bool write_json(const Document &document, Buffer<char> &text) {
  const size_t length = measureJson(document);
  return !document.overflowed() && text.resize(length + 1) && serializeJson(document, text.data(), text.size()) == length;
}

} // namespace pf
