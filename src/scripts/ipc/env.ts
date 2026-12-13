export interface EnvInfo {
  integrity: string
  lowIntegrity: boolean
}

/** 进程运行环境（完整性级别等），用于提示低权限沙箱下的保存/打开限制。 */
export async function GetEnv(): Promise<EnvInfo> {
  return window.ipcRenderer.invoke('get-env')
}
