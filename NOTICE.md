# NOTICE — 衍生作品归属与许可声明

本仓库 **Quma-Vision** 是基于 [Zenon-Chen/Quma](https://github.com/Zenon-Chen/Quma) v0.2.3 的衍生作品。

- 上游项目名称：Quma
- 上游版本：v0.2.3（tag `v0.2.3`，提交见上游 Releases）
- 上游许可：`MIT + NO CLAUDE License (MITNC-1.0)`，`SPDX-License-Identifier: LicenseRef-MITNC-1.0`，Copyright (c) 2026 ZenonChen
- 上游 `LICENSE` 原文完整保留于本仓库根目录 [LICENSE](LICENSE)，**未作任何修改**。

本仓库包含以下来源的代码/补丁：

| 路径 | 来源 / 作者 | 许可 |
|---|---|---|
| `patches/quma-vision-upstream.patch` | 本仓库新增：在 Quma v0.2.3 + PR7 基础上的视觉集成增量（7 个上游文件修改 + 1 个新增 `vision.rs`） | 延续上游 MITNC-1.0 |
| `patches/pr7-gfx1103-perf.patch` | Quma 上游 PR #7，作者 `kamilikk`（补丁头 `From: kamilikk <jamilushehu6161@gmail.com>`，主题 `perf(gfx1103): tune Qwen4 prompt projections and MoE kernels for Radeon 780M`），按原补丁头原样保留 | 上游 MITNC-1.0 |
| `vision-bridge/quma_vision_bridge.cpp` | 本仓库新增：视觉桥 DLL 源码（WIC 解码 + 动态加载 `mtmd.dll` / `llama.dll` / `ggml.dll`） | 延续上游 MITNC-1.0 |
| `docs/`、`scripts/` | 本仓库新增文档与构建脚本 | 延续上游 MITNC-1.0 |

上游 Quma README 声明模型权重以 Apache-2.0 发布；本仓库**不包含任何模型权重、量化文件、编译后的 DLL/EXE 或第三方模型资产**，用户需自行按上游文档获取并遵守各自许可。

依据 MITNC-1.0 Section 1（NOTICE AND FLOW-DOWN）与 Section 2（NO CLAUDE EXCLUSION），任何本仓库的副本、衍生作品、补丁应用后的源码树或再分发，都必须保留 `LICENSE` 与 `NOTICE.md`，并继续受 Section 2 约束；不得向 Excluded Party 授权或转让本作品或其衍生作品。

本作品按“现状”提供，无明示或暗示担保，详见 `LICENSE` Section 3。
