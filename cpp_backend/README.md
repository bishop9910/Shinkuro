# Shinkuro Vault Backend (C++17)

[简体中文](README.md) | [English](README.en.md)

独立进程实现的加密保险柜引擎。Electron 主进程通过 **换行分隔的 JSON-RPC**（stdin/stdout）
与它通信，文件内容在 C++ 层完成 AES-256-GCM 加解密与压缩/扩容，前端不直接接触明文。

## 依赖（唯一需要安装的第三方库）

| 依赖 | 用途 | 安装方式（Windows / MSYS2） | 安装方式（Linux） |
|------|------|------------------------------|-------------------|
| **OpenSSL (libcrypto)** | AES-256-GCM、PBKDF2-HMAC-SHA256、HKDF、安全随机数 | `pacman -S mingw-w64-x86_64-openssl` | `apt install libssl-dev`（Arch：`openssl`；Fedora：`openssl-devel`） |
| g++ | 编译 | `pacman -S mingw-w64-x86_64-gcc` | `apt install build-essential`（或发行版等价包） |

> JSON 解析器已自研内置（`src/json.hpp`），无其他第三方依赖。

## 编译

Windows（MinGW-w64，静态编译）：

```bat
cd cpp_backend
build.bat            REM 发布版 ( -O2 )
build.bat debug      REM 调试版 ( -O0 -g )
```

Linux（发行版 g++）：

```sh
bash cpp_backend/build.sh          # 发布版 ( -O2 )
bash cpp_backend/build.sh debug    # 调试版 ( -O0 -g )
```

Windows 产出：`cpp_backend/build/vault_backend.exe`，使用 `-static` 静态编译，libstdc++ /
libgcc / winpthread / libcrypto 全部链接进 exe，**无需任何额外的运行时 DLL**，
拷贝到任意机器都能直接启动（不会再出现 `0xC0000135 DLL 缺失`）。

Linux 产出：`cpp_backend/build/vault_backend`（无后缀），依赖系统 OpenSSL 运行库。

- 需要 OpenSSL 的**静态库**（标准 `mingw-w64-*-openssl` 包已包含 `libcrypto.a`）。
- 若链接报 `std::filesystem` 符号缺失（g++ < 9），在命令行末尾追加 `-lstdc++fs`。

## 文件格式

每个保险柜由 **两个强绑定的文件** 组成，创建时自动生成在 `.vault` 旁边：

```
我的保险柜.vault       加密内容容器
我的保险柜.vault.idx   加密索引文件
```

### 强绑定机制

- 创建时生成 32 字节随机 **pair_token**，同时写入 `.vault` 头部与 `.idx` 头部。
- 索引加密密钥与内容加密密钥都由 `pair_token` 经 HKDF 派生，因此：
  - 用其它保险柜的索引替换本索引 → 密钥不匹配，无法解密；
  - 用其它保险柜的 `.vault` 替换本文件 → `pair_token` 不一致，直接拒绝。
- 打开时会校验两侧 `pair_token`，不一致立即报「保险柜与索引文件不匹配」。

### 密钥派生

```
master_key = PBKDF2-HMAC-SHA256(password, salt(16B), 600000, 32B)
idx_key    = HKDF-SHA256(master_key, "SKidxv1",  pair_token, 32B)
chunk_key  = HKDF-SHA256(master_key, "SKchnkv1", pair_token, 32B)
```

### `.vault` 布局

```
[0..95]  头部：magic(8) | version(4) | iterations(4) | salt(16) | pair_token(32) | reserved(32)
[96..]   数据块序列，每块一个文件：
         nonce(12) | data_len(8) | ciphertext(data_len) | tag(16)
```

- 每个文件块用独立的随机 nonce，AES-256-GCM 认证加密，AAD = file_id(16) + data_len(8)。
- GCM 不填充，`ciphertext 长度 == 明文长度`。
- **添加文件**：优先复用索引里记录的空闲洞（best-fit），没有再向 `.vault` 末尾追加一个块。
- **删除文件**：惰性删除——先原子提交索引（把该块标记为空闲），再截断文件尾部实现
  「删除即缩水」。中间留下的洞会被后续添加复用，避免大保险柜删除一个文件也要 O(整个文件) 拷贝。
- 空闲洞（含跨文件合并）随索引持久化，`compact` 用「临时文件 + 原子替换」把洞消除、真正缩水。

### `.idx` 布局（version 3，加密 B+ 树）

索引文件是**定长页**的序列，每个树节点一页、独立 AES-256-GCM 加密，页 id 即物理槽位：

```
[0..63]    固定头（明文）：
            magic(8)="SKIDX003" | version(4)=3 | pair_token(32)
            page_size(4)=4096 | generation(8) | reserved(8)
[64..255]  两个 superblock 槽（各 96B）：
            nonce(12) | GCM(superblock 64B) | tag(16) | pad
[256..]    页槽位区：槽 1..N，每槽 = nonce(12) | GCM(页 4096B) | tag(16)
```

- 节点树按大端 64 位节点 ID 排序。值依次存储 size、offset、mtime、16 字节 file_id、seq、parent、1 字节类型和 UTF-8 名称。目录的内容字段为零。根目录隐式存在，ID 为 1。
- 目录项树用大端父目录 ID 拼接名称作为键，值是大端节点 ID。按父 ID 范围扫描得到直接子项。同一目录内按名称字节判重。空洞树仍按偏移排序。
- 超级块依次存储八个小端 64 位整数 `seq, root_nodes, root_free, next_page, node_count, root_entries, generation, next_node`。三棵树共用一次提交。先同步写时复制的新页，再写入并同步备用超级块。打开时选取认证成功且序号最大的槽。
- 首次成功打开 V1 JSON 或 V2 分页索引时，将原文件放入根目录。临时 V3 索引经重新打开、比对节点和空洞后才替换原索引。旧应用无法读取 V3，升级前请成对备份。迁移本身不改写内容块。无参数 `list` 与按名调用仍只访问根目录文件。

## 目录接口

请求的 `params` 中，节点 ID 用十进制字符串表示，根为 `"1"`。外层请求编号仍为数字。目录项按 UTF-8 字节区分大小写，层级上限 128。新建和重命名采用 Windows 文件名限制。

| 方法 | 参数 | 返回 |
|---|---|---|
| `list` | parent | entries、容量统计 |
| `mkdir` / `rename` | parent 或 id，另传 name | 节点 |
| `move` | id 或 ids，另传 parent | 节点或数组 |
| `stat` / `get_path` | id | 含后代数和总大小的属性，或从根开始的路径数组 |
| `search` | parent、query、recursive | 带 path 的匹配项，ASCII 字母忽略大小写 |
| `import_paths` / `import_directory` | parent，另传 paths 或 src | added 顶层节点、count 总数 |
| `extract` / `extract_to` | id，后者另传 dest | 临时文件或另存路径 |
| `export_nodes` / `extract_directory` | ids 或 id，另传 dest | 目标目录和导出数 |
| `delete` | id 或 ids，recursive 默认 false | deleted、freed |
| `index_stats` | 无 | 树高、有效页、缓存及提交计数 |

批量导入、移动和删除各自提交一次。非空目录删除需显式传 `recursive: true`，否则返回 `NOT_EMPTY`。导入拒绝目录联接、符号链接和当前保险柜。批量导出不会覆盖同名目标，失败时尽量移除本次创建的项目。缓存最多保留 256 个已提交页，事务中尚未提交的页单独保留。索引重新打开后计数清零。

## Windows 回归

从仓库根目录运行，先退出开发实例。故障开关只用于独立测试程序。

```powershell
pnpm build:backend
node cpp_backend/tests/test_storage.mjs
g++ -DSHINKURO_TEST_FAULTS -static -std=c++17 -O2 -Icpp_backend/src cpp_backend/tests/test_migration.cpp cpp_backend/src/vault.cpp cpp_backend/src/directory.cpp cpp_backend/src/index.cpp cpp_backend/src/crypto.cpp -o cpp_backend/build/test_migration.exe -lcrypto -lws2_32 -lcrypt32 -ladvapi32
cpp_backend/build/test_migration.exe
pnpm exec electron electron/tests/vault-ipc.cjs
```

## 原子性与崩溃恢复

- 索引的每次变更（增/删文件、变更空洞表）都是**原子**的：copy-on-write + 双槽 superblock +
  `fsync`，崩溃只会落在「旧状态」或「新状态」，绝不会出现半写坏的索引。
- `add` 先检查写入结果、同步并关闭内容文件，再提交索引：崩溃只会留下一个孤儿块（下次 `open` 时按引用范围自动截掉尾部），
  不会破坏数据。
- `delete` 先在索引里把尾部空洞一并移出并提交，**然后**才截断 `.vault`：索引绝不描述 EOF 之后的
  字节，截断是幂等的，崩溃后 `open` 自愈。反过来的顺序（先截断、后提交）会让索引留下指向 EOF 之外的
  空洞，而 `open` 的完整性校验会把它当成 `CORRUPT`——「文件全删光、锁上再打开」报「保险箱损坏」正是
  这个顺序造成的。
- `open` 对这类「空洞指向 EOF 之后」的索引是容错的：丢弃/钳制越界空洞并重建索引，因此旧版本留下的
  空保险柜（或截断后残留尾部空洞的保险柜）会按它真实的内容打开，不会被判为损坏。
- `compact` / `change_password` 会同时替换 `.vault` 与 `.idx` 两个文件：采用
  「写 `*.tmp` → `fsync` → 备份 `*.old` → 重命名替换 → 删除 `*.old`」，并在两个文件头各写入一个
  单调递增的 **`generation`**。`open()` 时若发现残留 `*.old`/`*.tmp`，比较两侧明文 `generation`：
  - 一致 → 视为已完整提交，清理残留；
  - 不一致 → 回滚到 `*.old` 备份对（`change_password` 撕裂时需用旧密码重试）。
- 恢复会先查找缺失正式文件对应的备份，再校验恢复后的文件对。改密紧排所有存活块、重算偏移并清空空洞表。导出先写入目标目录内的随机临时文件，认证及同步成功后才替换目标。

## RPC 协议

每行一个 JSON 请求，响应一行 JSON。长耗时操作（`add` / `compact` / `change_password`）期间，
后端会额外输出与请求相同 `id` 的进度通知行（无 `ok`/`result`），供 Electron 主进程转发给前端进度条：

```json
{"id":2,"progress":{"phase":"encrypt","done":1048576,"total":4194304}}
```

`phase` 取值：`encrypt`（添加加密）、`compact`（整理）、`reencrypt`（改密重加密）。

```json
{"id":1,"method":"create","params":{"path":"D:/a.vault","password":"pw"}}
{"id":1,"method":"open","params":{"path":"D:/a.vault","password":"pw"}}
{"id":1,"method":"lock"}
{"id":1,"method":"list"}
{"id":1,"method":"add","params":{"src":"C:/file.pdf"}}
{"id":1,"method":"extract","params":{"name":"file.pdf"}}
{"id":1,"method":"extract_to","params":{"name":"file.pdf","dest":"D:/out/file.pdf"}}
{"id":1,"method":"change_password","params":{"old_password":"old","new_password":"new"}}
{"id":1,"method":"delete","params":{"name":"file.pdf"}}
{"id":1,"method":"compact"}
{"id":1,"method":"shutdown"}
```

错误码：`NOT_OPEN` / `ALREADY_EXISTS` / `WRONG_PASSWORD` / `CORRUPT` / `MISMATCHED_PAIR` /
`NOT_FOUND` / `EXISTS` / `INVALID` / `IO_ERROR` / `CRYPTO_ERROR` / `INTERNAL`。

## 安全要点

- 密钥、`pair_token`、文件表、临时明文在锁定（`lock`/`shutdown`）或析构时用
  `OPENSSL_cleanse` 清零后再释放。
- 双击「打开文件」会把解密后的临时文件写到随机子目录，锁定/退出时对该目录逐文件
  覆写归零并删除。临时目录按下述顺序尝试，全部失败时才报错：
  1. `SHINKURO_TEMP_DIR`（Electron 主进程会设为 `<userData>\vault-temp`）；
  2. `%TEMP%\shinkuro-vault\`；
  3. `%LOCALAPPDATA%\Shinkuro\vault-temp\`；
  4. 保险柜所在目录下的 `.shinkuro-temp\`。
  这样即使系统临时目录因权限/杀软策略拒绝创建子目录，打开文件仍然可用；失败时
  错误信息会带上具体路径与 Win32 错误码。临时文件名取自条目序号加随机后缀
  （保留扩展名），不沿用原文件名——否则超长文件名叠上临时目录会越过 Windows
  `MAX_PATH`（260）导致「无法写入文件」。
- `extract_to` 写到用户选定路径：Windows 下 `fopen_path` 对接近 260 字符的绝对路径
  自动改用 `\\?\` 扩展形式打开，长目标路径同样可用。
- 从 stdin 读取的请求行容忍 UTF-8 BOM 与 CRLF（PowerShell 管道会带这两者）。
- 密码字符串在用完 `derive_keys` 后立即清零。
- 保险柜打开期间，后端会持有 `.vault` / `.idx` 的文件句柄且不共享删除权限（Windows），
  从而阻止用户误删正在使用的保险柜文件；锁定/退出后自动释放。

> 注意：若某临时文件正被外部程序（如 PDF 阅读器）占用，Windows 下删除可能失败，
> 该文件会残留于 `%TEMP%\shinkuro-vault\`，可手动清理。
