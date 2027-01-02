// Names of photos, and the order in which photos come. For those on the card and for those on Google Drive.
#pragma once
#include "photoframe/library.h"

namespace pf {

inline char lower(char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : c; }

bool ends_with(const char *name, const char *extension); // in small letters. Not if there is nothing before it
bool is_pfr(const char *name);
bool is_photo(const char *name); // JPEG or PNG
bool is_other_picture(const char *name);

// The order people expect: photo 9 before photo 10, and no difference between capital and small letters.
int compare_names(const char *a, const char *b);

uint64_t mix(uint64_t v);
uint64_t hash_path(const char *path); // also the name of the converted copy

// Adds "/name" to a path of the given capacity. false if it does not fit.
bool append(char *path, size_t capacity, const char *name);

// Without what a card does not accept in a name. from: only its first letters are read. otherwise: if nothing is left.
constexpr size_t kLongestTidyName = Library::kLongestName;
void tidy_name(const char *from, size_t length, size_t longest, const char *otherwise, char (&out)[kLongestTidyName + 1]);
// How long a name is without its extension.
size_t stem_length(const char *name);

// Photos come in order of key and then of name. The key depends on the round: see PhotoPosition.
uint64_t turn_key(PhotoOrder order, uint32_t round, const char *path);
bool turn_before(uint64_t key_a, const char *a, uint64_t key_b, const char *b);

} // namespace pf
