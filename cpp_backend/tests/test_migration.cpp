// Builds a legacy (v1, JSON-blob) vault + index using the crypto primitives,
// then opens it with the new Vault to verify backward-compatible migration to
// the encrypted B+ tree index.
#include <cassert>
#include <fstream>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>

#include "crypto.hpp"
#include "util.hpp"
#include "vault.hpp"

using namespace shinkuro;

namespace {

void put_u32(Bytes& b, uint32_t v) {
  b.push_back((uint8_t)(v & 0xFF));
  b.push_back((uint8_t)((v >> 8) & 0xFF));
  b.push_back((uint8_t)((v >> 16) & 0xFF));
  b.push_back((uint8_t)((v >> 24) & 0xFF));
}

FILE* open_w(const std::filesystem::path& p) {
#ifdef _WIN32
  return _wfopen(p.c_str(), L"wb");
#else
  return std::fopen(p.string().c_str(), "wb");
#endif
}

void build_legacy(const std::filesystem::path& vault, const std::filesystem::path& idx,
                  const std::string& password, const std::string& data, bool v2) {
  const char* VLT = "SKVLT001";
  const char* IDX = "SKIDX001";
  const uint32_t VER = 1, ITER = 600000;

  Bytes salt = random_bytes(16);
  Bytes token = random_bytes(32);
  Bytes master = pbkdf2_sha256(password, salt, ITER, 32);
  Bytes sidx = {'S', 'K', 'i', 'd', 'x', 'v', '1'};
  Bytes schk = {'S', 'K', 'c', 'h', 'n', 'k', 'v', '1'};
  Bytes idx_key = hkdf_sha256(master, sidx, token, 32);
  Bytes chunk_key = hkdf_sha256(master, schk, token, 32);

  Bytes fid = random_bytes(16);
  Bytes nonce = random_bytes(12);
  Bytes aad = fid;
  append_u64(aad, data.size());
  auto [cipher, tag] = gcm_encrypt(chunk_key, nonce, aad, Bytes(data.begin(), data.end()));

  // ---- .vault ----
  FILE* vf = open_w(vault);
  fwrite(VLT, 1, 8, vf);
  Bytes h;
  put_u32(h, VER); fwrite(h.data(), 1, h.size(), vf);
  h.clear(); put_u32(h, ITER); fwrite(h.data(), 1, h.size(), vf);
  fwrite(salt.data(), 1, salt.size(), vf);
  fwrite(token.data(), 1, token.size(), vf);
  Bytes res(32, 0); fwrite(res.data(), 1, res.size(), vf);
  fwrite(nonce.data(), 1, nonce.size(), vf);
  Bytes dl;
  put_u32(dl, 0); put_u32(dl, 0);  // data_len as u64 LE (8 bytes)
  for (int i = 0; i < 8; i++) dl[i] = (uint8_t)((data.size() >> (8 * i)) & 0xFF);
  fwrite(dl.data(), 1, dl.size(), vf);
  fwrite(cipher.data(), 1, cipher.size(), vf);
  fwrite(tag.data(), 1, tag.size(), vf);
  fclose(vf);

  if (v2) {
    // Independent single-leaf V2 fixture with the original superblock layout.
    Bytes prefix = {'S','K','I','D','X','0','0','2'};
    put_u32(prefix, 2);
    prefix.insert(prefix.end(), token.begin(), token.end());
    Bytes image = prefix;
    put_u32(image, 4096);
    image.resize(64);
    auto slot = [&](uint64_t id, const Bytes& payload) {
      Bytes aad = prefix;
      append_u64(aad, id);
      Bytes iv = random_bytes(12);
      auto [body, mac] = gcm_encrypt(idx_key, iv, aad, payload);
      for (auto& part : {iv, body, mac}) image.insert(image.end(), part.begin(), part.end());
    };
    Bytes sb;
    for (auto field : {2, 1, 0, 2, 1, 0, 0, 0}) append_u64(sb, field);
    slot(0, sb);
    image.resize(256);
    Bytes leaf = {0};
    put_u32(leaf, 1);
    put_u32(leaf, 5);
    leaf.insert(leaf.end(), {'a','.','t','x','t'});
    put_u32(leaf, 48);
    append_u64(leaf, data.size());
    append_u64(leaf, 96);
    append_u64(leaf, 0);
    leaf.insert(leaf.end(), fid.begin(), fid.end());
    append_u64(leaf, 0);
    leaf.resize(4096);
    slot(1, leaf);
    std::ofstream(idx, std::ios::binary).write(reinterpret_cast<char*>(image.data()), image.size());
    return;
  }

  // ---- legacy .idx (JSON blob) ----
  std::string json = "{\"version\":1,\"pair_token\":\"" + to_hex(token) +
                     "\",\"files\":[{\"name\":\"a.txt\",\"size\":" + std::to_string(data.size()) +
                     ",\"offset\":96,\"mtime\":0,\"id\":\"" + to_hex(fid) + "\"}],\"free\":[]}";
  Bytes plain(json.begin(), json.end());
  Bytes inonce = random_bytes(12);
  Bytes iaad;
  iaad.insert(iaad.end(), IDX, IDX + 8);
  put_u32(iaad, VER);
  iaad.insert(iaad.end(), token.begin(), token.end());
  auto [icipher, itag] = gcm_encrypt(idx_key, inonce, iaad, plain);

  FILE* f = open_w(idx);
  fwrite(IDX, 1, 8, f);
  Bytes ih;
  put_u32(ih, VER); fwrite(ih.data(), 1, ih.size(), f);
  fwrite(token.data(), 1, token.size(), f);
  fwrite(inonce.data(), 1, inonce.size(), f);
  Bytes cl;
  for (int i = 0; i < 8; i++) cl.push_back((uint8_t)((icipher.size() >> (8 * i)) & 0xFF));
  fwrite(cl.data(), 1, cl.size(), f);
  fwrite(icipher.data(), 1, icipher.size(), f);
  fwrite(itag.data(), 1, itag.size(), f);
  fclose(f);
}

Bytes read_all(const std::filesystem::path& path) {
  std::ifstream f(path, std::ios::binary);
  return Bytes(std::istreambuf_iterator<char>(f), {});
}

void test_scale(const std::filesystem::path& path) {
  Index idx;
  idx.create(path, random_bytes(32), random_bytes(32), 1);
  std::vector<FileEntry> nodes;
  constexpr size_t count = 100000;
  for (size_t i = 0; i < count; ++i) {
    FileEntry e;
    e.id = i + 2;
    e.file_id = Bytes(16);
    e.name = std::to_string(i) + ".txt";
    nodes.push_back(e);
  }
  idx.build(nodes, {}, count + 2);
  assert(idx.stats().cached <= 256);
  std::printf("100k index: %llu pages, height %zu\n",
              static_cast<unsigned long long>(idx.live_page_count()), idx.stats().height);
  for (size_t i = 0; i < 10000; ++i) assert(idx.erase_node(nodes[i * 5].id));
  idx.commit();
  idx.reopen(1);
  idx.validate();
  assert(idx.node_count() == 90000);
  assert(idx.stats().cached <= 256);
  std::puts("10k sparse deletions PASS");
}

void test_nodes(const std::filesystem::path& path) {
  Index idx;
  Bytes key = random_bytes(32), token = random_bytes(32);
  idx.create(path, key, token, 5);
  FileEntry folder;
  folder.type = NodeType::Directory;
  folder.name = "a";
  idx.insert_node(folder);
  FileEntry other = folder;
  other.id = 0;
  other.name = "b";
  idx.insert_node(other);
  FileEntry child;
  child.file_id = random_bytes(16);
  for (auto parent : {folder.id, other.id}) {
    child.parent = parent;
    for (int i = 0; i < 180; ++i) {
      child.id = 0;
      child.name = std::to_string(i) + std::string(i % 5 == 0 ? 800 : 8, 's');
      idx.insert_node(child);
    }
  }
  idx.set_free({{10000, 200}});
  idx.commit();
  auto next = idx.next_node();
  assert(idx.erase_node(child.id));
  idx.set_free({});
  idx.reopen(5);  // discard all three pending tree changes
  idx.validate();
  int holes = 0;
  idx.iterate_free([&](const FreeRange& r) { assert(r.offset == 10000); ++holes; });
  assert(holes == 1);
  assert(idx.lookup(other.id, child.name)->id == child.id);
  assert(idx.lookup(folder.id, child.name)->id != child.id);
  for (auto parent : {folder.id, other.id}) {
    int count = 0;
    std::string last;
    idx.iterate_children(parent, [&](const FileEntry& e) {
      assert(e.parent == parent && last < e.name);
      last = e.name;
      ++count;
    });
    assert(count == 180);
  }
  assert(idx.erase_node(child.id));
  idx.commit();
  std::vector<FileEntry> nodes;
  idx.iterate_nodes([&](const FileEntry& e) { nodes.push_back(e); });
  idx.reindex(nodes, {}, 5);
  assert(idx.next_page() == idx.live_page_count() + 1);
  assert(!idx.lookup(other.id, child.name) && idx.next_node() == next);
  for (const auto& e : nodes) if (e.type == NodeType::File) assert(idx.erase_node(e.id));
  assert(idx.erase_node(folder.id) && idx.erase_node(other.id));
  idx.commit();
  idx.reopen(5);
  idx.validate();
  assert(idx.node_count() == 0 && idx.live_page_count() == 0);
  std::puts("Directory range, rollback, merge and stable IDs PASS");
}

std::string read_magic(const std::filesystem::path& p) {
  FILE* f = nullptr;
#ifdef _WIN32
  f = _wfopen(p.c_str(), L"rb");
#else
  f = std::fopen(p.string().c_str(), "rb");
#endif
  char m[8] = {0};
  fread(m, 1, 8, f);
  fclose(f);
  return std::string(m, 8);
}

}  // namespace

bool test_migration(bool v2) {
  std::filesystem::path dir = std::filesystem::temp_directory_path() /
                               std::filesystem::u8path("shinkuro_migration_" + to_hex(random_bytes(8)));
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);

  std::filesystem::path vault = dir / std::filesystem::u8path("v.vault");
  std::filesystem::path idx = dir / std::filesystem::u8path("v.vault.idx");
  std::string data = "AAAA legacy payload";

  build_legacy(vault, idx, "pw", data, v2);
  const auto original = read_all(vault), original_index = read_all(idx);
  if (v2) {
    test_nodes(dir / "nodes.idx");
    test_scale(dir / "scale.idx");
  }

  Vault v;
  bool ok = true;
  try {
    try {
      v.open(vault, "wrong");
      ok = false;
    } catch (const VaultError& e) {
      assert(e.code == "WRONG_PASSWORD" && read_all(idx) == original_index);
    }
    v.open(vault, "pw");
    assert(read_all(vault) == original);
#ifdef SHINKURO_TEST_FAULTS
    auto src = dir / "incoming.bin";
    std::ofstream(src) << "additional data";
    // Four content writes, then two pages with three writes each, then the slot.
    for (int fail : {1, 5, 11}) {
      fail_after_writes = fail;
      try {
        v.add(src);
        assert(false);
      } catch (const VaultError& err) {
        assert(err.code == "IO_ERROR");
      }
      fail_after_writes = -1;
      assert(v.is_open() && v.list()["count"].as_int() == 1 && read_all(vault) == original);
      v.lock();
      v.open(vault, "pw");
    }
    std::puts("Injected write failures PASS");
#endif
    Json list = v.list();
    int count = (int)list["count"].as_int();
    std::string name = list["files"].as_array()[0]["name"].as_string();
    if (count != 1 || name != "a.txt") {
      std::fprintf(stderr, "list mismatch: count=%d name=%s\n", count, name.c_str());
      ok = false;
    }

    // extract and verify
    Json ex = v.extract("a.txt");
    FILE* rf = nullptr;
#ifdef _WIN32
    rf = _wfopen(std::filesystem::u8path(ex["path"].as_string()).c_str(), L"rb");
#else
    rf = std::fopen(ex["path"].as_string().c_str(), "rb");
#endif
    std::string got(data.size(), '\0');
    fread(&got[0], 1, data.size(), rf);
    fclose(rf);
    if (got != data) {
      std::fprintf(stderr, "extract mismatch\n");
      ok = false;
    }

    std::string magic = read_magic(idx);
    if (magic != "SKIDX003") {
      std::fprintf(stderr, "index not migrated, magic=%s\n", magic.c_str());
      ok = false;
    }

    v.lock();
    // reopen migrated index
    v.open(vault, "pw");
    Json list2 = v.list();
    if ((int)list2["count"].as_int() != 1) ok = false;
    v.lock();
  } catch (const std::exception& e) {
    std::fprintf(stderr, "exception: %s\n", e.what());
    ok = false;
  }

  std::fprintf(stdout, "MIGRATION %s\n", ok ? "PASS" : "FAIL");
  v.lock();
  std::filesystem::remove_all(dir, ec);
  return ok;
}

int main() {
  return test_migration(false) && test_migration(true) ? 0 : 1;
}
