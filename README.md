# Shinkuro 保险柜

[简体中文](README.md) | [English](README.en.md)

一个本地加密保险柜：文件以 **AES-256-GCM** 加密存储，界面负责交互，底层加解密、压缩与密钥管理全部由 **C++17** 完成，主打效率与安全。

> 每个保险柜 = 一个 `.vault` 加密容器 + 一个 `.vault.idx` 加密索引，两者强绑定，缺一不可。

**升级提示**　首次成功打开 V1 或 V2 保险柜时，后端会自动将索引升级到 V3。旧版应用无法读取 V3，请在升级前成对备份两个文件。[目录 RPC](cpp_backend/README.md#目录接口) 与 Electron 接口已支持目录管理、递归导入导出和搜索。界面支持多级文件夹、面包屑导航和批量操作。

## ✨ 特性

- **创建 / 打开保险柜**：`.vault`（加密容器）与 `.vault.idx`（加密索引）成对生成、强绑定。
- **浏览文件**：左侧目录树按需展开。双击文件夹进入，点击面包屑跳转，按 `Alt+↑` 返回上一级。点击名称、大小或修改时间排序，文件夹优先。
- **搜索文件**：列表顶部按文件名即时过滤（不区分大小写，`Ctrl+F` 聚焦、`Esc` 清空），匹配字符在文件名中高亮。
- **类型标识**：按扩展名给常见类型打上 `PDF` / `IMG` / `XLS` / `ZIP` 等小铭牌，未收录的扩展名统一标为 `UNK`（未知文件）。
- **拖拽存入**：把文件直接拖进窗口即可加密存入，支持一次拖多个。
- **批量操作**：使用复选框或 Shift 连选，右键查看属性或移动、提取、删除。提取文件夹会保留层级和空目录，批量提取遇到同名目标时停止，不覆盖。删除文件夹会同时删除全部后代。
- **闲置自动锁定**：在设置里选择闲置多久后自动锁定（默认 20 分钟，可关闭），到点清空内存密钥并要求重新输入密码。
- **双击打开**：双击任意文件，后台解密到系统临时目录后用系统默认程序打开（临时目录优先 `<userData>/vault-temp`，并授予「所有应用程序包」读取权限，照片、媒体播放器等打包应用才能打开）。
- **提取文件**：把任意文件解密导出到你指定的位置（另存为）。
- **修改密码**：逐块重新加密，改密后旧密码立即失效，无需重新导入文件。
- **防误删**：保险柜打开期间锁定 `.vault` / `.idx`，用户删不掉正在使用的保险柜。
- **空间管理**：添加时优先复用空洞，删除时回收尾部空间，整理时紧排剩余数据。
- **关闭即清除**：锁定、关窗或退出时，密钥 / 索引 / 临时明文全部在内存与磁盘上被清除。
- **亮暗主题**：外观主题持久化到用户数据目录下的 `config.json`。
- **配色面板 × 明暗**：钢灰、玫瑰、青瓷三套配色，每套都能自由搭配浅色 / 深色，设置页实时预览并持久化。
- **中文路径 / 文件名**：完整支持中文目录与中文文件名。

## 🧰 技术栈

| 层 | 技术 |
|----|------|
| 界面 | Vue 3（自绘组件，无 UI 组件库） |
| 桌面壳 | Electron + vite-plugin-electron |
| 加密引擎 | C++17 + OpenSSL（AES-256-GCM / PBKDF2-HMAC-SHA256 / HKDF） |

## 📁 目录结构

```
├─┬ electron
│ ├─┬ main                 Electron 主进程
│ │ ├── index.ts           入口（窗口 / IPC / 生命周期）
│ │ ├── vault.ts           保险柜后端进程管理与 JSON-RPC 客户端
│ │ ├── config.ts          配置读写
│ │ ├── theme.ts           亮暗主题
│ │ └── ...                其余主进程脚本
│ └─┬ preload
│   └── index.ts           预加载脚本（暴露 window.ipcRenderer）
├─┬ src
│ ├─┬ components
│ │ ├── VaultHome.vue      保险柜创建 / 打开页
│ │ ├── VaultBrowser.vue   保险柜文件浏览页
│ │ └── SettingsDialog.vue 设置（主题）
│ ├─┬ scripts
│ │ ├── ipc/               IPC 封装（vault / config ...）
│ │ └── theme.ts           渲染层主题切换
│ ├── App.vue              根组件
│ └── main.ts              渲染进程入口
├─┬ cpp_backend            C++ 加密后端（详见其 README）
│ ├─┬ src/
│ │ ├── main.cpp           JSON-RPC 入口（stdin/stdout）
│ │ ├── vault.cpp / vault.hpp
│ │ │                      保险柜引擎（加解密、压缩、改密、删除锁）
│ │ ├── crypto.cpp / crypto.hpp
│ │ │                      OpenSSL 封装（AES-256-GCM / PBKDF2 / HKDF）
│ │ ├── json.hpp           自研 JSON 解析器
│ │ └── util.hpp           工具（hex / UTF-8 路径 / 常量时间比较）
│ ├── build.bat            编译脚本（Windows / MinGW-w64）
│ ├── build.sh             编译脚本（Linux / g++）
│ └── README.md            后端文件格式 / RPC 协议文档
├── electron-builder.json5  打包配置
└── package.json
```

## 🧱 环境要求

- **Node.js**（推荐 22+，Electron 45 要求）
- **pnpm**（包管理器）
- **g++** + **OpenSSL（libcrypto）**：Windows 用 MinGW-w64（需静态库），Linux 用发行版 g++ + libssl-dev。

  ```sh
  # Windows（MSYS2）
  pacman -S mingw-w64-x86_64-gcc mingw-w64-x86_64-openssl

  # Debian / Ubuntu
  sudo apt install build-essential libssl-dev
  # Arch
  sudo pacman -S base-devel openssl
  # Fedora
  sudo dnf install gcc-c++ openssl-devel
  ```

  > 后端只用 OpenSSL 一个第三方库，JSON 解析器已自研内置（`cpp_backend/src/json.hpp`）。更多细节见 [cpp_backend/README.md](cpp_backend/README.md)。

## 🚀 快速开始

```sh
# 1. 克隆
git clone https://github.com/bishop9910/Shinkuro.git
cd Shinkuro

# 2. 编译 C++ 加密后端
#    Windows：产出 cpp_backend/build/vault_backend.exe（-static，无 DLL 依赖）
pnpm build:backend
#    Linux：产出 cpp_backend/build/vault_backend
bash cpp_backend/build.sh

# 3. 安装依赖
pnpm install

# 4. 开发运行
pnpm dev
```

> `pnpm build:backend` 只在 Windows 可用（内部调用 `cpp_backend\build.bat`）；Linux 用
> `bash cpp_backend/build.sh`（产物无 `.exe` 后缀）。两个脚本都会自动切到自身目录，可从任意位置调用。

## 🖱️ 使用说明

1. **创建保险柜**：首页点「创建保险柜」→ 选择保存位置 → 设置密码。
2. **打开保险柜**：首页点「打开保险柜」→ 选择 `.vault` 文件 → 输入密码。
3. **添加文件**：打开后点「添加文件」，可多选。程序会自动拦截把保险柜自身（`.vault` / `.vault.idx`）添加进去。
4. **搜索与整理**：按 `Ctrl+F` 搜索当前目录或整个柜子，点击全柜结果下方的路径可进入所在目录。按 `Esc` 清空搜索。用 `Ctrl+Shift+N` 新建文件夹，`F2` 重命名，`Ctrl+X` 和 `Ctrl+V` 跨目录移动。也可以直接拖到目标文件夹。
5. **打开 / 提取文件**：双击文件名用系统程序打开；或点「提取」另存到指定位置。
6. **修改密码**：点「修改密码」，输入当前密码和新密码。
7. **换配色**：点「设置」→「面板」选钢灰 / 玫瑰 / 青瓷，再用「明暗」切换浅色 / 深色，改动立即生效并写入 `config.json`。
8. **锁定**：点「锁定」或直接关窗，敏感信息即刻清除。

## 📦 打包发布

```sh
# 编译后端
pnpm build:backend          # Windows
# bash cpp_backend/build.sh # Linux

# 类型检查 + 构建前端 + electron-builder 打包
pnpm build
```

产物位于 `release/<version>/`，例如 `Shinkuro-Windows-<version>-Setup.exe`。

> 后端用 `-static` 静态编译，`libstdc++` / `libgcc` / `winpthread` / `libcrypto` 全部打进 exe。

## 🔐 安全设计

- **内容加密**：AES-256-GCM 认证加密（防篡改），每个文件块独立随机 nonce。
- **密钥派生**：`PBKDF2-HMAC-SHA256(600000 轮)` 派生主密钥，再经 `HKDF-SHA256` 分离出「索引密钥」与「内容密钥」。
- **强绑定**：`.vault` 与 `.vault.idx` 通过随机 `pair_token` 互相校验，替换任一文件都会导致校验失败。
- **关闭即清除**：锁定/退出时用 `OPENSSL_cleanse` 清零内存密钥，并覆写删除临时明文文件。
- **防误删**：打开期间持有文件句柄且不共享删除权限，防止删除正在使用的保险柜文件。

完整的文件格式与 RPC 协议见 [cpp_backend/README.md](cpp_backend/README.md)。

## 📄 License

[MIT](LICENSE)
