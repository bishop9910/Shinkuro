#include "index.hpp"

#include <algorithm>
#include <cstring>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace shinkuro {

namespace {

constexpr char INDEX_MAGIC[8] = {'S', 'K', 'I', 'D', 'X', '0', '0', '3'};
constexpr uint32_t INDEX_VERSION = 3;
constexpr size_t PAGE_SIZE = 4096;      // plaintext page payload
constexpr size_t NONCE_SIZE = 12;
constexpr size_t TAG_SIZE = 16;
constexpr size_t PAGE_SLOT = NONCE_SIZE + PAGE_SIZE + TAG_SIZE;  // 4124
constexpr size_t SUPER_PAYLOAD = 64;
constexpr size_t SUPER_SLOT = NONCE_SIZE + SUPER_PAYLOAD + TAG_SIZE + 4;  // 96 (padded)
constexpr size_t HEADER_SIZE = 64;  // magic8 + ver4 + token32 + page_size4 + reserved16
constexpr size_t DATA_START = HEADER_SIZE + 2 * SUPER_SLOT;              // 256
constexpr size_t FILE_ID_SIZE = 16;
constexpr size_t PAIR_TOKEN_SIZE = 32;
constexpr uint64_t MAX_PAGES = (1ull << 40) / PAGE_SLOT;  // sanity cap on page ids

#ifdef _WIN32
std::string win32_last_error() {
  DWORD err = GetLastError();
  if (err == 0) return "未知错误";
  char buf[512] = {0};
  FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, err,
                 MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), buf, sizeof(buf), nullptr);
  std::string msg(buf);
  while (!msg.empty() && (msg.back() == '\r' || msg.back() == '\n' || msg.back() == ' '))
    msg.pop_back();
  return "(" + std::to_string(err) + ") " + msg;
}
#endif

// ---- Unicode-safe binary file opening ----
FILE* fopen_path(const std::filesystem::path& p, const char* mode) {
#ifdef _WIN32
  std::wstring wm;
  for (const char* c = mode; *c; c++)
    wm.push_back(static_cast<wchar_t>(static_cast<unsigned char>(*c)));
  return _wfopen(win_extended_path(p).c_str(), wm.c_str());
#else
  return std::fopen(p.string().c_str(), mode);
#endif
}

void file_seek(FILE* f, uint64_t off) {
#ifdef _WIN32
  if (_fseeki64(f, static_cast<int64_t>(off), SEEK_SET) != 0)
#else
  if (fseeko(f, static_cast<off_t>(off), SEEK_SET) != 0)
#endif
    throw VaultError("IO_ERROR", "索引文件定位失败");
}

void read_bytes(FILE* f, void* data, size_t n) {
  if (n > 0 && std::fread(data, 1, n, f) != n) throw VaultError("IO_ERROR", "索引读取失败");
}

void write_u32(FILE* f, uint32_t v) {
  uint8_t b[4] = {static_cast<uint8_t>(v & 0xFF), static_cast<uint8_t>((v >> 8) & 0xFF),
                  static_cast<uint8_t>((v >> 16) & 0xFF), static_cast<uint8_t>((v >> 24) & 0xFF)};
  write_bytes(f, b, 4);
}
uint32_t read_u32(FILE* f) {
  uint8_t b[4];
  read_bytes(f, b, 4);
  return static_cast<uint32_t>(b[0]) | (static_cast<uint32_t>(b[1]) << 8) |
         (static_cast<uint32_t>(b[2]) << 16) | (static_cast<uint32_t>(b[3]) << 24);
}
void write_u64(FILE* f, uint64_t v) {
  uint8_t b[8];
  for (int i = 0; i < 8; i++) b[i] = static_cast<uint8_t>((v >> (i * 8)) & 0xFF);
  write_bytes(f, b, 8);
}
uint64_t read_u64(FILE* f) {
  uint8_t b[8];
  read_bytes(f, b, 8);
  uint64_t v = 0;
  for (int i = 7; i >= 0; i--) v = (v << 8) | b[i];
  return v;
}

void atomic_replace(const std::filesystem::path& from, const std::filesystem::path& to) {
#ifdef _WIN32
  for (int attempt = 0; attempt < 10; attempt++) {
    if (MoveFileExW(from.c_str(), to.c_str(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
      return;
    }
    Sleep(150 * (attempt + 1));
  }
  throw VaultError("IO_ERROR", "替换索引文件失败: " + win32_last_error());
#else
  std::error_code ec;
  std::filesystem::rename(from, to, ec);
  if (ec) throw VaultError("IO_ERROR", "替换索引文件失败: " + ec.message());
  sync_parent(to);
#endif
}

// ---- little-endian byte-buffer helpers ----
void put_u32(Bytes& b, uint32_t v) {
  b.push_back(static_cast<uint8_t>(v & 0xFF));
  b.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
  b.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
  b.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
}
void put_u64(Bytes& b, uint64_t v) {
  for (int i = 0; i < 8; i++) b.push_back(static_cast<uint8_t>((v >> (i * 8)) & 0xFF));
}
void put_i64(Bytes& b, int64_t v) { put_u64(b, static_cast<uint64_t>(v)); }

uint32_t get_u32(const uint8_t* p, size_t& off) {
  uint32_t v = static_cast<uint32_t>(p[off]) | (static_cast<uint32_t>(p[off + 1]) << 8) |
               (static_cast<uint32_t>(p[off + 2]) << 16) | (static_cast<uint32_t>(p[off + 3]) << 24);
  off += 4;
  return v;
}
uint64_t get_u64(const uint8_t* p, size_t& off) {
  uint64_t v = 0;
  for (int i = 7; i >= 0; i--) v = (v << 8) | p[off + i];
  off += 8;
  return v;
}
int64_t get_i64(const uint8_t* p, size_t& off) {
  return static_cast<int64_t>(get_u64(p, off));
}

// ---- entry serialization ----
Bytes encode_file_value(const FileEntry& e) {
  Bytes v;
  put_u64(v, e.size);
  put_u64(v, e.offset);
  put_i64(v, e.mtime);
  v.insert(v.end(), e.file_id.begin(), e.file_id.end());  // 16 bytes
  put_u64(v, e.seq);
  return v;  // 8+8+8+16+8 = 48
}
FileEntry decode_file_entry(const Bytes& key, const Bytes& value) {
  if (value.size() != 48) throw VaultError("CORRUPT", "文件记录长度无效");
  FileEntry e;
  e.name.assign(key.begin(), key.end());
  const uint8_t* d = value.data();
  size_t off = 0;
  e.size = get_u64(d, off);
  e.offset = get_u64(d, off);
  e.mtime = get_i64(d, off);
  e.file_id.assign(d + off, d + off + FILE_ID_SIZE);
  off += FILE_ID_SIZE;
  e.seq = get_u64(d, off);
  return e;
}

// Free-tree key is the hole offset encoded big-endian so bytewise order == numeric order.
Bytes encode_id(uint64_t offset) {
  Bytes k(8);
  for (int i = 0; i < 8; i++) k[i] = static_cast<uint8_t>((offset >> (8 * (7 - i))) & 0xFF);
  return k;
}
uint64_t decode_id(const Bytes& k) {
  if (k.size() != 8) throw VaultError("CORRUPT", "索引 ID 长度无效");
  uint64_t v = 0;
  for (int i = 0; i < 8; i++) v = (v << 8) | k[i];
  return v;
}
Bytes encode_free_value(uint64_t size) {
  Bytes v;
  put_u64(v, size);
  return v;
}

Bytes entry_key(NodeID parent, const std::string& name) {
  Bytes k = encode_id(parent);
  k.insert(k.end(), name.begin(), name.end());
  return k;
}

Bytes encode_node(const FileEntry& e) {
  Bytes v = encode_file_value(e);
  put_u64(v, e.parent);
  v.push_back(static_cast<uint8_t>(e.type));
  v.insert(v.end(), e.name.begin(), e.name.end());
  return v;
}

FileEntry decode_node(const Bytes& k, const Bytes& v) {
  if (v.size() <= 57 || v[56] > 1) throw VaultError("CORRUPT", "节点记录无效");
  FileEntry e = decode_file_entry(Bytes(v.begin() + 57, v.end()), Bytes(v.begin(), v.begin() + 48));
  e.id = decode_id(k);
  size_t off = 48;
  e.parent = get_u64(v.data(), off);
  e.type = static_cast<NodeType>(v[56]);
  return e;
}

// ---- superblock serialization ----
Bytes encode_superblock(const Index::Superblock& sb) {
  Bytes b;
  put_u64(b, sb.seq);
  put_u64(b, sb.root_nodes);
  put_u64(b, sb.root_free);
  put_u64(b, sb.next_page);
  put_u64(b, sb.node_count);
  put_u64(b, sb.root_entries);
  put_u64(b, sb.generation);
  put_u64(b, sb.next_node);
  return b;  // 64 bytes
}
Index::Superblock decode_superblock(const Bytes& b) {
  Index::Superblock sb;
  const uint8_t* d = b.data();
  size_t off = 0;
  sb.seq = get_u64(d, off);
  sb.root_nodes = get_u64(d, off);
  sb.root_free = get_u64(d, off);
  sb.next_page = get_u64(d, off);
  sb.node_count = get_u64(d, off);
  sb.root_entries = get_u64(d, off);
  sb.generation = get_u64(d, off);
  sb.next_node = get_u64(d, off);
  return sb;
}

// ---- page (node) serialization ----
size_t page_measure(const Index::Page& p) {
  size_t n = 1 + 4;  // type + count
  if (p.type == Index::PageType::LEAF) {
    for (const auto& kv : p.kv) n += 4 + kv.first.size() + 4 + kv.second.size();
  } else {
    n += p.children.size() * 8;
    for (const auto& k : p.keys) n += 4 + k.size();
  }
  return n;
}

Bytes encode_page(const Index::Page& p) {
  Bytes b;
  b.reserve(PAGE_SIZE);
  b.push_back(static_cast<uint8_t>(p.type));
  uint32_t count = p.type == Index::PageType::LEAF ? static_cast<uint32_t>(p.kv.size())
                                                   : static_cast<uint32_t>(p.keys.size());
  put_u32(b, count);
  if (p.type == Index::PageType::LEAF) {
    for (const auto& kv : p.kv) {
      put_u32(b, static_cast<uint32_t>(kv.first.size()));
      b.insert(b.end(), kv.first.begin(), kv.first.end());
      put_u32(b, static_cast<uint32_t>(kv.second.size()));
      b.insert(b.end(), kv.second.begin(), kv.second.end());
    }
  } else {
    for (uint64_t c : p.children) put_u64(b, c);
    for (const auto& k : p.keys) {
      put_u32(b, static_cast<uint32_t>(k.size()));
      b.insert(b.end(), k.begin(), k.end());
    }
  }
  if (b.size() > PAGE_SIZE) throw VaultError("INTERNAL", "索引页溢出");
  b.resize(PAGE_SIZE, 0);
  return b;
}

Index::Page decode_page(const Bytes& b) {
  Index::Page p;
  const uint8_t* d = b.data();
  size_t off = 0;
  if (b.size() < 5) throw VaultError("CORRUPT", "索引页损坏");
  uint8_t t = d[off++];
  if (t > 1) throw VaultError("CORRUPT", "索引页类型无效");
  p.type = (t == 0) ? Index::PageType::LEAF : Index::PageType::INTERNAL;
  uint32_t count = get_u32(d, off);
  if (count > PAGE_SIZE / 8) throw VaultError("CORRUPT", "索引页计数无效");
  if (p.type == Index::PageType::LEAF) {
    p.kv.reserve(count);
    for (uint32_t i = 0; i < count; i++) {
      if (off + 4 > b.size()) throw VaultError("CORRUPT", "索引页损坏");
      uint32_t kl = get_u32(d, off);
      if (off + kl > b.size()) throw VaultError("CORRUPT", "索引页损坏");
      Bytes k(d + off, d + off + kl);
      off += kl;
      if (off + 4 > b.size()) throw VaultError("CORRUPT", "索引页损坏");
      uint32_t vl = get_u32(d, off);
      if (off + vl > b.size()) throw VaultError("CORRUPT", "索引页损坏");
      Bytes v(d + off, d + off + vl);
      off += vl;
      p.kv.emplace_back(std::move(k), std::move(v));
    }
  } else {
    if (off + static_cast<size_t>(count + 1) * 8 > b.size())
      throw VaultError("CORRUPT", "索引页损坏");
    p.children.resize(count + 1);
    for (uint32_t i = 0; i < count + 1; i++) p.children[i] = get_u64(d, off);
    p.keys.resize(count);
    for (uint32_t i = 0; i < count; i++) {
      if (off + 4 > b.size()) throw VaultError("CORRUPT", "索引页损坏");
      uint32_t kl = get_u32(d, off);
      if (off + kl > b.size()) throw VaultError("CORRUPT", "索引页损坏");
      p.keys[i] = Bytes(d + off, d + off + kl);
      off += kl;
    }
  }
  return p;
}

// ---- AAD builders ----
Bytes index_aad(const Bytes& pair_token, uint64_t id, uint32_t version) {
  Bytes aad(INDEX_MAGIC, INDEX_MAGIC + 8);
  aad.back() = static_cast<uint8_t>('0' + version);
  put_u32(aad, version);
  aad.insert(aad.end(), pair_token.begin(), pair_token.end());
  put_u64(aad, id);
  return aad;
}

}  // namespace

// ---------------------------------------------------------------------------
// Lifecycle
// ---------------------------------------------------------------------------

void Index::create(const std::filesystem::path& path, const Bytes& idx_key, const Bytes& pair_token,
                   uint64_t generation) {
  close();
  version_ = INDEX_VERSION;
  path_ = path;
  idx_key_ = idx_key;
  pair_token_ = pair_token;
  generation_ = generation;

  f_ = fopen_path(path_, "w+b");
  if (!f_) throw VaultError("IO_ERROR", "无法创建索引文件");

  try {
    write_header();

    Superblock sb;
    sb.seq = 1;
    sb.root_nodes = 0;
    sb.root_free = 0;
    sb.next_page = 1;
    sb.node_count = 0;
    sb.root_entries = 0;
    sb.generation = generation;
    sb.next_node = ROOT_ID + 1;
    write_superblock(0, sb);
    write_superblock_zeros(1);
    flush();
    sb_ = sb;
    active_slot_ = 0;
  } catch (...) {
    std::fclose(f_);
    f_ = nullptr;
    open_ = false;
    std::error_code ec;
    std::filesystem::remove(path_, ec);
    throw;
  }

  reset_state();
  open_ = true;
}

void Index::open(const std::filesystem::path& path, const Bytes& idx_key, const Bytes& pair_token,
                 uint64_t expected_generation) {
  close();
  path_ = path;
  pair_token_ = pair_token;
  idx_key_ = idx_key;

  f_ = fopen_path(path_, "r+b");
  if (!f_) throw VaultError("IO_ERROR", "无法打开索引文件");

  try {
    uint64_t header_gen = read_header();  // verifies magic/version/pair_token/page_size

    auto sb0 = read_superblock(0);
    auto sb1 = read_superblock(1);

    Superblock chosen;
    int slot = -1;
    if (sb0 && sb1) {
      if (sb0->seq >= sb1->seq) {
        chosen = *sb0;
        slot = 0;
      } else {
        chosen = *sb1;
        slot = 1;
      }
    } else if (sb0) {
      chosen = *sb0;
      slot = 0;
    } else if (sb1) {
      chosen = *sb1;
      slot = 1;
    } else {
      // Both slots failed GCM authentication: either wrong password or a
      // completely torn/corrupt index.
      throw VaultError("WRONG_PASSWORD", "密码错误");
    }

    if (chosen.generation != header_gen)
      throw VaultError("CORRUPT", "索引头与超块不一致");
    if (chosen.generation != expected_generation)
      throw VaultError("MISMATCHED_PAIR", "保险柜与索引文件不匹配（代际校验失败）");

    sb_ = chosen;
    active_slot_ = slot;
    reset_state();
    open_ = true;
  } catch (...) {
    std::fclose(f_);
    f_ = nullptr;
    open_ = false;
    secure_zero(idx_key_);
    secure_zero(pair_token_);
    throw;
  }
}

void Index::close() {
  if (f_) {
    std::fclose(f_);
    f_ = nullptr;
  }
  secure_zero(idx_key_);
  secure_zero(pair_token_);
  cache_.clear();
  lru_.clear();
  positions_.clear();
  counters_ = {};
  dirty_.clear();
  open_ = false;
}

void Index::reopen(uint64_t expected_generation) {
  std::filesystem::path p = path_;
  Bytes key = idx_key_;
  Bytes token = pair_token_;
  close();
  open(p, key, token, expected_generation);
}

void Index::reset_state() {
  root_nodes_ = sb_.root_nodes;
  root_free_ = sb_.root_free;
  next_page_ = sb_.next_page;
  node_count_ = sb_.node_count;
  root_entries_ = legacy() ? 0 : sb_.root_entries;
  next_node_ = legacy() ? ROOT_ID + 1 : sb_.next_node;
  generation_ = sb_.generation;
  cache_.clear();
  lru_.clear();
  positions_.clear();
  counters_ = {};
  dirty_.clear();
}

// ---------------------------------------------------------------------------
// Header / superblock I/O
// ---------------------------------------------------------------------------

void Index::write_header() {
  file_seek(f_, 0);
  write_bytes(f_, INDEX_MAGIC, 8);
  write_u32(f_, INDEX_VERSION);
  write_bytes(f_, pair_token_.data(), pair_token_.size());
  write_u32(f_, static_cast<uint32_t>(PAGE_SIZE));
  write_u64(f_, generation_);
  Bytes reserved(8, 0);
  write_bytes(f_, reserved.data(), reserved.size());
}

uint64_t Index::read_header() {
  file_seek(f_, 0);
  char magic[8];
  read_bytes(f_, magic, 8);
  version_ = read_u32(f_);
  if (!(version_ == 2 && std::memcmp(magic, "SKIDX002", 8) == 0) &&
      !(version_ == INDEX_VERSION && std::memcmp(magic, INDEX_MAGIC, 8) == 0))
    throw VaultError("CORRUPT", "索引版本不支持");
  Bytes token(PAIR_TOKEN_SIZE);
  read_bytes(f_, token.data(), token.size());
  if (!constant_time_eq(token, pair_token_))
    throw VaultError("MISMATCHED_PAIR", "保险柜与索引文件不匹配（强绑定校验失败）");
  uint32_t page_size = read_u32(f_);
  if (page_size != PAGE_SIZE) throw VaultError("CORRUPT", "索引页大小不支持");
  uint64_t gen = read_u64(f_);
  Bytes reserved(8);
  read_bytes(f_, reserved.data(), reserved.size());
  return gen;
}

uint64_t Index::slot_offset(uint64_t id) const { return DATA_START + (id - 1) * PAGE_SLOT; }

void Index::write_superblock(int slot, const Superblock& sb) {
  Bytes payload = encode_superblock(sb);
  Bytes nonce = random_bytes(NONCE_SIZE);
  Bytes aad = index_aad(pair_token_, slot, version_);
  auto [cipher, tag] = gcm_encrypt(idx_key_, nonce, aad, payload);

  file_seek(f_, HEADER_SIZE + static_cast<uint64_t>(slot) * SUPER_SLOT);
  write_bytes(f_, nonce.data(), nonce.size());
  write_bytes(f_, cipher.data(), cipher.size());
  write_bytes(f_, tag.data(), tag.size());
  Bytes pad(SUPER_SLOT - NONCE_SIZE - SUPER_PAYLOAD - TAG_SIZE, 0);
  write_bytes(f_, pad.data(), pad.size());
}

void Index::write_superblock_zeros(int slot) {
  Bytes z(SUPER_SLOT, 0);
  file_seek(f_, HEADER_SIZE + static_cast<uint64_t>(slot) * SUPER_SLOT);
  write_bytes(f_, z.data(), z.size());
}

std::optional<Index::Superblock> Index::read_superblock(int slot) {
  file_seek(f_, HEADER_SIZE + static_cast<uint64_t>(slot) * SUPER_SLOT);
  Bytes nonce(NONCE_SIZE);
  Bytes cipher(SUPER_PAYLOAD);
  Bytes tag(TAG_SIZE);
  read_bytes(f_, nonce.data(), nonce.size());
  read_bytes(f_, cipher.data(), cipher.size());
  read_bytes(f_, tag.data(), tag.size());

  Bytes aad = index_aad(pair_token_, slot, version_);
  try {
    Bytes plain = gcm_decrypt(idx_key_, nonce, aad, cipher, tag);
    return decode_superblock(plain);
  } catch (const AuthError&) {
    return std::nullopt;  // torn/inactive/zeroed slot
  }
}

void Index::flush() { fsync_file(f_); }

// ---------------------------------------------------------------------------
// Page cache / allocator
// ---------------------------------------------------------------------------

void Index::touch(uint64_t id) const {
  auto it = positions_.find(id);
  if (it != positions_.end()) {
    lru_.splice(lru_.begin(), lru_, it->second);
    return;
  }
  lru_.push_front(id);
  positions_[id] = lru_.begin();
  if (lru_.size() > CACHE_LIMIT) {
    cache_.erase(lru_.back());
    positions_.erase(lru_.back());
    lru_.pop_back();
  }
}

Index::Stats Index::stats() const {
  Stats result = counters_;
  result.cached = lru_.size();
  for (auto root : {root_nodes_, root_entries_, root_free_}) {
    size_t depth = 0;
    while (root) {
      auto p = get_page(root);
      ++depth;
      root = p.children.empty() ? 0 : p.children.front();
    }
    result.height = std::max(result.height, depth);
  }
  return result;
}

Index::Page Index::get_page(uint64_t id) const {
  if (!id || id >= next_page_) throw VaultError("CORRUPT", "索引页编号无效");
  auto it = cache_.find(id);
  if (it != cache_.end()) {
    ++counters_.hits;
    if (!dirty_.count(id)) touch(id);
    return it->second;
  }
  ++counters_.misses;
  Page p = read_page_from_disk(id);
  cache_.emplace(id, p);
  touch(id);
  return p;
}

// Working pages have no readers outside this transaction. Keep them pinned
// and reuse their slots until publication. Committed pages stay immutable.
uint64_t Index::replace_page(uint64_t id, const Page& p) {
  if (!dirty_.count(id)) return new_page(p);
  cache_.at(id) = p;
  return id;
}

uint64_t Index::new_page(const Page& p) {
  if (next_page_ >= MAX_PAGES) throw VaultError("INTERNAL", "索引页数超限");
  uint64_t id = next_page_++;
  cache_[id] = p;
  dirty_.insert(id);
  return id;
}

Index::Page Index::read_page_from_disk(uint64_t id) const {
  file_seek(f_, slot_offset(id));
  Bytes nonce(NONCE_SIZE);
  Bytes cipher(PAGE_SIZE);
  Bytes tag(TAG_SIZE);
  read_bytes(f_, nonce.data(), nonce.size());
  read_bytes(f_, cipher.data(), cipher.size());
  read_bytes(f_, tag.data(), tag.size());
  Bytes aad = index_aad(pair_token_, id, version_);
  Bytes plain;
  try {
    plain = gcm_decrypt(idx_key_, nonce, aad, cipher, tag);
  } catch (const AuthError&) {
    throw VaultError("CORRUPT", "索引页认证失败，索引可能被篡改");
  }
  return decode_page(plain);
}

void Index::write_page(uint64_t id, const Page& p) {
  Bytes plain = encode_page(p);
  Bytes nonce = random_bytes(NONCE_SIZE);
  Bytes aad = index_aad(pair_token_, id, version_);
  auto [cipher, tag] = gcm_encrypt(idx_key_, nonce, aad, plain);
  file_seek(f_, slot_offset(id));
  write_bytes(f_, nonce.data(), nonce.size());
  write_bytes(f_, cipher.data(), cipher.size());
  write_bytes(f_, tag.data(), tag.size());
}

// ---------------------------------------------------------------------------
// B+ tree algorithms (copy-on-write)
// ---------------------------------------------------------------------------

uint64_t Index::insert_rec(uint64_t id, const Bytes& key, const Bytes& value, bool& did_split,
                           Bytes& up_key, uint64_t& up_right) {
  if (id == 0) {
    Page leaf;
    leaf.type = PageType::LEAF;
    leaf.kv.emplace_back(key, value);
    did_split = false;
    return new_page(leaf);
  }

  Page p = get_page(id);
  if (p.type == PageType::LEAF) {
    auto it = std::lower_bound(p.kv.begin(), p.kv.end(), key,
                               [](const std::pair<Bytes, Bytes>& a, const Bytes& k) {
                                 return a.first < k;
                               });
    if (it != p.kv.end() && it->first == key)
      throw VaultError("INTERNAL", "索引键冲突");  // caller must enforce uniqueness
    p.kv.insert(it, {key, value});

    if (page_measure(p) > PAGE_SIZE) {
      // Account for variable-length names when choosing a split point.
      size_t n = p.kv.size();
      size_t mid = 0, bytes = 5;
      size_t half = page_measure(p) / 2;
      while (mid + 1 < n && bytes < half) {
        const auto& kv = p.kv[mid++];
        bytes += 8 + kv.first.size() + kv.second.size();
      }
      Page right;
      right.type = PageType::LEAF;
      right.kv.assign(p.kv.begin() + static_cast<std::ptrdiff_t>(mid), p.kv.end());
      p.kv.resize(mid);
      up_key = right.kv[0].first;
      up_right = new_page(right);
      did_split = true;
      return replace_page(id, p);
    }
    did_split = false;
    return replace_page(id, p);
  }

  // internal node
  size_t idx = static_cast<size_t>(std::upper_bound(p.keys.begin(), p.keys.end(), key) -
                                   p.keys.begin());
  bool child_split = false;
  Bytes child_key;
  uint64_t child_right = 0;
  uint64_t new_child = insert_rec(p.children[idx], key, value, child_split, child_key, child_right);
  p.children[idx] = new_child;
  if (child_split) {
    p.keys.insert(p.keys.begin() + static_cast<std::ptrdiff_t>(idx), child_key);
    p.children.insert(p.children.begin() + static_cast<std::ptrdiff_t>(idx + 1), child_right);
  }

  if (page_measure(p) > PAGE_SIZE) {
    size_t mid = 0, bytes = 13;
    size_t half = page_measure(p) / 2;
    while (mid + 1 < p.keys.size() && bytes + 12 + p.keys[mid].size() < half)
      bytes += 12 + p.keys[mid++].size();
    Page right;
    right.type = PageType::INTERNAL;
    right.keys.assign(p.keys.begin() + static_cast<std::ptrdiff_t>(mid + 1), p.keys.end());
    right.children.assign(p.children.begin() + static_cast<std::ptrdiff_t>(mid + 1),
                          p.children.end());
    up_key = p.keys[mid];
    p.keys.resize(mid);
    p.children.resize(mid + 1);
    up_right = new_page(right);
    did_split = true;
    return replace_page(id, p);
  }
  did_split = false;
  return replace_page(id, p);
}

// Keep separator changes local: an internal separator may be a long UTF-8 key.
void Index::balance(Page& p, size_t i) {
  if (p.children.size() < 2 || page_measure(get_page(p.children[i])) >= PAGE_SIZE / 3) return;
  size_t a = i ? i - 1 : 0, b = a + 1;
  Page left = get_page(p.children[a]), right = get_page(p.children[b]);
  if (left.type != right.type) throw VaultError("CORRUPT", "索引层级不一致");
  if (left.type == PageType::LEAF) {
    left.kv.insert(left.kv.end(), right.kv.begin(), right.kv.end());
    if (page_measure(left) > PAGE_SIZE) {
      size_t total = page_measure(left), bytes = 5;
      for (size_t mid = 1; mid < left.kv.size(); ++mid) {
        auto& kv = left.kv[mid - 1];
        bytes += 8 + kv.first.size() + kv.second.size();
        if (bytes < total / 2) continue;
        if (bytes > PAGE_SIZE || total - bytes + 5 > PAGE_SIZE ||
            page_measure(p) - p.keys[a].size() + left.kv[mid].first.size() > PAGE_SIZE) return;
        right.kv.assign(left.kv.begin() + mid, left.kv.end());
        left.kv.resize(mid);
        p.keys[a] = right.kv.front().first;
        p.children[a] = replace_page(p.children[a], left);
        p.children[b] = replace_page(p.children[b], right);
        return;
      }
      return;
    }
  } else {
    left.keys.push_back(p.keys[a]);
    left.keys.insert(left.keys.end(), right.keys.begin(), right.keys.end());
    left.children.insert(left.children.end(), right.children.begin(), right.children.end());
    if (page_measure(left) > PAGE_SIZE) return;
  }
  p.children[a] = replace_page(p.children[a], left);
  p.children.erase(p.children.begin() + b);
  p.keys.erase(p.keys.begin() + a);
}

uint64_t Index::erase_key(uint64_t root, const Bytes& key) {
  auto out = erase_rec(root, key);
  if (!out.found) throw VaultError("CORRUPT", "索引键不存在");
  for (;;) {
    auto p = get_page(out.id);
    if (p.type == PageType::LEAF) return p.kv.empty() ? 0 : out.id;
    if (p.children.size() != 1) return out.id;
    out.id = p.children.front();
  }
}

Index::EraseOut Index::erase_rec(uint64_t id, const Bytes& key) {
  if (id == 0) return {0, false};
  Page p = get_page(id);
  if (p.type == PageType::LEAF) {
    auto it = std::lower_bound(p.kv.begin(), p.kv.end(), key,
                               [](const std::pair<Bytes, Bytes>& a, const Bytes& k) {
                                 return a.first < k;
                               });
    if (it == p.kv.end() || it->first != key) return {id, false};
    p.kv.erase(it);
    return {replace_page(id, p), true};
  }
  size_t idx = static_cast<size_t>(std::upper_bound(p.keys.begin(), p.keys.end(), key) -
                                   p.keys.begin());
  EraseOut c = erase_rec(p.children[idx], key);
  if (!c.found) return {id, false};
  p.children[idx] = c.id;
  balance(p, idx);
  return {replace_page(id, p), true};
}

std::optional<Bytes> Index::find_rec(uint64_t id, const Bytes& key) const {
  if (id == 0) return std::nullopt;
  Page p = get_page(id);
  if (p.type == PageType::LEAF) {
    auto it = std::lower_bound(p.kv.begin(), p.kv.end(), key,
                               [](const std::pair<Bytes, Bytes>& a, const Bytes& k) {
                                 return a.first < k;
                               });
    if (it != p.kv.end() && it->first == key) return it->second;
    return std::nullopt;
  }
  size_t idx = static_cast<size_t>(std::upper_bound(p.keys.begin(), p.keys.end(), key) -
                                   p.keys.begin());
  return find_rec(p.children[idx], key);
}

void Index::iterate_rec(uint64_t id,
                        const std::function<void(const Bytes&, const Bytes&)>& cb) const {
  if (id == 0) return;
  Page p = get_page(id);
  if (p.type == PageType::LEAF) {
    for (const auto& kv : p.kv) cb(kv.first, kv.second);
    return;
  }
  for (uint64_t c : p.children) iterate_rec(c, cb);
}

void Index::count_reachable(uint64_t id, std::unordered_set<uint64_t>& seen) const {
  if (id == 0) return;
  if (!seen.insert(id).second) throw VaultError("CORRUPT", "索引页被重复引用");
  Page p = get_page(id);
  if (p.type == PageType::INTERNAL) {
    for (uint64_t c : p.children) count_reachable(c, seen);
  }
}

// ---------------------------------------------------------------------------
// Public tree operations
// ---------------------------------------------------------------------------

void Index::insert_into_tree(uint64_t& root, const Bytes& key, const Bytes& value) {
  bool did_split = false;
  Bytes up_key;
  uint64_t up_right = 0;
  uint64_t nr = insert_rec(root, key, value, did_split, up_key, up_right);
  if (did_split) {
    Page np;
    np.type = PageType::INTERNAL;
    np.keys.push_back(up_key);
    np.children.push_back(nr);
    np.children.push_back(up_right);
    root = new_page(np);
  } else {
    root = nr;
  }
}

void Index::range_rec(uint64_t id, const Bytes& lower, const Bytes& upper,
                      const std::function<void(const Bytes&, const Bytes&)>& cb) const {
  if (!id) return;
  Page p = get_page(id);
  if (p.type == PageType::LEAF) {
    auto it = std::lower_bound(p.kv.begin(), p.kv.end(), lower,
                               [](const auto& kv, const Bytes& key) { return kv.first < key; });
    for (; it != p.kv.end() && it->first < upper; ++it) cb(it->first, it->second);
    return;
  }
  size_t first = std::upper_bound(p.keys.begin(), p.keys.end(), lower) - p.keys.begin();
  size_t last = std::lower_bound(p.keys.begin(), p.keys.end(), upper) - p.keys.begin();
  for (size_t i = first; i <= last; ++i) range_rec(p.children[i], lower, upper, cb);
}

std::optional<FileEntry> Index::find_node(NodeID id) const {
  Bytes k = encode_id(id);
  auto v = find_rec(root_nodes_, k);
  if (!v) return std::nullopt;
  return decode_node(k, *v);
}

std::optional<FileEntry> Index::lookup(NodeID parent, const std::string& name) const {
  auto v = find_rec(root_entries_, entry_key(parent, name));
  if (!v) return std::nullopt;
  auto e = find_node(decode_id(*v));
  if (!e || e->parent != parent || e->name != name)
    throw VaultError("CORRUPT", "目录项与节点不一致");
  return e;
}

void Index::iterate_children(NodeID parent, const std::function<void(const FileEntry&)>& cb) const {
  if (parent >= next_node_) return;
  range_rec(root_entries_, encode_id(parent), encode_id(parent + 1),
            [&](const Bytes& k, const Bytes& v) {
    auto e = find_node(decode_id(v));
    if (!e || e->parent != parent || entry_key(parent, e->name) != k)
      throw VaultError("CORRUPT", "目录项与节点不一致");
    cb(*e);
  });
}

void Index::iterate_nodes(const std::function<void(const FileEntry&)>& cb) const {
  iterate_rec(root_nodes_, [&](const Bytes& k, const Bytes& v) {
    cb(legacy() ? decode_file_entry(k, v) : decode_node(k, v));
  });
}

void Index::insert_node(FileEntry& e) {
  if (legacy() || e.name.empty() || e.name.size() > 1024 || e.name == "." || e.name == ".." ||
      e.name.find('/') != std::string::npos || e.name.find(char(0)) != std::string::npos)
    throw VaultError("INVALID", "节点名称无效");
  if (e.parent != ROOT_ID) {
    auto parent = find_node(e.parent);
    if (!parent || parent->type != NodeType::Directory)
      throw VaultError("INVALID", "父目录不存在");
  }
  if (e.type == NodeType::Directory) {
    e.size = e.offset = 0;
    e.file_id.assign(FILE_ID_SIZE, 0);
  }
  if (e.file_id.size() != FILE_ID_SIZE) throw VaultError("INVALID", "文件标识无效");
  Bytes key = entry_key(e.parent, e.name);
  if (find_rec(root_entries_, key)) throw VaultError("EXISTS", "同名节点已存在");
  if (!e.id) e.id = next_node_;
  if (e.id <= ROOT_ID || e.id == UINT64_MAX || find_node(e.id))
    throw VaultError("INVALID", "节点编号无效");
  auto nodes = root_nodes_, entries = root_entries_;
  insert_into_tree(nodes, encode_id(e.id), encode_node(e));
  insert_into_tree(entries, key, encode_id(e.id));
  root_nodes_ = nodes;
  root_entries_ = entries;
  next_node_ = std::max(next_node_, e.id + 1);
  ++node_count_;
}

bool Index::erase_node(NodeID id) {
  if (legacy() || id <= ROOT_ID) throw VaultError("INVALID", "不能删除根目录");
  auto e = find_node(id);
  if (!e) return false;
  if (e->type == NodeType::Directory)
    iterate_children(id, [](const FileEntry&) { throw VaultError("INVALID", "目录非空"); });
  root_entries_ = erase_key(root_entries_, entry_key(e->parent, e->name));
  root_nodes_ = erase_key(root_nodes_, encode_id(id));
  --node_count_;
  return true;
}

void Index::relocate(NodeID id, NodeID parent, const std::string& name) {
  auto e = find_node(id);
  if (!e) throw VaultError("NOT_FOUND", "节点不存在");
  for (NodeID at = parent; at != ROOT_ID;) {
    if (at == id) throw VaultError("INVALID", "不能移动到自身或子目录");
    auto dir = find_node(at);
    if (!dir || dir->type != NodeType::Directory) throw VaultError("INVALID", "目标目录无效");
    at = dir->parent;
  }
  if (e->name == name && e->parent == parent) return;
  if (lookup(parent, name)) throw VaultError("EXISTS", "同名节点已存在");
  root_entries_ = erase_key(root_entries_, entry_key(e->parent, e->name));
  root_nodes_ = erase_key(root_nodes_, encode_id(id));
  --node_count_;
  e->name = name;
  e->parent = parent;
  insert_node(*e);
}

void Index::update_free(const std::vector<FreeRange>& before, const std::vector<FreeRange>& after) {
  size_t i = 0, j = 0;
  while (i < before.size() || j < after.size()) {
    if (i < before.size() && j < after.size() && before[i].offset == after[j].offset &&
        before[i].size == after[j].size) {
      ++i;
      ++j;
    } else if (j == after.size() || (i < before.size() && before[i].offset <= after[j].offset)) {
      root_free_ = erase_key(root_free_, encode_id(before[i++].offset));
    } else {
      auto& hole = after[j++];
      insert_into_tree(root_free_, encode_id(hole.offset), encode_free_value(hole.size));
    }
  }
}

void Index::validate() const {
  live_page_count();
  uint64_t count = 0, entries = 0;
  if (!legacy()) {
    if (next_node_ <= ROOT_ID) throw VaultError("CORRUPT", "节点计数无效");
    iterate_rec(root_entries_, [&](const Bytes&, const Bytes&) { ++entries; });
    if (entries != node_count_) throw VaultError("CORRUPT", "目录项计数不一致");
  }
  std::unordered_map<NodeID, NodeID> parents;
  iterate_nodes([&](const FileEntry& e) {
    ++count;
    if (legacy()) return;
    if (e.type == NodeType::Directory) {
      if (e.size || e.offset) throw VaultError("CORRUPT", "目录不能引用数据块");
      parents.emplace(e.id, e.parent);
    }
    auto node = lookup(e.parent, e.name);
    if (!node || node->id != e.id || e.id <= ROOT_ID || e.id >= next_node_)
      throw VaultError("CORRUPT", "节点索引不一致");
    if (e.parent != ROOT_ID) {
      auto parent = find_node(e.parent);
      if (!parent || parent->type != NodeType::Directory)
        throw VaultError("CORRUPT", "父目录无效");
    }
  });
  // Collapse verified chains to root, visiting each parent edge once.
  for (const auto& item : parents) {
    NodeID id = item.first;
    std::vector<NodeID> chain;
    while (id != ROOT_ID) {
      if (!id) throw VaultError("CORRUPT", "目录层级循环");
      chain.push_back(id);
      id = std::exchange(parents.at(id), 0);
    }
    for (auto visited : chain) parents.at(visited) = ROOT_ID;
  }
  if (count != node_count_) throw VaultError("CORRUPT", "节点计数不一致");
  iterate_free([](const FreeRange&) {});
}

// Rebuild from sorted leaves, emitting each reachable page exactly once.
uint64_t Index::bulk_load(std::vector<std::pair<Bytes, Bytes>> records) {
  if (records.empty()) return 0;
  std::sort(records.begin(), records.end());
  using Level = std::vector<std::pair<Bytes, uint64_t>>;
  Level level;
  Page leaf;
  for (auto& kv : records) {
    if (!leaf.kv.empty() && leaf.kv.back().first == kv.first)
      throw VaultError("CORRUPT", "索引键重复");
    size_t bytes = 8 + kv.first.size() + kv.second.size();
    if (bytes + 5 > PAGE_SIZE) throw VaultError("INVALID", "索引项过长");
    if (page_measure(leaf) + bytes > PAGE_SIZE) {
      level.emplace_back(leaf.kv.front().first, new_page(leaf));
      leaf.kv.clear();
    }
    leaf.kv.push_back(std::move(kv));
  }
  level.emplace_back(leaf.kv.front().first, new_page(leaf));
  while (level.size() > 1) {
    Level parents;
    for (size_t i = 0; i < level.size();) {
      const auto& first = level[i++];
      Page branch;
      branch.type = PageType::INTERNAL;
      branch.children.push_back(first.second);
      while (i < level.size() && page_measure(branch) + 12 + level[i].first.size() <= PAGE_SIZE) {
        branch.keys.push_back(level[i].first);
        branch.children.push_back(level[i++].second);
      }
      parents.emplace_back(first.first, new_page(branch));
    }
    level = std::move(parents);
  }
  return level.front().second;
}

void Index::set_free(const std::vector<FreeRange>& ranges) {
  std::vector<std::pair<Bytes, Bytes>> records;
  for (const auto& r : ranges)
    if (r.size) records.emplace_back(encode_id(r.offset), encode_free_value(r.size));
  root_free_ = bulk_load(std::move(records));
}

void Index::iterate_free(const std::function<void(const FreeRange&)>& cb) const {
  iterate_rec(root_free_, [&](const Bytes& k, const Bytes& v) {
    if (v.size() != 8) throw VaultError("CORRUPT", "空洞记录长度无效");
    const uint8_t* d = v.data();
    size_t off = 0;
    FreeRange r;
    r.offset = decode_id(k);
    r.size = get_u64(d, off);
    cb(r);
  });
}

uint64_t Index::live_page_count() const {
  std::unordered_set<uint64_t> seen;
  count_reachable(root_nodes_, seen);
  count_reachable(root_entries_, seen);
  count_reachable(root_free_, seen);
  return seen.size();
}

// ---------------------------------------------------------------------------
// Commit / reindex
// ---------------------------------------------------------------------------

void Index::commit() {
  if (!open_) throw VaultError("NOT_OPEN", "索引未打开");

  if (legacy()) throw VaultError("INVALID", "旧索引只读");
  Superblock nsb;
  nsb.seq = sb_.seq + 1;
  nsb.root_nodes = root_nodes_;
  nsb.root_free = root_free_;
  nsb.next_page = next_page_;
  nsb.node_count = node_count_;
  nsb.root_entries = root_entries_;
  nsb.generation = generation_;
  nsb.next_node = next_node_;

  int slot = 1 - active_slot_;

  // 1) write all freshly allocated pages to their (never-before-used) slots
  for (uint64_t id : dirty_) write_page(id, cache_.at(id));
  flush();  // Children must be durable before publishing any root.
  // 2) flip the inactive superblock slot (the commit point)
  write_superblock(slot, nsb);
  // 3) make it durable
  flush();

  sb_ = nsb;
  active_slot_ = slot;
  ++counters_.commits;
  counters_.writes += dirty_.size();
  for (auto id : dirty_) touch(id);
  dirty_.clear();
}

void Index::build(const std::vector<FileEntry>& nodes, const std::vector<FreeRange>& frees,
                  NodeID next_node) {
  // A rebuild need not encounter parents before children. Validate after loading.
  if (!open_ || legacy() || next_page_ != 1) throw VaultError("INVALID", "需要空索引");
  next_node_ = next_node;
  std::vector<std::pair<Bytes, Bytes>> by_id, by_name;
  for (const auto& e : nodes) {
    if (e.file_id.size() != FILE_ID_SIZE || e.id <= ROOT_ID || e.id >= next_node)
      throw VaultError("CORRUPT", "节点编号或文件标识无效");
    by_id.emplace_back(encode_id(e.id), encode_node(e));
    by_name.emplace_back(entry_key(e.parent, e.name), encode_id(e.id));
  }
  root_nodes_ = bulk_load(std::move(by_id));
  root_entries_ = bulk_load(std::move(by_name));
  node_count_ = nodes.size();
  set_free(frees);
  commit();
  reopen(generation_);
  validate();
  if (node_count_ != nodes.size() || next_node_ != next_node || live_page_count() + 1 != next_page_)
    throw VaultError("CORRUPT", "重建后索引计数不一致");
  for (const auto& e : nodes) {
    auto copy = find_node(e.id);
    if (!copy || encode_node(*copy) != encode_node(e))
      throw VaultError("CORRUPT", "重建后节点不一致");
  }
  size_t i = 0;
  iterate_free([&](const FreeRange& r) {
    if (i >= frees.size() || r.offset != frees[i].offset || r.size != frees[i].size)
      throw VaultError("CORRUPT", "重建后空洞不一致");
    ++i;
  });
  if (i != frees.size()) throw VaultError("CORRUPT", "重建后空洞计数不一致");
}

void Index::reindex(const std::vector<FileEntry>& files, const std::vector<FreeRange>& frees,
                    uint64_t generation) {
  if (!open_ || legacy()) throw VaultError("INVALID", "需要已打开的 V3 索引");
  std::filesystem::path tmp = path_;
  tmp += ".tmp";

  Bytes key = idx_key_;
  Bytes token = pair_token_;

  Index fresh;
  fresh.create(tmp, key, token, generation);
  try {
    fresh.build(files, frees, next_node_);
  } catch (...) {
    fresh.close();
    std::error_code ec;
    std::filesystem::remove(tmp, ec);
    throw;
  }
  fresh.close();

  close();  // release our handle so the rename can proceed
  try {
    atomic_replace(tmp, path_);
  } catch (...) {
    std::error_code ec;
    std::filesystem::remove(tmp, ec);
    open(path_, key, token, generation);
    throw;
  }
  open(path_, key, token, generation);
}

}  // namespace shinkuro
