# Quma gfx1103 + Qwen4 Vision + 含图 DFlash2：实测反馈与讨论

> 中文正文（附英文摘要以便上游/国际社区交流）。这是一个实测反馈与讨论帖，不是要求立即合并的 PR；希望作者和社区大神指点可行方向。

## 1. 背景

本机：AMD Radeon 780M（gfx1103，12 CU，32GB 统一内存，Windows）。
目标：Qwen4-35B-A3B 的凭证/发票/多页图片识别与视频理解，要求尽量保持 70 tok/s 级图片解码与 50 tok/s 级 5 页整份识别。

我们在 Zenon-Chen/Quma PR #11/#12（VQ4D-S10 + LM4_i8，gfx1103）与本地 Quma-Vision 补丁基础上，做了三处可回退的本地改动，并在 780M 上完成了完整 A/B 实测：

1. 将 PR#12 的 `k_quma_attn_prep_imrope_kv` 改为 M-RoPE 三元组 `pos3[N,3]` + `mrope_angle(pair)`，并修复 `d_pos`/`h_pos_pin` 分配必须乘 3；
2. 在 `quma_engine_dll.cu` 将 `use_draft` 的 `!request_has_image` 限制移除；
3. 在 `quma-server/src/server.rs` 中，含图请求仍保留 `QUMA_GEN_FLAG_FORCE_RESET`（避免不同图片占位 token 复用旧 KV），但移除 `QUMA_GEN_FLAG_NO_DRAFT`，让 DFlash2 在含图/视频场景也执行目标模型贪心校验。

## 2. 结果与数据（v2 `.quma` 11.34GB，32K/64K/128K）

| 场景 | 禁含图 DFlash2（原行为） | 放开含图 DFlash2（本地改动） | 输出一致性 |
|---|---:|---:|---|
| 单页发票（663 prompt / 78 gen） | 31.21 tok/s，7.93s | **71.46 tok/s，6.19s，accept 5.5 / 14 轮** | 9 字段逐字一致 |
| 5 页凭证整份（9263 prompt / 2216 gen） | 29.37 tok/s，180.52s，prefill 41.34s | **52.82 tok/s，145.60s，accept 4.91 / 451 轮** | 5 节逐字一致 |
| 视觉定位 bbox（3 例 0-1000） | AVG IoU 0.974 | AVG IoU 0.974，bbox 完全一致 | 一致 |
| 视频 3s 320×240 @2fps | 未测 | DFlash2 生效（94 轮，accept 1.27，33.63 tok/s） | 内容描述正确 |

服务由 `quma-server.exe` 动态加载 `quma_engine.dll`，ABI `0x00010000` 未破坏；`/health` 显示 `vision=true, has_draft=true, spec_mode=tree`。

## 3. 当前仍遇到的三个困难（希望一起探讨）

1. **长上下文复读/重复工具调用**：QwenLM/Qwen4#34（open）在 100k+ 上下文复读跨引擎/量化复现；我们日常 30K 图片审计未触发，但 128K 以上长任务风险仍在。当前止损方案是客户端周期/5-gram 循环守卫与尾部点名重复提醒，不改 logits/权重，正常输出逐字不变。是否有更稳妥的服务端 token 级检测或上游修复建议？
2. **Quma 本机上下文上限**：`QUMA_MAX_CTX_LEN=262144`（256K），Quma FP16 全量 KV 20 KiB/token，780M/UMA 32GB 下 256K 估 15.01 GiB、余量约 1.9 GiB；1M 窗口无法打开。上游是否有计划支持更省显存的 KV（如 NVFP4/FP8 indexer）或稀疏 KV 在 gfx1103 上的路径？
3. **xhigh 思考档在本原权重上对视觉抽取负收益**：64K/128K 下，单页发票 xhigh 4096 token 全用于 reasoning、正文 0（80.9s，仍走 DFlash2 accept 3.12/1270 轮）；5 页凭证 xhigh 12288 token 预算未完整输出。high 模式则正常（单页 32.7s，5 页 169.8s）。是否建议将 `reasoning_effort=xhigh` 与多模态抽取场景做专门提示/预算限制？

## 4. 我们希望讨论/贡献什么

- 可以把本地最小改动整理为针对 PR#12 的 diff/patch（含单页/5 页/bbox/视频 A/B 数据与回退方案），供上游评估是否合并或给更优雅的实现。
- 想请教：在含图请求下放开 DFlash2，除了 `FORCE_RESET` 之外，是否还需要对 DFlash2 草稿 KV 与 M-RoPE 位置做更严格的同步？目前单页/5 页/bbox/视频 A/B 输出逐字一致，但我们仍希望确认边界情况（多图混合位置跳变、动态分辨率、视频 pair 时间位置）。
- 对于 Qwen4 100k+ 复读与 Quma 256K 上限，欢迎一起探讨客户端止损 vs 服务端 token 守卫的可移植实现。

## English Summary

On AMD Radeon 780M (gfx1103, Windows, 32GB UMA), we built Quma PR#12 + local Qwen4 Vision/M-RoPE support and enabled DFlash2 for image/video requests (keeping FORCE_RESET, removing NO_DRAFT and `!request_has_image`). A/B tests show single-page invoice decode 31.21 → 71.46 tok/s and 5-page voucher 29.37 → 52.82 tok/s with byte-identical outputs (bbox IoU 0.974 unchanged). Open issues for discussion: Qwen4#34 long-context repetition (>100k), Quma's 256K `QUMA_MAX_CTX_LEN`/FP16 KV ceiling on 780M, and xhigh reasoning exhausting output budget on multimodal extraction. We can provide a minimal patch and benchmark data if useful.
