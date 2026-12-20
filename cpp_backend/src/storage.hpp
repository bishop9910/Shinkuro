#pragma once

#include <cstdio>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <utility>

#ifdef _WIN32
#include <io.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace shinkuro {

struct VaultError : std::runtime_error {
  std::string code;
  VaultError(std::string c, const std::string& msg) : std::runtime_error(msg), code(std::move(c)) {}
};

#ifdef SHINKURO_TEST_FAULTS
inline int fail_after_writes = -1;
#endif

inline void write_bytes(FILE* f, const void* data, size_t n) {
#ifdef SHINKURO_TEST_FAULTS
  if (fail_after_writes >= 0 && fail_after_writes-- == 0)
    throw VaultError("IO_ERROR", "模拟磁盘空间不足");
#endif
  if (n && (std::fwrite(data, 1, n, f) != n || std::ferror(f)))
    throw VaultError("IO_ERROR", "写入失败，请检查磁盘空间");
}

inline void fsync_file(FILE* f) {
  if (std::fflush(f) != 0 || std::ferror(f))
    throw VaultError("IO_ERROR", "刷新文件失败");
#ifdef _WIN32
  if (_commit(_fileno(f)) != 0)
#else
  if (::fsync(fileno(f)) != 0)
#endif
    throw VaultError("IO_ERROR", "同步文件失败");
}

inline void finish_write(FILE*& f) {
  fsync_file(f);
  if (std::fclose(std::exchange(f, nullptr)) != 0)
    throw VaultError("IO_ERROR", "关闭文件失败");
}

#ifndef _WIN32
inline void sync_parent(const std::filesystem::path& path) {
  auto dir = path.parent_path();
  int fd = ::open(dir.empty() ? "." : dir.c_str(), O_RDONLY | O_DIRECTORY);
  if (fd < 0) throw VaultError("IO_ERROR", "无法打开父目录");
  int result = ::fsync(fd);
  if (::close(fd) || result) throw VaultError("IO_ERROR", "同步目录失败");
}
#endif

}  // namespace shinkuro
