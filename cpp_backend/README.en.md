# Shinkuro Vault Backend (C++17)

[简体中文](README.md) | [English](README.en.md)

A standalone-process encrypted vault engine. The Electron main process talks to it over **newline-delimited JSON-RPC** (stdin/stdout); AES-256-GCM encryption/decryption and compression/expansion all happen in this C++ layer, so the frontend never touches plaintext.

## Dependencies (the only third-party library you need)

| Dependency | Purpose | Install (Windows / MSYS2) | Install (Linux) |
|------------|---------|---------------------------|-----------------|
| **OpenSSL (libcrypto)** | AES-256-GCM, PBKDF2-HMAC-SHA256, HKDF, secure random | `pacman -S mingw-w64-x86_64-openssl` | `apt install libssl-dev` (Arch: `openssl`; Fedora: `openssl-devel`) |
| g++ | Compiler | `pacman -S mingw-w64-x86_64-gcc` | `apt install build-essential` (or the distro equivalent) |

> The JSON parser is self-contained (`src/json.hpp`); there are no other third-party dependencies.

## Build

Windows (MinGW-w64, statically linked):

```bat
cd cpp_backend
build.bat            REM release build ( -O2 )
build.bat debug      REM debug build ( -O0 -g )
```

Linux (distro g++):

```sh
bash cpp_backend/build.sh          # release build ( -O2 )
bash cpp_backend/build.sh debug    # debug build ( -O0 -g )
```

Windows output: `cpp_backend/build/vault_backend.exe`, compiled with `-static`, so libstdc++ /
libgcc / winpthread / libcrypto are all linked into the exe and **no additional runtime DLLs
are required**; it starts on any machine (no more `0xC0000135 missing DLL`).

Linux output: `cpp_backend/build/vault_backend` (no suffix); it links against the system OpenSSL runtime.

- You need the **static** OpenSSL library (the standard `mingw-w64-*-openssl` packages already ship `libcrypto.a`).
- If the link fails with missing `std::filesystem` symbols (g++ < 9), append `-lstdc++fs` at the end of the command line.

## File format

Every vault consists of **two tightly bound files**, generated next to the `.vault` on creation:

```
我的保险柜.vault       encrypted content container
我的保险柜.vault.idx   encrypted index file
```

### Pair binding

- On creation a random 32-byte **pair_token** is generated and written into both the `.vault` header and the `.idx` header.
- The index key and content key are both derived from the `pair_token` via HKDF, therefore:
  - swapping this index with another vault's index → keys mismatch, cannot decrypt;
  - swapping this `.vault` with another vault's file → `pair_token` mismatch, rejected outright.
- On open both `pair_token` values are verified; a mismatch fails immediately with "vault and index do not match".

### Key derivation

```
master_key = PBKDF2-HMAC-SHA256(password, salt(16B), 600000, 32B)
idx_key    = HKDF-SHA256(master_key, "SKidxv1",  pair_token, 32B)
chunk_key  = HKDF-SHA256(master_key, "SKchnkv1", pair_token, 32B)
```

### `.vault` layout

```
[0..95]  header: magic(8) | version(4) | iterations(4) | salt(16) | pair_token(32) | reserved(32)
[96..]   data block sequence, one block per file:
         nonce(12) | data_len(8) | ciphertext(data_len) | tag(16)
```

- Each file block uses its own random nonce and AES-256-GCM authenticated encryption, AAD = file_id(16) + data_len(8).
- GCM uses no padding, so `ciphertext length == plaintext length`.
- **Adding a file**: first reuse a free hole recorded in the index (best-fit); only when none fits append a new block at the end of `.vault`.
- **Deleting a file**: lazy delete — first commit the index atomically (marking the block free), then truncate the file tail, achieving "delete shrinks the file". Holes left in the middle are reused by later adds, so deleting one file from a large vault does not need an O(entire file) copy.
- Free holes (including cross-file merging) are persisted with the index; `compact` removes them with a "temp file + atomic replace" and really shrinks the vault.

### `.idx` layout (version 3, encrypted B+ tree)

The index file is a sequence of **fixed-size pages**, one page per tree node, each independently AES-256-GCM encrypted, with the page id being its physical slot:

```
[0..63]    fixed header (plaintext):
           magic(8)="SKIDX003" | version(4)=3 | pair_token(32)
           page_size(4)=4096 | generation(8) | reserved(8)
[64..255]  two superblock slots (96B each):
           nonce(12) | GCM(superblock 64B) | tag(16) | pad
[256..]    page slot area: slots 1..N, each = nonce(12) | GCM(page 4096B) | tag(16)
```

- The node tree uses big-endian 64-bit node IDs. Values contain size, offset, mtime, 16-byte file_id, seq, parent, a one-byte type and a UTF-8 name. Directories have zeroed content fields. The implicit root has ID 1.
- The directory tree maps a big-endian parent ID followed by name bytes to a big-endian node ID. A parent range scan lists direct children. Names are byte-unique within each directory. The free tree remains ordered by offset.
- Each superblock stores eight little-endian 64-bit integers in order, `seq, root_nodes, root_free, next_page, node_count, root_entries, generation, next_node`. All three trees commit together. Sync copy-on-write pages first, then write and sync the inactive superblock. Open selects the authenticated slot with the highest sequence number.
- V1 JSON and V2 paged indexes migrate on first successful open. Existing files go into the root. The engine reopens the temporary V3 index and compares nodes and free ranges before replacing the old index. Back up both files before upgrading. Older apps cannot read V3. Migration itself leaves content blocks untouched. Parameterless `list` and name-based requests still address root files only.

## Directory API

Use decimal node ID strings inside `params`, starting at root `"1"`. The outer request ID remains numeric. Names are case-sensitive UTF-8 bytes. Maximum depth is 128. Creation and renaming use Windows filename restrictions.

| Method | Parameters | Result |
|---|---|---|
| `list` | parent | entries and storage metrics |
| `mkdir` / `rename` | parent or id, plus name | node |
| `move` | id or ids, plus parent | node or array |
| `stat` / `get_path` | id | metadata with descendant count and total size, or path from root |
| `search` | parent, query, recursive | matching entries including path, ASCII case-insensitive |
| `import_paths` / `import_directory` | parent, plus paths or src | added top-level nodes and total count |
| `extract` / `extract_to` | id, plus dest for the latter | temporary or saved file path |
| `export_nodes` / `extract_directory` | ids or id, plus dest | destination directory and export count |
| `delete` | id or ids, recursive defaults to false | deleted, freed |
| `index_stats` | none | height, reachable pages, cache and commit counters |

Batch imports, moves and deletes each use one commit. Nonempty directories require `recursive: true` or deletion returns `NOT_EMPTY`. Imports reject junctions, symlinks and the active vault. Batch exports refuse existing targets and attempt to clean up new items on failure. The cache retains up to 256 committed pages plus pending transaction pages. Counters reset on index reopen.

## Windows regression tests

Run from the repository root after closing development instances. The fault flag is only for the standalone test executable.

```powershell
pnpm build:backend
node cpp_backend/tests/test_storage.mjs
g++ -DSHINKURO_TEST_FAULTS -static -std=c++17 -O2 -Icpp_backend/src cpp_backend/tests/test_migration.cpp cpp_backend/src/vault.cpp cpp_backend/src/directory.cpp cpp_backend/src/index.cpp cpp_backend/src/crypto.cpp -o cpp_backend/build/test_migration.exe -lcrypto -lws2_32 -lcrypt32 -ladvapi32
cpp_backend/build/test_migration.exe
pnpm exec electron electron/tests/vault-ipc.cjs
```

## Atomicity and crash recovery

- Every index change (add/delete file, free-table change) is **atomic**: copy-on-write + dual superblock + `fsync`, so a crash lands on either the "old state" or the "new state", never a half-written index.
- `add` checks, syncs and closes the content file before committing the index: a crash leaves only an orphan block (trimmed from the tail on the next `open` by the referenced range), never damaged data.
- `delete` removes the trailing holes from the index and commits **before** truncating the `.vault`: the index never describes bytes beyond EOF, truncation is idempotent, and `open` self-heals after a crash. The opposite order (truncate first, commit afterwards) leaves holes pointing past EOF in the index, which `open`'s integrity check reports as `CORRUPT` — that order is exactly what produced the "vault is corrupted" error after deleting every file, locking and reopening.
- `open` tolerates indexes whose holes point past EOF: out-of-range holes are dropped/clamped and the index is rebuilt, so an empty vault left by an older version (or one with a trailing hole left after truncation) opens according to its real contents instead of being reported as corrupted.
- `compact` / `change_password` replace both `.vault` and `.idx`: "write `*.tmp` → `fsync` → back up `*.old` → rename replace → delete `*.old`", and write a monotonically increasing **`generation`** into both file headers. On `open()`, leftover `*.old`/`*.tmp` files are compared by plaintext `generation`:
  - equal → commit was complete, clean up the leftovers;
  - different → roll back to the `*.old` backup pair (a torn `change_password` must be retried with the old password).
- Recovery checks backups for missing live files before validating the restored pair. Password changes pack all live chunks, recompute offsets and clear the free list. Extraction writes a random temporary file in the destination directory and replaces the target only after authentication and sync succeed.

## RPC protocol

One JSON request per line, one JSON response per line. During long operations (`add` / `compact` / `change_password`) the backend additionally emits progress notification lines with the same `id` (no `ok`/`result`), which the Electron main process forwards to the frontend progress bar:

```json
{"id":2,"progress":{"phase":"encrypt","done":1048576,"total":4194304}}
```

`phase` values: `encrypt` (add encryption), `compact` (compaction), `reencrypt` (password-change re-encryption).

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

Error codes: `NOT_OPEN` / `ALREADY_EXISTS` / `WRONG_PASSWORD` / `CORRUPT` / `MISMATCHED_PAIR` /
`NOT_FOUND` / `EXISTS` / `INVALID` / `IO_ERROR` / `CRYPTO_ERROR` / `INTERNAL`.

## Security notes

- Keys, `pair_token`, the file table and temporary plaintext are zeroed with `OPENSSL_cleanse` before being freed on lock (`lock`/`shutdown`) or destruction.
- Double-clicking "open file" writes the decrypted temp file into a random subdirectory; on lock/exit every file there is overwritten with zeros and deleted. The temp directory is chosen in this order, and only when all of them fail does the call report an error:
  1. `SHINKURO_TEMP_DIR` (the Electron main process sets it to `<userData>\vault-temp`);
  2. `%TEMP%\shinkuro-vault\`;
  3. `%LOCALAPPDATA%\Shinkuro\vault-temp\`;
  4. `.shinkuro-temp\` next to the vault file.
  This keeps "open" working even when the system temp directory refuses to create subdirectories (permissions, AV or policy restrictions); the error message names the exact path and Win32 error code. The temp name is the entry sequence number plus a random suffix (extension preserved), not the original name — a long stored name plus the temp directory would otherwise exceed the Windows `MAX_PATH` (260) limit and fail with "cannot write file".
- `extract_to` writes to the path the user picked: on Windows `fopen_path` switches absolute paths close to 260 characters to the `\\?\` extended form, so long destinations work too.
- Request lines read from stdin tolerate a UTF-8 BOM and CRLF (PowerShell pipes add both).
- The password string is zeroed immediately after `derive_keys` uses it.
- While a vault is open the backend holds file handles for `.vault` / `.idx` that do not share delete access (Windows), preventing accidental deletion of a vault in use; they are released automatically on lock/exit.

> Note: if a temporary file is held by another program (e.g. a PDF reader), deletion may fail on Windows; the file then stays under `%TEMP%\shinkuro-vault\` and can be cleaned up manually.
