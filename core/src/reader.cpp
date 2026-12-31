#include "photoframe/reader.h"
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace pf {

size_t MemoryReader::read(uint8_t *to, size_t bytes) {
  bytes = bytes < size_ - at_ ? bytes : size_ - at_;
  std::memcpy(to, data_ + at_, bytes);
  at_ += bytes;
  return bytes;
}

bool MemoryReader::seek(size_t position) {
  if (position > size_)
    return false;
  at_ = position;
  return true;
}

Status FileReader::open(const char *path) {
  close();
  struct stat info;
  file_ = ::open(path, O_RDONLY);
  if (file_ < 0 || fstat(file_, &info) != 0 || !S_ISREG(info.st_mode)) {
    close();
    return Status::ReadFailed;
  }
  size_ = size_t(info.st_size);
  modified_ = int64_t(info.st_mtime);
  return block_.resize(kBlock) ? Status::Ok : Status::OutOfMemory;
}

void FileReader::close() {
  if (file_ >= 0)
    ::close(file_);
  file_ = -1;
  block_.resize(0);
  size_ = start_ = filled_ = at_ = 0;
  failed_ = false;
}

size_t FileReader::read(uint8_t *to, size_t bytes) {
  size_t done = 0;
  while (done < bytes) {
    if (at_ == filled_) {
      start_ += filled_;
      at_ = filled_ = 0;
      const ssize_t count = failed_ || file_ < 0 ? 0 : ::read(file_, block_.data(), kBlock);
      failed_ |= count < 0 || (count == 0 && start_ < size_);
      if (count <= 0)
        break;
      filled_ = size_t(count);
    }
    const size_t some = bytes - done < filled_ - at_ ? bytes - done : filled_ - at_;
    std::memcpy(to + done, block_.data() + at_, some);
    done += some;
    at_ += some;
  }
  return done;
}

bool FileReader::seek(size_t position) {
  if (position >= start_ && position <= start_ + filled_) {
    at_ = position - start_;
    return true;
  }
  if (position > size_ || file_ < 0)
    return false;
  // From the start of a block: the card is slower in the middle of a sector.
  const size_t from = position / kBlock * kBlock;
  if (lseek(file_, off_t(from), SEEK_SET) != off_t(from)) {
    failed_ = true;
    return false;
  }
  start_ = from;
  at_ = filled_ = 0;
  uint8_t skipped[64];
  for (size_t left = position - from; left > 0;) {
    const size_t some = left < sizeof(skipped) ? left : sizeof(skipped);
    if (read(skipped, some) != some)
      return false;
    left -= some;
  }
  return true;
}

} // namespace pf
