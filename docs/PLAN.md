# 项目规划

> 做一个能“看懂 Linux 桌面并真实操作键鼠”的 SGLang Agent，用聊天软件和 Steam 游戏 Defilade 作为两个可演示Demo。

## 核心命题

降低模型对桌面状态的认知负担，把“看图 -> 理解 UI -> 生成动作”拆成可复用、低延迟、可离线的链路。

## 两线并行

| 线 | 目标 | 交付 |
|---|---|---|
| 软件/Agent | 图色/OCR/内存 + `uinput` 键鼠控制 | 可离线的 Python Agent + 聊天/Defilade Demo |
| SGLang 优化 | 面向 Agent 交互的响应优化 | 基线、性能点、优化补丁/PR、复现脚本 |

## 软件线

1. 先搭 `perception -> reasoning -> action -> memory` 最小闭环。
2. 感知层先做确定性预处理：截图、降采样、窗口裁剪、OCR 文本、颜色模板/像素匹配。
3. 动作层用 `uinput` 输出键鼠；中文文本经 `fcitx5`/Wayland 文本注入。
4. Demo 选聊天软件 + Defilade，优先“短流程能完整跑通”，再扩展长流程。

## SGLang 优化线

> 先跑几遍找决定输出速度的路径

1. 固定模型与量化：方向二统一 `Qwen4-35B Q4`，不在模型上做不可控变量。
2. 先跑 `server_traffic` 基线，记录 TTFT、TPOT、吞吐、GPU/显存占用。
3. 建立“Agent 工作负载”专项集：短 prompt、长 system、多轮、JSON 结构化输出、少量图片。
4. 定位性能点：attention backend、调度参数、量化 kernel、prefix cache、结构化输出开销。
5. 每项改动都做 A/B 回归，结果进 `benchmarks/baselines/`。

## 主要风险

- `dwl`/Wayland 截图与输入权限：需要 `wlr-screencopy`、`uinput`、seat 权限。
- Defilade 是 3D 游戏，屏幕变化快：先用聊天软件证明链路，游戏只做短流程。
- AMD W7900D 环境与本地 NVIDIA 不同：所有优化必须在 AMD 镜像上复测。
- 模型理解难度：用 OCR、颜色模板、窗口元数据预处理，不依赖 VLM 硬看。
