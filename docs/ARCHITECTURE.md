# 架构

## 数据流

```text
SCREEN -> Screenshot( grim / mss )
       -> Perception( crop + OCR + color-template + window metadata )
       -> ScreenState( JSON: text, boxes, colors, focus )
       -> VLM( SGLang /v1/chat/completions, structured output )
       -> ActionPlan( wait/click/move/key/type/hotkey/scroll/finish )
       -> Executor( uinput / wtype / fcitx5 )
       -> Memory( rolling observations + task state )
```
## Demos

#### CLI

#### Chat app
(ocr和序列化)
1. 同时打开sglang和应用，sglang的api开放到8080
2. OCR 最新消息。
3. 生成回复。
4. 中文输入并发送。

### Defilade
(图色、内存)
1. 启动/进入游戏后读取画面颜色和 UI 位置。
2. 固定颜色模板判断状态（菜单、战斗、血条）。
3. 短动作：移动/射击/选择菜单。
4. 先演示 10–20 秒可控片段，不追求长时间自主游戏。

## SGLang 推理链路(暂)

```text
Agent -> SGLang OpenAI endpoint
       -> structured output (JSON action)
       -> low TTFT / high decode speed
       -> multi-turn prefix cache
```

优先优化短 prompt + 长 system + JSON 约束 + 多轮缓存命中场景，因为这最接近 Agent 实际负载。
