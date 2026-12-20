#include "vault.hpp"

#include <algorithm>
#include <cctype>
#include <ctime>
#include <unordered_set>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace shinkuro {
namespace fs = std::filesystem;
namespace {
constexpr size_t MAX_DEPTH = 128;

void check_name(const std::string& name) {
  if (name.empty() || name.size() > 1024 || name.back() == '.' || name.back() == ' ' ||
      name.find_first_of("/\\:*?\"<>|") != std::string::npos ||
      std::any_of(name.begin(), name.end(), [](unsigned char c) { return c < 32; }))
    throw VaultError("INVALID", "名称含非法字符或过长");
  auto stem = name.substr(0, name.find('.'));
  while (!stem.empty() && stem.back() == ' ') stem.pop_back();
  for (char& c : stem) c = std::toupper(static_cast<unsigned char>(c));
  if (stem == "CON" || stem == "PRN" || stem == "NUL" || stem == "AUX" ||
      stem == "CONIN$" || stem == "CONOUT$" ||
      (stem.size() == 4 && (stem.substr(0, 3) == "COM" || stem.substr(0, 3) == "LPT") &&
       std::isdigit(static_cast<unsigned char>(stem[3]))))
    throw VaultError("INVALID", "系统保留名称");
#ifdef _WIN32
  if (to_path(name).native().size() > 255) throw VaultError("INVALID", "名称过长");
#endif
}

void reject_link(const fs::path& p) {
#ifdef _WIN32
  DWORD attr = GetFileAttributesW(win_extended_path(p).c_str());
  if (attr == INVALID_FILE_ATTRIBUTES) throw VaultError("IO_ERROR", "无法读取文件属性");
  if (attr & FILE_ATTRIBUTE_REPARSE_POINT)
#else
  if (fs::is_symlink(fs::symlink_status(p)))
#endif
    throw VaultError("INVALID", "不支持符号链接或目录联接");
}

Json describe(const FileEntry& e) {
  return Json::Object{{"id", std::to_string(e.id)}, {"parent", std::to_string(e.parent)},
                      {"name", e.name}, {"type", e.type == NodeType::File ? "file" : "directory"},
                      {"size", e.size}, {"mtime", e.mtime}};
}

std::string folded(std::string s) {
  for (auto& c : s) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
  return s;
}
}  // namespace

FileEntry Vault::node(NodeID id) const {
  if (!open_) throw VaultError("NOT_OPEN", "保险柜未打开");
  if (id == ROOT_ID) {
    FileEntry root;
    root.id = ROOT_ID;
    root.parent = 0;
    root.type = NodeType::Directory;
    return root;
  }
  auto e = index_.find_node(id);
  if (!e) throw VaultError("NOT_FOUND", "节点不存在");
  return *e;
}

NodeID Vault::root_file(const std::string& name) const {
  if (!open_) throw VaultError("NOT_OPEN", "保险柜未打开");
  auto e = index_.lookup(ROOT_ID, name);
  if (!e || e->type != NodeType::File) throw VaultError("NOT_FOUND", "根目录文件不存在");
  return e->id;
}

std::vector<FileEntry> Vault::snapshot() const {
  std::vector<FileEntry> out;
  index_.iterate_nodes([&](const auto& e) { out.push_back(e); });
  return out;
}

std::vector<FileEntry> Vault::children(NodeID id) const {
  if (node(id).type != NodeType::Directory) throw VaultError("INVALID", "需要目录");
  std::vector<FileEntry> out;
  index_.iterate_children(id, [&](const auto& e) { out.push_back(e); });
  return out;
}

Json Vault::list(NodeID parent) const {
  Json::Array entries;
  for (const auto& e : children(parent)) entries.push_back(describe(e));
  return Json::Object{{"parent", std::to_string(parent)}, {"entries", std::move(entries)},
                      {"physical_size", vault_file_size()}, {"free_bytes", free_bytes()}};
}

Json Vault::stats() const {
  if (!open_) throw VaultError("NOT_OPEN", "保险柜未打开");
  auto s = index_.stats();
  return Json::Object{{"height", s.height}, {"nodes", index_.node_count()},
                      {"pages", index_.next_page() - 1}, {"live_pages", index_.live_page_count()},
                      {"cache_hits", s.hits}, {"cache_misses", s.misses}, {"cached", s.cached},
                      {"page_writes", s.writes}, {"commits", s.commits}};
}

size_t Vault::depth(NodeID id) const {
  size_t d = 0;
  while (id != ROOT_ID) {
    if (++d > MAX_DEPTH) throw VaultError("INVALID", "目录层级过深");
    id = node(id).parent;
  }
  return d;
}

Json Vault::path(NodeID id) const {
  Json::Array chain;
  while (id) {
    const auto e = node(id);
    chain.push_back(describe(e));
    id = e.parent;
  }
  std::reverse(chain.begin(), chain.end());
  return chain;
}

Json Vault::stat(NodeID id) const {
  auto e = node(id);
  Json result = describe(e);
  uint64_t bytes = e.size, count = 0;
  std::vector<NodeID> pending;
  if (e.type == NodeType::Directory) pending.push_back(id);
  while (!pending.empty()) {
    auto dir = pending.back();
    pending.pop_back();
    for (const auto& child : children(dir)) {
      ++count;
      bytes += child.size;
      if (child.type == NodeType::Directory) pending.push_back(child.id);
    }
  }
  result["total_size"] = bytes;
  result["descendants"] = count;
  return result;
}

Json Vault::search(NodeID parent, const std::string& query, bool recursive) const {
  const auto term = folded(query);
  Json::Array hits;
  std::vector<NodeID> pending{parent};
  while (!pending.empty()) {
    auto dir = pending.back();
    pending.pop_back();
    for (const auto& child : children(dir)) {
      if (recursive && child.type == NodeType::Directory) pending.push_back(child.id);
      if (folded(child.name).find(term) == std::string::npos) continue;
      auto result = describe(child);
      result["path"] = path(child.id);
      hits.push_back(std::move(result));
    }
  }
  return hits;
}

void Vault::rollback() {
  try {
    reload_index_state();
    // A failed append may have written a partial block. Never truncate until
    // we know which superblock actually won a failed final sync.
    validate_layout();
    trim_trailing_garbage();
    std::vector<FileEntry>().swap(files_);
  } catch (...) {
    lock();
  }
}

void Vault::mutate(const std::function<void()>& action) {
  if (!open_) throw VaultError("NOT_OPEN", "保险柜未打开");
  const auto before = free_;
  try {
    action();
    index_.update_free(before, free_);
    index_.commit();
  } catch (...) {
    rollback();
    throw;
  }
  try {
    maybe_auto_reindex();
  } catch (const std::exception& err) {
    if (!index_.is_open()) lock();
    std::fprintf(stderr, "[shinkuro] reindex failed: %s\n", err.what());
  }
}

FileEntry Vault::stage_directory(NodeID parent, const std::string& name) {
  check_name(name);
  FileEntry e;
  e.name = name;
  e.type = NodeType::Directory;
  e.parent = parent;
  e.seq = index_.next_node();
  e.mtime = std::time(nullptr);
  index_.insert_node(e);
  return e;
}

Json Vault::mkdir(NodeID parent, const std::string& name) {
  if (depth(parent) >= MAX_DEPTH) throw VaultError("INVALID", "目录层级过深");
  FileEntry e;
  mutate([&] { e = stage_directory(parent, name); });
  return describe(e);
}

Json Vault::rename(NodeID id, const std::string& name) {
  if (id == ROOT_ID) throw VaultError("INVALID", "不能重命名根目录");
  auto e = node(id);
  check_name(name);
  mutate([&] { index_.relocate(id, e.parent, name); });
  e.name = name;
  return describe(e);
}

void Vault::check_move(const FileEntry& e, NodeID parent) const {
  NodeID id = e.id;
  size_t new_depth = depth(parent) + 1;
  if (new_depth > MAX_DEPTH) throw VaultError("INVALID", "目录层级过深");
  if (e.type == NodeType::Directory && new_depth > depth(id)) {
    std::vector<std::pair<NodeID, size_t>> pending{{id, new_depth}};
    while (!pending.empty()) {
      auto [dir, d] = pending.back();
      pending.pop_back();
      for (const auto& child : children(dir)) {
        if (d == MAX_DEPTH) throw VaultError("INVALID", "移动后目录层级过深");
        if (child.type == NodeType::Directory) pending.emplace_back(child.id, d + 1);
      }
    }
  }
}

Json Vault::move_nodes(const std::vector<NodeID>& ids, NodeID parent) {
  auto roots = selection(ids);
  if (node(parent).type != NodeType::Directory) throw VaultError("INVALID", "目标不是目录");
  for (const auto& e : roots) check_move(e, parent);
  Json::Array moved;
  mutate([&] {
    for (auto& e : roots) {
      index_.relocate(e.id, parent, e.name);
      e.parent = parent;
      moved.push_back(describe(e));
    }
  });
  return moved;
}

std::vector<FileEntry> Vault::selection(const std::vector<NodeID>& ids) const {
  if (ids.empty()) throw VaultError("INVALID", "未选择节点");
  std::unordered_set<NodeID> selected(ids.begin(), ids.end());
  if (selected.count(ROOT_ID)) throw VaultError("INVALID", "不能操作根目录");
  std::vector<FileEntry> roots;
  std::unordered_set<NodeID> seen;
  for (NodeID id : ids) {
    if (!seen.insert(id).second) continue;
    auto e = node(id);
    NodeID at = e.parent;
    while (at != ROOT_ID && !selected.count(at)) at = node(at).parent;
    if (at == ROOT_ID) roots.push_back(e);
  }
  return roots;
}

Json Vault::remove_nodes(const std::vector<NodeID>& ids, bool recursive) {
  auto items = selection(ids);
  for (size_t i = 0; i < items.size(); ++i) {
    if (items[i].type == NodeType::Directory) {
      auto sub = children(items[i].id);
      if (!recursive && !sub.empty()) throw VaultError("NOT_EMPTY", "目录非空");
      items.insert(items.end(), sub.begin(), sub.end());
    }
  }
  uint64_t freed = 0, target = 0;
  mutate([&] {
    for (auto it = items.rbegin(); it != items.rend(); ++it) {
      if (!index_.erase_node(it->id)) throw VaultError("CORRUPT", "节点不存在");
      if (it->type == NodeType::File) {
        uint64_t length = it->size + 36;  // nonce + length + payload + tag
        add_free(it->offset, length);
        freed += length;
      }
    }
    target = reclaim_trailing_free();
  });
  if (target && open_) {
    try {
      truncate_vault(target);
    } catch (const VaultError& err) {
      std::fprintf(stderr, "[shinkuro] trim failed: %s\n", err.what());
    }
  }
  return Json::Object{{"freed", freed}, {"deleted", uint64_t(items.size())}};
}

Json Vault::import_paths(NodeID parent, const std::vector<fs::path>& sources) {
  if (sources.empty() || node(parent).type != NodeType::Directory)
    throw VaultError("INVALID", "需要源文件和目标目录");
  Json::Array added;
  uint64_t count = 0;
  auto load = [&](auto& self, const fs::path& p, NodeID dir, size_t d) -> FileEntry {
    if (d > MAX_DEPTH) throw VaultError("INVALID", "目录层级过深");
    reject_link(p);
    auto name = p.filename().u8string();
    check_name(name);
    ++count;
    if (!fs::is_directory(p)) {
      if (fs::equivalent(p, vault_path_) || fs::equivalent(p, index_path_))
        throw VaultError("INVALID", "不能导入保险柜自身");
      return stage_file(dir, p);
    }
    auto e = stage_directory(dir, name);
    for (const auto& child : fs::directory_iterator(p)) self(self, child.path(), e.id, d + 1);
    return e;
  };
  mutate([&] {
    for (const auto& src : sources) added.push_back(describe(load(load, src, parent, depth(parent) + 1)));
  });
  return Json::Object{{"added", std::move(added)}, {"count", count}};
}

Json Vault::export_nodes(const std::vector<NodeID>& ids, const fs::path& dir) {
  auto roots = selection(ids);
  reject_link(dir);
  if (!fs::is_directory(dir)) throw VaultError("INVALID", "需要目标目录");
  std::vector<fs::path> created;
  auto save = [&](auto& self, const FileEntry& e, const fs::path& parent) -> void {
    check_name(e.name);
    auto dst = parent / to_path(e.name);
    if (fs::exists(fs::symlink_status(dst))) throw VaultError("EXISTS", "目标已存在: " + e.name);
    if (e.type == NodeType::File) {
      decrypt_to(e, dst, false);
      created.push_back(dst);
    } else {
      if (!fs::create_directory(dst)) throw VaultError("EXISTS", "目标目录已存在");
      created.push_back(dst);
      for (const auto& child : children(e.id)) self(self, child, dst);
    }
  };
  try {
    for (const auto& e : roots) save(save, e, dir);
  } catch (...) {
    std::error_code ec;
    for (auto i = created.rbegin(); i != created.rend(); ++i) fs::remove(*i, ec);
    throw;
  }
  return Json::Object{{"count", uint64_t(created.size())}, {"dir", dir.u8string()}};
}

}  // namespace shinkuro
