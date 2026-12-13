/**
 * 扩展名 → 文件类型（静态映射）。
 *
 * 只做展示用途：类型标签用于在文件列表里给出类别提示，不参与加密、
 * 索引或任何存储格式。未知扩展名一律归为「未知文件」。
 */

export type FileTone = 'brass' | 'ok' | 'ink' | 'stamp'

export interface FileType {
  label: string
  tag: string
  tone: FileTone
}

const UNKNOWN: FileType = { label: '未知文件', tag: 'UNK', tone: 'ink' }

const table: Record<string, FileType> = {}

function define(exts: string, label: string, tag: string, tone: FileTone): void {
  const type = { label, tag, tone }
  for (const ext of exts.split(' ')) table[ext] = type
}

// 文档
define('pdf', 'PDF 文档', 'PDF', 'stamp')
define('doc docx rtf odt', '文字文档', 'DOC', 'ok')

// 表格
define('xls xlsx xlsm csv ods', '表格', 'XLS', 'ok')

// 演示
define('ppt pptx odp', '演示文稿', 'PPT', 'ok')

// 图片
define('jpg jpeg png gif webp bmp avif heic svg tif tiff', '图片', 'IMG', 'brass')

// 音视频
define('mp4 mov mkv avi webm flv wmv m4v', '视频', 'VID', 'brass')
define('mp3 wav flac m4a aac ogg opus wma', '音频', 'AUD', 'brass')

// 压缩包
define('zip 7z rar tar gz bz2 xz tgz', '压缩包', 'ZIP', 'ink')

// 代码与纯文本
define(
  'js mjs cjs ts mts cts jsx tsx vue json html htm css scss less py cpp cc c h hpp cs java kt rs go php rb sql sh ps1 bat cmd lua swift dart',
  '代码文件',
  'CODE',
  'ink',
)
define('txt md markdown log ini yml yaml toml xml conf cfg env', '文本', 'TXT', 'ink')

// 可执行与安装包
define('exe msi msix dmg appimage deb rpm apk', '可执行文件', 'EXE', 'stamp')

// 字体
define('ttf otf woff woff2', '字体', 'FONT', 'ink')

// 数据库与镜像
define('db sqlite sqlite3 mdb accdb iso img vhd vhdx', '数据库/镜像', 'DB', 'ink')

export function fileTypeOf(name: string): FileType {
  const dot = name.lastIndexOf('.')
  if (dot <= 0 || dot === name.length - 1) return UNKNOWN
  const ext = name.slice(dot + 1).toLowerCase()
  return table[ext] ?? UNKNOWN
}
