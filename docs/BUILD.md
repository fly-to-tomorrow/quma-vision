# 构建说明（BUILD）

本仓库不附带任何模型权重或编译后的二进制。下面给出从 **Quma v0.2.3 官方源码** 构建出 Quma-Vision 的可复现步骤。

## 0. 前置条件

- Windows 11 x64，AMD RDNA 3 / 3.5 核显（`gfx1103` / `gfx1150` / `gfx1151` / `gfx1152`），WDDM 可用合并显存 ≥ 11 GiB；
- 物理内存 ≥ 16 GiB（推荐 32 GiB）；
- 编译工具链：Windows 10/11 SDK、MSVC STL（或 Visual Studio Build Tools）、带 HIP/clang++ 的 Windows 版 ROCm；
- Rust stable（`cargo`）；
- 运行期依赖（不入库）：
  - Quma 官方权重包 `.quma` + `Qwen4-35B-A3B-engram-IQ4_NL.gguf_file`（PLE）+ `dflash-Qwen4-35B-A3B-Q8_0.gguf` + `tiktoken.model`；
  - Qwen4 视觉编码器 `mmproj-BF16.gguf`；
  - `llama-b13526`（或其他兼容 mtmd ABI 的 llama.cpp Windows 构建）中的 `mtmd.dll`、`llama.dll`、`ggml.dll`、Vulkan 后端 `ggml-vulkan.dll`；
  - 一个 Qwen4 vocab-only GGUF（例如 `Qwen4-35B-A3B-UD-IQ2_XXS-00001-of-00002.gguf`，供 `mtmd_tokenize` 加载词表）。

## 1. 获取上游源码

下载 Quma v0.2.3 源码并解压，例如 `D:\Quma-0.2.3`（上游仓库：<https://github.com/Zenon-Chen/Quma>；许可 LICENSE 为 MITNC-1.0）。

## 2. 应用补丁

在 `D:\Quma-0.2.3` 内按以下顺序执行（先 PR #7 性能补丁，再本仓库视觉补丁）：

```powershell
cd D:\Quma-0.2.3
git apply --ignore-whitespace <本仓库>\patches\pr7-gfx1103-perf.patch
git apply --ignore-whitespace <本仓库>\patches\quma-vision-upstream.patch
```

> 若从 zip 解压（无 `.git`），可用 `patch -p1` 或 `git apply` 在初始化 `git init` 后应用。补丁基于 tag `v0.2.3`，按上述顺序应用后可完整还原本机验证通过的源码树。

## 3. 放置新增源文件

```powershell
New-Item -ItemType Directory -Force D:\Quma-0.2.3\patch_vision | Out-Null
Copy-Item <本仓库>\vision-bridge\quma_vision_bridge.cpp D:\Quma-0.2.3\patch_vision\
```

`shell/crates/quma-server/src/vision.rs` 已由 `quma-vision-upstream.patch` 中的新增文件部分创建。

## 4. 编译引擎与视觉桥

### 4.1 引擎（`quma_engine.dll`）

按上游 `build.bat` 执行（设置 `ROCM_PATH` 指向 ROCm 安装目录）：

```powershell
$env:ROCM_PATH = 'D:\path\to\rocm'
cd D:\Quma-0.2.3
.\build.bat
```

或仅编译当前机器的 `gfx1103`：

```powershell
$clang = "$env:ROCM_PATH\lib\llvm\bin\clang++.exe"
& $clang -x hip -O3 -std=c++17 --offload-arch=gfx1103 `
  --rocm-path="$env:ROCM_PATH" `
  --rocm-device-lib-path="$env:ROCM_PATH\lib\llvm\amdgcn\bitcode" `
  -I "$env:ROCM_PATH\include" -L "$env:ROCM_PATH\lib" -lamdhip64 `
  -shared -o engine\quma_engine.dll engine\quma_engine_dll.cu
```

### 4.2 视觉桥（`quma_vision_bridge.dll`）

使用 clang++（lld-link）+ Windows SDK + MSVC STL，无需 ROCm 设备代码：

```powershell
$clang  = 'D:\AI\environment\rocm-7.14-runtime\_rocm_sdk_devel\lib\llvm\bin\clang++.exe'  # 改为你的 clang++
$msvc   = 'D:\AI\environment\msvc-stl'                                                     # 改为你的 MSVC STL 头文件/库目录
$kit    = 'C:\Program Files (x86)\Windows Kits\10\Include\10.0.26100.0'
$kitlib = 'C:\Program Files (x86)\Windows Kits\10\Lib\10.0.26100.0'
$env:INCLUDE = "$msvc\include;$kit\ucrt;$kit\um;$kit\shared"
$env:LIB     = "$msvc\lib\x64;$kitlib\ucrt\x64;$kitlib\um\x64"
& $clang -O2 -std=c++17 --target=x86_64-pc-windows-msvc -fuse-ld=lld -shared `
  -o engine\quma_vision_bridge.dll patch_vision\quma_vision_bridge.cpp `
  -lole32 -lwindowscodecs
```

## 5. 编译 Rust 服务壳层

```powershell
cd D:\Quma-0.2.3\shell
cargo build --release -p quma-server
```

将产物 `target\release\quma-server.exe` 与 `quma.exe` 放到 Quma 根目录（或按上游 `README.md` 构建全部 workspace）。

## 6. 启动与自检

按上游 `README.md` 安装/准备权重，然后启动（示例，32K 上下文 + DFlash2）：

```powershell
cd D:\Quma-0.2.3
.\quma.exe serve `
  --manifest bundles\manifests\qwen4-35b-a3b-gfx11.json `
  --preset bundles\presets\qwen4-35b-a3b-gfx11.json `
  --engine engine\quma_engine.dll `
  --weights-root D:\QumaData `
  --tokenizer D:\QumaData\tiktoken.model `
  --ctx 32768 --default-thinking off --port 8080
```

启动日志应出现 `VisionBridge 已加载` 与 `Vision: enabled (Quma-Vision)`；`GET http://127.0.0.1:8080/health` 返回 `"vision": true`。

可选视觉参数（默认自动探测）：
`--vision-bridge <path>`、`--vision-llama-dir <dir>`、`--vision-mmproj <path>`、`--vision-vocab <path>`、`--no-vision`。

## 7. 请求示例

```python
import base64, requests

img = r"D:\path\to\invoice.png"
uri = "data:image/png;base64," + base64.b64encode(open(img, "rb").read()).decode("ascii")
body = {
    "model": "qwen4-35b-a3b",
    "temperature": 0,
    "max_tokens": 256,
    "messages": [{
        "role": "user",
        "content": [
            {"type": "image_url", "image_url": {"url": uri}},
            {"type": "text", "text": "请读出图中发票号码和价税合计。"},
        ],
    }],
}
r = requests.post("http://127.0.0.1:8080/v1/chat/completions", json=body, timeout=300)
print(r.json()["choices"][0]["message"]["content"])
```
