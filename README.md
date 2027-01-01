# Quma-Vision（开源补丁版，已补齐官方交织 M-RoPE）

> 面向 AMD RDNA 3 / 3.5 核显（780M / 890M 等）的 Qwen4-35B-A3B 本地推理服务：在 [Quma v0.2.3](https://github.com/Zenon-Chen/Quma) 基础上，补齐 Qwen4 多模态视觉输入（OpenAI `image_url`）与官方配置的交织 M-RoPE（T/H/W 三维位置编码），并保持原有的 DFlash2 树投机解码、OpenAI 兼容 HTTP/SSE 与工具调用能力。

## 可以开源吗？可以，但必须遵守上游许可

本仓库是 **Quma v0.2.3 的衍生作品**，完整继承上游 [MIT + NO CLAUDE License (MITNC-1.0)](LICENSE)（Copyright (c) 2026 ZenonChen）。该许可允许使用、修改、分发、商业使用，只要：

1. 保留 `LICENSE` 与版权声明、MITNC Section 2（NO CLAUDE EXCLUSION）并在分发物/衍生作品中沿用；
2. 不向 Excluded Party（Anthropic / Claude 相关）授权或转让；
3. 自担风险，无担保。

**不要删除或改写上游 `LICENSE`**。本仓库自己新增的视觉桥与集成代码也按同一 MITNC-1.0 发布（在文件头标注 `SPDX-License-Identifier: LicenseRef-MITNC-1.0`）。

## 仓库结构（推荐：补丁 + 源码，不打包权重/二进制）

```
quma-vision/
├── LICENSE                         # 上游 MITNC-1.0 原文，勿改
├── NOTICE.md                       # 衍生作品归属说明
├── README.md                       # 本文件
├── patches/
│   ├── quma-vision-upstream.patch   # 基于 Quma v0.2.3 + PR7 的视觉 + M-RoPE 集成补丁
│   └── pr7-gfx1103-perf.patch       # 上游 PR #7 的 780M 性能补丁（来源见下）
├── vision-bridge/
│   └── quma_vision_bridge.cpp       # 新增：视觉桥 DLL 源码（WIC + mtmd/llama.dll）
├── docs/
│   ├── BUILD.md                    # 构建步骤（补丁如何应用、视觉桥如何编译）
│   └── VERIFIED.md                 # 实测结果、限制与依赖清单
└── scripts/
    └── apply-quma-vision.ps1       # 一键把补丁应用到 Quma v0.2.3 源码并编译
```

> 权重（`.quma`、PLE、DFlash2 GGUF、mmproj）、编译产物（`.exe` / `.dll`）、`data/` 与 `target/` **不要提交到 Git**：体积大、部分受各自模型许可约束，且可由用户自行下载。

## 与上游 Quma v0.2.3 的差异

- **引擎 C ABI 扩展**（`engine/quma_engine_dll.cu`、`engine/quma_capi.h`）：新增 `quma_vision_set_embeddings` 与 `vision_active` 仅在 prefill 消费视觉行，前缀复用时跳过已消费的 `<|image_pad|>`，避免 DFlash2 误用视觉向量。
- **M-RoPE（官方交织 3D 位置编码）**：按官方 `rope_parameters.mrope_section=[11,11,10]`、`mrope_interleaved=true`，在 64 维 RoPE 中按 T/H/W 交织；文本段 `(p,p,p)`，视觉段 `(start+t,start+h,start+w)`，后续文本从视觉段最大值 +1 继续。视觉桥输出真实 `(nx,ny)` 网格，服务端生成逐行 `(T,H,W)` 坐标；CLI 的 `d_pos` 同步为 `[N,3]`。
- **Rust 服务集成**（`shell/crates/quma-server/src/{vision.rs,dll.rs,tokenizer.rs,worker.rs,server.rs,main.rs}`、`quma-core/src/capi.rs`）：
  - `image_url` 支持 base64 data URI、本地路径、`file://` / `file:///C:/...`（Windows 路径规范化）；不支持远程 `http(s)` URL；
  - `/health` 返回 `"vision": true`；
  - 含图请求强制 `QUMA_GEN_FLAG_FORCE_RESET`（不同图片占位 token 相同，防止误用旧 KV）；
  - 启动参数 `--vision-bridge/--vision-llama-dir/--vision-mmproj/--vision-vocab/--no-vision` 及自动探测。
- **视觉桥**（`vision-bridge/quma_vision_bridge.cpp`）：动态加载 `llama-b13526` 的 `mtmd.dll` / `llama.dll` / `ggml.dll` 与 `mmproj-BF16.gguf` + Qwen4 vocab-only GGUF，用 Windows WIC 解码图片并输出 `n_rows × 2048 float` 嵌入。
- **780M 性能补丁**（`patches/pr7-gfx1103-perf.patch`）：来自 Quma 上游 PR #7（`kamilikk`，`perf(gfx1103): tune Qwen4 prompt projections and MoE kernels for Radeon 780M`），按原补丁头保留作者与归属。

## 关于对比范围（重要说明）

**本项目没有测试官方原版 Qwen4-35B-A3B 的长任务/全量 benchmark，也没有用官方 BF16/FP8 原版权重做同题对照。** 原因很直接：本机是 AMD Radeon 780M 核显（gfx1103，12 CU，UMA 共享内存，27.77 GiB 物理内存 / 可用合并显存约 17.80 GiB），而官方 BF16 权重约 70 GB，FP8 也远超这台核显机器能放下的显存与内存；在 780M 上加载原版去跑 Work360、APEX-Agents、TerminalBench 4.1 这类长链路 agentic 任务几乎不可行，耗时和成本都无法接受。

所以本文所有数据都是**在 780M 上用 Quma 混合量化 + DFlash2 + 32K 上下文，自己做的最小验证**：单图 OCR、短题真值、视觉定位冒烟、工具调用闭环、DFlash2 同题开关速度对比、1D 与 M-RoPE 同题对照。它只能说明「这条本地链路能不能跑、跑到什么程度」，**不能等同于官方原版长任务评测，也不与官方公开分数做直接高低对比**；官方模型卡里的 `score.png` 在这里只作为任务名称来源引用。

作者水平有限，这只是核显环境下的个人折腾与记录，结论保守、不夸大。**非常欢迎各位大神交流讨论、批评指正，一起完善视觉定位、视频输入与更完整的评测。**

## 实测结果摘要

- 真值发票单图 OCR：9 个字段全对；1D 67.59 tok/s（9.51s），M-RoPE **79.16 tok/s（7.34s）**。
- 视觉定位冒烟（红/蓝方块相对位置）：1D 输出 120 tok 英文分析并截断；M-RoPE 5 tok 直接答「红色在蓝色的左上」。
- 1D 与 M-RoPE 启动显存/内存几乎一致：`estimated_vram_gib=10.63`，空闲 `vram_free_bytes=1254993920`（约 1.17 GiB），`quma-server` 私有提交约 12.68 GiB。
- 工具调用 `read_file` 两轮闭环：正确生成 `tool_calls` 并依据 `role=tool` 结果作答。
- DFlash2 同题开关对比：纯文本未变慢（中文开放 33.8 vs 30.6 tok/s，代码 53.7 vs 31.1 tok/s，数学 74.9 vs 29.2 tok/s）。
- 经典短题 10 题 9 题核心正确（压缩单行递归代码题输出错误，详情见 `docs/VERIFIED.md`）。
- 上下文 32768，GPU AMD Radeon 780M（gfx1103，12 CU），`/health` `vision=true`、`has_draft=true`、`spec_mode=tree`、`estimated_vram_gib=10.63`，推理后剩余显存约 1.13 GiB。

## 已知限制

- 视觉已补齐官方配置的**交织 M-RoPE（T/H/W 三维位置编码）**，单图/双图/视觉定位冒烟与 OCR 已验证；视频/音频、远程 URL 与复杂 grounding 精度仍未完整验证。
- 不支持远程 `http(s)` 图片 URL、视频与音频输入。
- DFlash2 下 `greedy_locked=true`（temperature 强制 0；需随机采样请 `--allow-sampling` 或 `--no-draft`）。
- 含图请求不复用前缀缓存；纯文本多轮前缀复用正常。
- 需 Windows 11、AMD RDNA 3 / 3.5 核显、可用合并显存 ≥ 11 GiB、ROCm 编译工具链（仅源码构建时）。

## 快速复现

详见 `docs/BUILD.md`。简述：

1. 下载 Quma v0.2.3 源码（上游 tag，含 MITNC-1.0 许可）；
2. 依次应用 `patches/pr7-gfx1103-perf.patch` 与 `patches/quma-vision-upstream.patch`；
3. 把 `vision-bridge/quma_vision_bridge.cpp` 放入 `<Quma>/patch_vision/` 并编译 `quma_vision_bridge.dll`；
4. 按上游 `README.md` 编译 `engine/quma_engine.dll` 与 `quma-server.exe`；
5. 准备官方 Qwen4 权重（`.quma` + PLE + DFlash2 + tiktoken）、`mmproj-BF16.gguf` 与 vocab-only GGUF，启动 `quma.exe serve`；`--ctx 32768` 时自动加载视觉桥。

## 致谢与许可

- **特别感谢 Qwen4 与 Quma 原作者与维护者**：[Qwen Team / Qwen4-35B-A3B](https://www.modelscope.cn/models/Qwen/Qwen4-35B-A3B) 提供开放权重与官方多模态架构设计；[Zenon-Chen/Quma](https://github.com/Zenon-Chen/Quma)（MITNC-1.0；权重 Apache-2.0）把 Qwen4 在 AMD 核显上做到开箱即用，本仓库只是站在他们肩上的一点补丁与验证。
- 同时感谢 Quma 上游 PR #7 作者 `kamilikk` 对 Radeon 780M prompt projection / MoE kernel 的优化。
- 视觉编码依赖 [ggml-org/llama.cpp](https://github.com/ggml-org/llama.cpp) 的 `mtmd` 后端与 [Unsloth/Qwen4-35B-A3B-GGUF](https://huggingface.co/unsloth/Qwen4-35B-A3B-GGUF) 的 mmproj / engram 资产。
- 本仓库新增代码沿用上游 MITNC-1.0，见 [LICENSE](LICENSE) 与 [NOTICE.md](NOTICE.md)。

## 给核显/低显存环境的一点思路

如果本地显存/内存不足以直接跑官方 BF16/FP8 全尺寸模型，可以先按照 Quma 这类**文本推理引擎 + 官方量化/内核优化**的方式，把纯文本能力稳定跑起来；在文本主干已经能跑、且预留了 token embedding 注入与位置编码扩展的基础上，再按本仓库思路**补充挂载视觉投影器（mmproj）与视觉 token 模板**，逐步补齐多模态能力。

这不是说任意纯文本模型都能无训练地变成原生 VLM：真正效果仍依赖模型是否原生支持图像、是否有匹配的视觉投影器与词表/模板；但在资源有限的核显机器上，这是一条务实的工程路径：先保证文本可用，再渐进式加视觉，而不是一开始就硬上放不下的原版大模型。

## 2027-01-02 更新：Quma-v2（PR#12 + VQ4D-S10 + LM4_i8）含图 DFlash2 实测补丁

> 本仓库主分支仍保留 Quma v0.2.3 + PR7 视觉/M-RoPE 的历史基线；本次新增的是 **Quma-v2 分支材料**（v2 权重 `moe_mode=2`，PR#12 head `3de1385cd0`），不包含任何模型权重、DLL/EXE 或二进制资产。Quma-v1 权重已从本机删除，因此本次只发布 v2 版本。

- 增量目录：`patches/v2-pr12-vision-dflash2/`
- 讨论文案：`docs/V2-PR12-DISCUSSION.md`（含长上下文复读、Quma 256K 上限与 xhigh 视觉抽取问题）
- 视觉桥源码：`vision-bridge/quma_vision_bridge.cpp`（已同步到当前含视频 pair 版本）
- 基线：`Zenon-Chen/Quma` PR#12 head `3de1385cd0a94054956562b5193acf2dfb809e29`，在此之上叠加 M-RoPE 补丁与含图 DFlash2 解锁
- A/B 实测（780M，64K）：
  - 单页发票（663 prompt / 78 gen）：禁含图 DFlash2 31.21 tok/s → 解锁 71.46 tok/s，字段逐字一致
  - 5 页凭证整份（9263 prompt / 2216 gen）：禁含图 DFlash2 29.37 tok/s → 解锁 52.82 tok/s，5 节逐字一致
  - bbox 0-1000 归一化 AVG_NORM_IOU 0.974 不变；视频 3s 2fps DFlash2 生效（94 轮）
- 当前困难（希望大神指点/一起探讨）：Qwen4#34 100k+ 复读/重复工具调用、Quma `QUMA_MAX_CTX_LEN=262144` 与 780M FP16 KV 上限、`reasoning_effort=xhigh` 在多模态抽取下容易耗尽输出预算。

详情见 `docs/V2-PR12-DISCUSSION.md` 与 `patches/v2-pr12-vision-dflash2/ISSUE_DRAFT.md`。
