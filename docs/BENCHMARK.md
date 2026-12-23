# SGLang 推理优化基线

## 目标
先不猜优化点，先建立可复现基线：

- 吞吐：output tokens/s
- 延迟：TTFT、TPOT、end-to-end latency
- 精度：GSM8K + MMLU
- 资源：GPU 利用率、显存、decode 阶段行为

## 环境

```bash
export SGLANG_REPO=/home/kernel_dev/w/dwl-ctl/third_party/sglang
export SGLANG_URL=http://127.0.0.1:30000
export MODEL_PATH=Qwen/Qwen4-35B-Instruct
```

启动服务：

```bash
bash benchmarks/serve.sh
```

跑基线：

```bash
bash benchmarks/bench_serving.sh
```

精度：

```bash
bash benchmarks/eval_accuracy.sh
```

## 关键指标

| 指标 | 含义 | 为什么重要 |
|---|---|---|
| TTFT | 首 token 延迟 | 用户体感，Agent 决策等待 |
| TPOT | 每个输出 token 时间 | 生成 JSON 动作时最关键 |
| Output throughput | tokens/s | 总吞吐 |
| Concurrency | 并发请求数 | 对应多 Agent/批量 |
| Cache hit | 前缀缓存命中 | 多轮 system prompt 复用 |

## Agent 工作负载

基准集分三类：

1. `chat_multiturn`：长 system + 短 user 多轮。
2. `agent_actions`：结构化 JSON 动作输出。
3. `vision_actions`：图片 + 少量文本 + JSON 输出。

先跑文本类；图片类等 VLM 模型和截图链路稳定后加入。

## 性能点排查顺序

1. 默认配置基线。
2. `attention backend` 在 AMD 上可用选项。
3. `cuda graph`/`torch.compile`、调度批大小。
4. `max_running_requests`、`chunked_prefill` 对 TTFT 的影响。
5. JSON constrained decoding 开销。
6. prefix/radix cache 命中。
7. 量化 kernel / `Q4` 相关路径。

每个实验记录参数、结果文件、结论，避免拍脑袋。
