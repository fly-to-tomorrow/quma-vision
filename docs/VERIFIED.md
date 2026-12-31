# 实测与边界说明（VERIFIED）

所有数据来自本机 **AMD Radeon 780M Graphics（gfx1103，12 CU）**、Windows 11、32 GiB 内存（可用合并显存 17.80 GiB / UMA 3.91 GiB）、`--ctx 32768`、`--default-thinking off`、`greedy temperature=0`、DFlash2 + Quma-Vision 同时启用。

## 1. 服务状态

`/health`：`vision=true`、`has_draft=true`、`spec_mode=tree`、`greedy_locked=true`、`estimated_vram_gib=10.63`、`vram_total_bytes=15478325248 (14.42 GiB)`，启动空闲 `vram_free_bytes=1254993920`（约 1.17 GiB），推理后剩余约 `1.13 GiB`；`quma-server` 私有提交约 12.68~12.76 GiB。

运行期视觉依赖：`mmproj-BF16.gguf`（860.98 MiB，Vulkan0 compute buffer 275.48 MiB）、Qwen4 vocab-only GGUF（仅取词表）、`llama-b13526-rocm` 后端 DLL。

## 2. 多模态端到端（M-RoPE 版）

| 场景 | 结果 |
|---|---|
| 真值发票单图 OCR（base64 data URI） | prompt 634 / 86 tok，prefill 3349 ms，decode 1240 ms，**68.5~79.2 tok/s**（两次同题），mean_accept 5.31，端到端 7.3~7.8 s；9 个字段全对 |
| 双图（相同发票×2） | prompt 1221，正确回答两张相同、发票号码 87654321、价税合计 9040.00 |
| 红/蓝方块相对位置冒烟 | 5 tok 直接回答「红色在蓝色的左上」；1D 版 120 tok 英文分析截断未直接作答 |
| 流式 SSE（UTF-8 原始字节解析） | `[DONE]` 正常，内容一致 |
| `file:///C:/...` 与 `file://C:/...` | Windows 路径规范化后均成功 |
| 错误输入（空 url、http(s) url、非法 base64、非图片字节、`video_url`） | 均返回 HTTP 400 + 明确错误码 |
| 纯文本与多轮前缀复用 | 正常（含图请求强制 reset；纯文本前缀复用正常） |

## 3. 经典短题（DFlash2 开）

| 题目 | 输出 | 判定 |
|---|---|---|
| 球拍与球 $1.10 / 差 $1.00 | 0.05 | 对 |
| 5 台机器 5 分钟 5 个零件 → 100 台 100 个 | 5 | 对 |
| 笔记本 3 本 $12 → 5 本 | 20 | 对 |
| 经典力学无外力矩守恒量 | (B) 角动量 | 对 |
| 有序数组二分最坏复杂度 | (B) O(log n) | 对 |
| 《红楼梦》前八十回 / 后四十回 | 曹雪芹 / 高鹗（先写错别字后自纠） | 基本对 |
| 句子抽 JSON（name/date/amount） | `{"name":"张三","date":"2026年12月31日","amount":9040}` | 对 |
| Python 列表别名 `b=a; b.append(4); print(a)` | `[1, 2, 3, 4]` | 对 |
| 自然语言 f(6) 斐波那契 | 8 | 对 |
| 压缩单行递归 `f(n)` | 3（应为 8） | **错** |

纯文本短题 10 道 9 道核心正确；工具调用 `read_file` 两轮闭环通过。

## 4. DFlash2 开/关同题速度对比（请求级 `no_draft`，各重复 2 次，输出逐字一致）

| 题目 | DFlash2 开 | DFlash2 关 | 加速 | 开启时 mean_accept |
|---|---:|---:|---:|---:|
| 增值税专票 vs 普票说明（中文开放） | 33.8 tok/s | 30.6 tok/s | 1.10× | 1.92 |
| 写 Python 快排（代码） | 53.7 tok/s | 31.1 tok/s | 1.73× | 3.65 |
| 分段平均速度应用题 | 74.9 tok/s | 29.2 tok/s | 2.56× | 5.21 |

结论：DFlash2 不会让纯文本变慢；接受率高的结构化/数学/代码/OCR 明显加速。

## 4b. 1D 与官方交织 M-RoPE 同题对照

| 题目 | 1D | M-RoPE | 判定 |
|---|---|---|---|
| 发票单图 OCR（9 真值字段） | 9/9，9.51s，67.59 tok/s，202 tok | **9/9，7.34s，79.16 tok/s，86 tok** | M-RoPE 更快更简洁 |
| 双图（相同发票×2） | 对，12.83s，53.10 tok/s | 对，12.67s，58.74 tok/s | M-RoPE 略快 |
| 红/蓝方块相对位置 | 120 tok 英文分析截断，未直接作答 | **5 tok 直接答「红色在蓝色的左上」** | M-RoPE 明显更好 |
| 增值税发票纯文本 | 1.71s，25.03 tok/s | 1.71s，24.99 tok/s | 完全一致 |
| 工具调用 turn1 / turn2 | 1.85s / 4.22s | 1.84s / 4.22s | 完全一致 |
| 启动显存/内存 | `vram_free=1254993920` B（1.17 GiB），`quma-server` Private 12684.48 MiB | `vram_free=1254993920` B（1.17 GiB），`quma-server` Private 12684.83 MiB | **几乎一致，不额外吃显存/内存** |

实现依据：官方 `config.json` 的 `rope_parameters.mrope_section=[11,11,10]`、`mrope_interleaved=true`，64 维 RoPE 按 T/H/W 交织；文本段 `(p,p,p)`，视觉段 `(start+t,start+h,start+w)`。

## 5. 与原版长任务 benchmark 的关系（未测试，明确说明）

- **没有测试官方原版 Qwen4-35B-A3B 的长任务/全量 benchmark**（如 Work360、APEX-Agents v1.1、AA-Briefcase v1.1、AutomationBench-AA、TerminalBench 4.1、FrontierCode-AA 2.0、DeepSWE v1.1、NL2Repo 等），**也没有跑官方 BF16/FP8 原版权重做同题对照**。
- 原因：本机是 AMD Radeon 780M 核显（gfx1103，12 CU，UMA 共享内存，27.77 GiB 物理内存 / 可用合并显存约 17.80 GiB）。官方 BF16 权重约 70 GB，即便量化到 FP8 也远超核显可承载的常驻容量；在 780M 上跑这些长链路 agentic 评测几乎不可行，耗时和成本难以接受，只能自己用本机能跑的 Quma 混合量化方案做最小验证。
- 因此：本文所有数字**仅代表 780M + Quma 混合量化 + DFlash2 + 32K 上的短题/单图/工具闭环实测**，不是官方长任务分数，也不与官方公开 benchmark 做直接高低比较；官方 `score.png` 仅用于核对指标名称。
- 作者水平有限，这只是核显环境下的个人折腾与记录，结论保守、不夸大。**非常欢迎各位大神交流讨论、批评指正，一起完善视觉定位、视频输入与更完整的评测。**

## 6. 限制与不保证

- 视觉已补齐官方配置的**交织 M-RoPE（T/H/W 三维位置编码）**，单图/双图/OCR/视觉定位冒烟与 1D 同题对照见第 4b 节；视频/音频、远程 URL 与复杂 grounding 精度仍未完整验证。
- 图片占位 token 计入 prompt：1000×620 测试图为 589 行，默认上限约 2116 tokens/图（可调至 4096）。
- 不支持远程 `http(s)` 图片 URL、视频、音频；也不支持并发 GPU 请求。
- 含图请求强制 `QUMA_GEN_FLAG_FORCE_RESET`（避免不同图片误用旧 KV），因此含图请求不复用前缀缓存；纯文本多轮前缀复用正常。
- DFlash2 下 `greedy_locked=true`（temperature 强制 0；要采样请用 `--allow-sampling` 或 `--no-draft`）。
- 未实测官方 BF16/FP8 原版权重；速度与效果结论仅适用于上述硬件/量化/上下文配置。
