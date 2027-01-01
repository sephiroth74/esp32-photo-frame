// Files: to read, wherever they are, and to write.
#pragma once
#include "photoframe/base.h"

namespace pf {

class Reader {
public:
  virtual ~Reader() = default;
  virtual size_t size() const = 0;
  // Fewer bytes than requested only when the file ends, or when it cannot be read any further: see failed().
  virtual size_t read(uint8_t *to, size_t bytes) = 0;
  virtual bool seek(size_t position) = 0;
  virtual bool failed() const { return false; }
};

class MemoryReader final : public Reader {
public:
  MemoryReader(const uint8_t *data, size_t size) : data_(data), size_(size) {}
  size_t size() const override { return size_; }
  size_t read(uint8_t *to, size_t bytes) override;
  bool seek(size_t position) override;

private:
  const uint8_t *data_;
  size_t size_, at_ = 0;
};

// Reads the card in large blocks, much faster than small ones.
class FileReader final : public Reader {
public:
  static constexpr size_t kBlock = 16 * 1024;

  FileReader() = default;
  ~FileReader() override { close(); }
  FileReader(const FileReader &) = delete;
  FileReader &operator=(const FileReader &) = delete;

  Status open(const char *path); // ReadFailed, also when the file does not exist
  void close();
  size_t size() const override { return size_; }
  int64_t modified() const { return modified_; } // date of the last change
  size_t read(uint8_t *to, size_t bytes) override;
  bool seek(size_t position) override;
  bool failed() const override { return failed_; }

private:
  int file_ = -1;
  size_t size_ = 0;
  int64_t modified_ = 0;
  Buffer<uint8_t> block_;
  size_t start_ = 0, filled_ = 0, at_ = 0; // position of the block in the file, its bytes, position inside it
  bool failed_ = false;
};

struct FilePart {
  const uint8_t *data;
  size_t bytes;
};
// Writes the parts one after the other: the whole file, or nothing. If the power goes out halfway, only the temporary one is left.
bool write_file(const char *temporary, const char *path, const FilePart *parts, int count);

} // namespace pf
