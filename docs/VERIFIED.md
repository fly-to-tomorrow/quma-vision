# 实测与边界说明（VERIFIED）

所有数据来自本机 **AMD Radeon 780M Graphics（gfx1103，12 CU）**、Windows 11、32 GiB 内存（可用合并显存 17.80 GiB / UMA 3.91 GiB）、`--ctx 32768`、`--default-thinking off`、`greedy temperature=0`、DFlash2 + Quma-Vision 同时启用。

## 1. 服务状态

`/health`：`vision=true`、`has_draft=true`、`spec_mode=tree`、`greedy_locked=true`、`estimated_vram_gib=10.63`、`vram_total_bytes=15478325248 (14.42 GiB)`，推理后剩余显存约 `1.13 GiB`。

运行期视觉依赖：`mmproj-BF16.gguf`（860.98 MiB，Vulkan0 compute buffer 275.48 MiB）、Qwen4 vocab-only GGUF（仅取词表）、`llama-b13526-rocm` 后端 DLL。

## 2. 多模态端到端

| 场景 | 结果 |
|---|---|
| 真值发票单图 OCR（base64 data URI） | prompt 634 / 202 tok，prefill 3408 ms，decode 2839 ms，**70.8 tok/s**，mean_accept 5.15，端到端 9.6 s；9 个字段全对 |
| 流式 SSE（UTF-8 原始字节解析） | `[DONE]` 正常，内容一致 |
| 双图（相同发票×2） | prompt 1221（2×589 视觉行），正确回答两张相同、发票号码 87654321、价税合计 9040.00 |
| `file:///C:/...` 与 `file://C:/...` | Windows 路径规范化后均成功 |
| 错误输入（空 url、http(s) url、非法 base64、非图片字节、`video_url`） | 均返回 HTTP 400 + 明确错误码 |
| 纯文本与多轮前缀复用 | 正常（`n_prefix_reused=37`、`n_prompt_eval=19`） |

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

## 5. 限制与不保证

- 视觉是**最小验证方案（单轴标量 RoPE）**，未上 4D M-RoPE；复杂 grounding/定位类任务精度未验证。
- 图片占位 token 计入 prompt：1000×620 测试图为 589 行，默认上限约 2116 tokens/图（可调至 4096）。
- 不支持远程 `http(s)` 图片 URL、视频、音频；也不支持并发 GPU 请求。
- 含图请求强制 `QUMA_GEN_FLAG_FORCE_RESET`（避免不同图片误用旧 KV），因此含图请求不复用前缀缓存；纯文本多轮前缀复用正常。
- DFlash2 下 `greedy_locked=true`（temperature 强制 0；要采样请用 `--allow-sampling` 或 `--no-draft`）。
- 未实测官方 BF16/FP8 原版权重；速度与效果结论仅适用于上述硬件/量化/上下文配置。
