# Shinkuro Vault

A local encrypted vault: files are stored with **AES-256-GCM**, the UI handles interaction, and all encryption/decryption, compression and key management run in **C++17** for speed and safety.

> One vault = one `.vault` encrypted container + one `.vault.idx` encrypted index. The two are tightly bound and neither is usable without the other.

**Upgrade notice** On first successful open, V1 and V2 indexes automatically migrate to V3. Older applications cannot read V3. Back up both files together before upgrading. The [directory RPC](cpp_backend/README.en.md#directory-api) and Electron bridge support directory management, recursive imports and exports, and search. The browser supports nested folders, breadcrumbs and batch operations.

## ✨ Features

- **Create / open a vault**: `.vault` (encrypted container) and `.vault.idx` (encrypted index) are generated as a pair and bound to each other.
- **Browse files** with a lazy folder tree. Double-click a folder, jump through breadcrumbs, or press `Alt+Up` to go up one level. Sort by name, size or modification time with folders first.
- **Search**: filter the list by file name as you type (case-insensitive; `Ctrl+F` focuses the box, `Esc` clears it) and matched characters are highlighted in the name.
- **File type badges**: common extensions get a small `PDF` / `IMG` / `XLS` / `ZIP` style plate; anything unrecognised is labelled `UNK` (unknown file).
- **Drag & drop**: drop files onto the window to encrypt and store them, several at a time.
- **Batch actions** use checkboxes or Shift selection. Right-click for properties, moving, export and deletion. Folder exports preserve hierarchy and empty folders. Batch exports stop on existing targets without overwriting. Folder deletion includes all descendants.
- **Idle auto-lock**: choose the idle timeout in settings (20 minutes by default, can be turned off); when it fires the keys are wiped and the password is required again.
- **Double-click to open**: decrypts the file to the system temp directory and opens it with the default program (prefers `<userData>/vault-temp` and grants the "All application packages" ACEs, so packaged apps such as Photos and Media Player can open it too).
- **Extract files**: decrypt and export any file to a location you choose (Save As).
- **Change password**: re-encrypts block by block; the old password stops working immediately, no re-import needed.
- **Delete protection**: `.vault` / `.idx` are locked while the vault is open, so a vault in use cannot be deleted by accident.
- **Space management**: additions reuse holes, deletion reclaims trailing space, and compaction packs the remaining data.
- **Wipe on close**: on lock, window close or exit, keys / index / temporary plaintext are wiped from memory and disk.
- **Light / dark theme**: persisted to `config.json` in the user-data directory.
- **Palette × mode**: three palettes — Steel, Rose and Celadon — each with free light / dark pairing, previewed live in Settings and persisted.
- **Chinese paths / file names**: full support for Chinese directories and Chinese file names.

## 🧰 Tech stack

| Layer | Technology |
|-------|------------|
| UI | Vue 3 (hand-built components, no UI library) |
| Desktop shell | Electron + vite-plugin-electron |
| Crypto engine | C++17 + OpenSSL (AES-256-GCM / PBKDF2-HMAC-SHA256 / HKDF) |

## 📁 Project layout

```
├─┬ electron
│ ├─┬ main                 Electron main process
│ │ ├── index.ts           Entry (windows / IPC / lifecycle)
│ │ ├── vault.ts           Vault backend process management and JSON-RPC client
│ │ ├── config.ts          Config read/write
│ │ ├── theme.ts           Light/dark theme
│ │ └── ...                Other main-process scripts
│ └─┬ preload
│   └── index.ts           Preload script (exposes window.ipcRenderer)
├─┬ src
│ ├─┬ components
│ │ ├── VaultHome.vue      Vault create / open page
│ │ ├── VaultBrowser.vue   Vault file browser page
│ │ └── SettingsDialog.vue Settings (theme)
│ ├─┬ scripts
│ │ ├── ipc/               IPC wrappers (vault / config ...)
│ │ └── theme.ts           Renderer theme switching
│ ├── App.vue              Root component
│ └── main.ts              Renderer entry
├─┬ cpp_backend            C++ crypto backend (see its README)
│ ├─┬ src/
│ │ ├── main.cpp           JSON-RPC entry (stdin/stdout)
│ │ ├── vault.cpp / vault.hpp
│ │ │                      Vault engine (crypto, compaction, password change, delete locks)
│ │ ├── crypto.cpp / crypto.hpp
│ │ │                      OpenSSL wrappers (AES-256-GCM / PBKDF2 / HKDF)
│ │ ├── json.hpp           Self-contained JSON parser
│ │ └── util.hpp           Utilities (hex / UTF-8 paths / constant-time compare)
│ ├── build.bat            Build script (Windows / MinGW-w64)
│ ├── build.sh             Build script (Linux / g++)
│ └── README.md            Backend file format / RPC protocol docs
├── electron-builder.json5 Packaging config
└── package.json
```

## 🧱 Requirements

- **Node.js** (22+ recommended; required by Electron 45)
- **pnpm** (package manager)
- **g++** + **OpenSSL (libcrypto)**: MinGW-w64 on Windows (static library), distro g++ + libssl-dev on Linux.

  ```sh
  # Windows (MSYS2)
  pacman -S mingw-w64-x86_64-gcc mingw-w64-x86_64-openssl

  # Debian / Ubuntu
  sudo apt install build-essential libssl-dev
  # Arch
  sudo pacman -S base-devel openssl
  # Fedora
  sudo dnf install gcc-c++ openssl-devel
  ```

  > OpenSSL is the only third-party library the backend uses; the JSON parser is self-contained (`cpp_backend/src/json.hpp`). See [cpp_backend/README.en.md](cpp_backend/README.en.md) for details.

## 🚀 Quick start

```sh
# 1. Clone
git clone https://github.com/bishop9910/Shinkuro.git
cd Shinkuro

# 2. Build the C++ crypto backend
#    Windows: produces cpp_backend/build/vault_backend.exe (static, no DLL dependencies)
pnpm build:backend
#    Linux: produces cpp_backend/build/vault_backend
bash cpp_backend/build.sh

# 3. Install dependencies
pnpm install

# 4. Run in development
pnpm dev
```

> `pnpm build:backend` only works on Windows (it calls `cpp_backend\build.bat`); on Linux use
> `bash cpp_backend/build.sh` (the binary has no `.exe` suffix). Both scripts switch to their own
> directory first, so they can be invoked from anywhere.

## 🖱️ Usage

1. **Create a vault**: click "Create Vault" on the home page → choose a location → set a password.
2. **Open a vault**: click "Open Vault" on the home page → choose a `.vault` file → enter the password.
3. **Add files**: after opening, click "Add Files" (multi-select is supported). The app automatically refuses to add the vault itself (`.vault` / `.vault.idx`).
4. **Search and organize** with `Ctrl+F` in the current folder or across the vault. Click a result path to open its parent. Press `Esc` to clear search, `Ctrl+Shift+N` to create a folder and `F2` to rename. Move items with `Ctrl+X` and `Ctrl+V` or drag them onto a folder.
5. **Open / extract files**: double-click a file name to open it with the system program, or click "Extract" to save it elsewhere.
6. **Change password**: click "Change Password", then enter the current and the new password.
7. **Switch palette**: open Settings → "面板" (Palette) and pick Steel, Rose or Celadon, then flip "明暗" (light / dark). The change applies instantly and is written to `config.json`.
8. **Lock**: click "Lock" or simply close the window; sensitive data is wiped immediately.

## 📦 Packaging

```sh
# Build the backend
pnpm build:backend          # Windows
# bash cpp_backend/build.sh # Linux

# Type-check + build the frontend + package with electron-builder
pnpm build
```

Artifacts land in `release/<version>/`, e.g. `Shinkuro-Windows-<version>-Setup.exe` (Windows)
or `Shinkuro-Linux-<version>.AppImage` (Linux).

> On Windows the backend is compiled with `-static`; `libstdc++` / `libgcc` / `winpthread` /
> `libcrypto` are all linked into the exe. On Linux it uses the system OpenSSL runtime.

## 🔐 Security design

- **Content encryption**: AES-256-GCM authenticated encryption (tamper-proof), a random nonce per file block.
- **Key derivation**: `PBKDF2-HMAC-SHA256(600000 iterations)` derives the master key, then `HKDF-SHA256` splits it into an index key and a content key.
- **Strong binding**: `.vault` and `.vault.idx` verify each other through a random `pair_token`; replacing either file makes verification fail.
- **Wipe on close**: on lock/exit, in-memory keys are zeroed with `OPENSSL_cleanse` and temporary plaintext files are overwritten and deleted.
- **Delete protection**: while a vault is open, the backend holds file handles that do not share delete access, preventing deletion of a vault in use.

The complete file format and RPC protocol are documented in [cpp_backend/README.en.md](cpp_backend/README.en.md).

## 📄 License

[MIT](LICENSE)
