# dwl-ctl 使用教程

本文从干净的 Linux 环境开始，介绍如何编译 `dwl-ctl`、连接本地模型、
识别截图、生成操作计划，以及单独使用屏幕捕获和虚拟键鼠工具。

> 当前这些命令是独立工具，尚未组成由模型持续驱动的自动操作闭环。
> `dwl-decide` 只生成待检查的计划，不会替你执行；确认目标和坐标后，
> 才手动运行 `dwl-input`。当前 `dwl-input` 不支持输入任意文本。

## 1. 环境要求

- Linux；屏幕捕获和模拟键鼠需要 Wayland 桌面。mac和windwos用户可以用本仓自带的容器开发和使用
- [Nix](https://nixos.org/download/) 2.4 或更新版本，并启用 `nix-command`
  和 `flakes`。没有在 `nix.conf` 中启用时，可在命令前加：
  `nix --extra-experimental-features 'nix-command flakes'`。
- 一个单独运行的 OpenAI 兼容模型服务。OCR 需要支持图像输入的视觉模型；
  决策模型需要支持文本对话。
- 使用 SGLang 服务时，还需要兼容的 Python、GPU、驱动和模型文件。模型
  权重不随仓库提供。

主要命令：

| 命令 | 用途 |
|---|---|
| `dwl-ctl` | 把图像发给视觉模型，生成 OCR、界面元素和颜色 JSON |
| `dwl-decide` | 根据识别 JSON 和任务描述，生成待检查的操作计划 |
| `dwl-capture` | 调用 `grim` 保存 Wayland 桌面截图 |
| `dwl-input` | 通过 `/dev/uinput` 移动指针、点击或按一个键 |

## 2. 获取并构建

```bash
git clone https://github.com/plitenh/dwl-ctl.git
cd dwl-ctl
git submodule update --init --recursive
nix develop
```

进入开发环境后编译：

```bash
nix build .#dwl-ctl
```

Linux 构建会安装上述四个命令到 `result/bin/`。先检查帮助信息：

```bash
./result/bin/dwl-ctl --help
./result/bin/dwl-decide --help
./result/bin/dwl-capture --help
./result/bin/dwl-input --help
```

`dwl-ctl` 不会启动模型服务；先启动模型服务，再运行识别命令。
`.#vision-ocr` 是 `.#dwl-ctl` 的兼容别名。

## 3. 使用开发环境

仓库提供三个 Nix 开发 shell：

| 命令 | 用途 |
|---|---|
| `nix develop` | 默认 C 开发环境，包含 CMake、GCC、pkg-config、依赖库和常用脚本工具 |
| `nix develop .#ci` | 与默认环境相同，供 CI 工具链使用 |
| `nix develop .#sglang` | SGLang 源码开发工具链，包含 Python 3.11、Rust、Cargo、CMake、uv 等 |

进入 shell 后可以直接构建、检查或运行本地文件：

```bash
nix develop
# 现在处于项目开发环境
nix build .#dwl-ctl
./result/bin/dwl-ctl --help
exit
```

`exit` 只退出开发 shell；Nix 安装的工具仍由 Nix 管理，`result` 构建链接
也会保留。也可以不进入 shell，直接用 `nix run` 执行应用并传入参数：

```bash
nix run .#dwl-ctl -- --parse-sample --no-memory
nix run .#dwl-ctl -- --help
```

SGLang shell 只准备源码开发所需的工具链，不会自动编译或启动 SGLang，
也不会加载模型。编译本仓 submodule 中的 SGLang 可运行：

```bash
nix run .#sglang-local-build
```

该命令会在仓库中创建 `.venv-sglang` 并安装 SGLang Python 包。之后可用
下面的命令检查安装；设置 `SGLANG_RUN_SERVE=1` 才会继续启动模型服务：

```bash
nix run .#sglang-local-test
SGLANG_RUN_SERVE=1 \
SGLANG_MODEL_DIR=/path/to/PaddleOCR-VL-1.6 \
SGLANG_MODEL=PaddlePaddle/PaddleOCR-VL-1.6 \
nix run .#sglang-local-test
```

实际启动服务还需要兼容的 GPU、驱动和模型权重。普通 OCR 用户通常只需
准备一个单独运行的 OpenAI 兼容模型端点，不需要构建 SGLang。

### 不使用 Nix

Debian/Ubuntu 可安装 C 构建依赖后用 CMake 编译：

```bash
sudo apt install build-essential cmake pkg-config \
  libcurl4-openssl-dev libjson-c-dev libpng-dev libssl-dev libsqlite3-dev
cmake -S src -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

Linux 下 `build/` 中包含 `dwl-ctl`、`dwl-decide` 和 `dwl-input`；
`dwl-capture` 脚本位于 `src/capture/dwl-capture`，并且需要单独安装 `grim`。

## 4. 离线检查

不需要模型服务即可检查命令和 JSON 输出：

```bash
nix run .#dwl-ctl -- --parse-sample --no-memory
```

默认结果写入 `outputs/ocr_colors.json`。查看格式：

```bash
jq . outputs/ocr_colors.json
```

也可以直接运行构建产物：

```bash
./result/bin/dwl-ctl --parse-sample --no-memory \
  --output ./outputs/sample.json
```

## 5. 启动模型服务

模型服务和 `dwl-ctl` 是两个独立进程。OCR 示例使用默认服务地址
`http://127.0.0.1:30000/v1`，默认模型名是 `PaddleOCR-VL-1.6`。
模型名必须与服务端公布的名称一致。

### Ollama

启动 Ollama 服务，并确认已安装一个支持图像输入的模型：

```bash
ollama serve
ollama list
```

在另一个终端向它发送图像时，使用兼容 API 地址和本地已安装的视觉模型名：

```bash
--base-url http://127.0.0.1:11434/v1 --model <视觉模型名>
```

### SGLang（可选）

如果要从仓库中的 SGLang 源码安装开发环境：

```bash
nix run .#sglang-local-build
```

此步骤会创建 `.venv-sglang` 并安装 `third_party/sglang`。若要启动 OCR
服务，需要本机 GPU 环境和模型权重目录：

```bash
SGLANG_RUN_SERVE=1 \
SGLANG_MODEL_DIR=/path/to/PaddleOCR-VL-1.6 \
SGLANG_MODEL=PaddlePaddle/PaddleOCR-VL-1.6 \
nix run .#sglang-local-test
```

服务默认监听 `127.0.0.1:30000`，脚本会等待健康检查并运行一次 OCR
集成流程。首次构建或模型下载可能需要较长时间和较多磁盘、显存空间。
可通过 `SGLANG_HOST`、`SGLANG_PORT`、`SGLANG_EXTRA_ARGS` 修改服务设置；
更多 Docker 子命令可运行 `bash ci/docker/build.sh help` 查看。

## 6. 对图像做 OCR 和颜色序列化

### 使用已有截图文件

```bash
./result/bin/dwl-ctl \
  --base-url http://127.0.0.1:30000/v1 \
  --model PaddleOCR-VL-1.6 \
  --image-file ./capture.png \
  --screen-width 2560 \
  --screen-height 1440 \
  --output ./outputs/recognition.json
```

使用 Ollama 时，换成相应的地址和模型名：

```bash
./result/bin/dwl-ctl \
  --base-url http://127.0.0.1:11434/v1 \
  --model <视觉模型名> \
  --image-file ./capture.png \
  --output ./outputs/recognition.json
```

也可以传入远程图片：

```bash
./result/bin/dwl-ctl \
  --base-url http://127.0.0.1:30000/v1 \
  --model PaddleOCR-VL-1.6 \
  --image-url 'https://example.org/screenshot.png' \
  --output ./outputs/recognition.json
```

`--image-file` 和 `--image-url` 只能选一个。识别结果包含 OCR 文本、
界面元素、归一化边界框、颜色、PID 和屏幕尺寸。PID 不会由 OCR 推断；
已知时可传 `--pid PID`。默认屏幕坐标空间为 `2560×1440`，其他分辨率请
显式设置宽高。

## 7. 保存屏幕截图

在已登录的 Wayland 桌面会话中运行：

```bash
./result/bin/dwl-capture ./capture.png
```

此命令只是 `grim` 的包装，也接受 `grim` 参数，例如截取一个矩形区域：

```bash
./result/bin/dwl-capture ./region.png -g '100,100 800x600'
```

全屏截图适合直接生成屏幕坐标计划。区域截图的坐标相对于裁剪后的图片；
使用其坐标操作桌面前，需要自行加上裁剪区域的屏幕偏移量。当前工具不
会自动换算多显示器布局或缩放比例。

将截图交给识别命令：

```bash
./result/bin/dwl-ctl \
  --base-url http://127.0.0.1:30000/v1 \
  --model PaddleOCR-VL-1.6 \
  --image-file ./capture.png \
  --screen-width 2560 \
  --screen-height 1440 \
  --output ./outputs/recognition.json
```

屏幕宽高应和截图所处的坐标空间一致。

## 8. 生成并检查操作计划

`dwl-decide` 使用文本模型，根据任务目标和识别到的内容生成计划：

```bash
./result/bin/dwl-decide \
  --input ./outputs/recognition.json \
  --goal "Open the visible settings button" \
  --base-url http://127.0.0.1:30000/v1 \
  --model Qwen4-35B \
  --output ./outputs/decision.json
```

查看结果：

```bash
jq . ./outputs/decision.json
```

计划中的 `status` 可能是 `ready`、`respond`、`needs_clarification` 或
`no_action`。只有 `ready` 会包含动作。点击和文本目标会带有屏幕坐标；
所有计划目前都标记 `review_required: true`，必须先检查目标、动作和坐标。
决策命令不会调用 `dwl-input`。

识别和决策可以使用不同的模型服务，只要分别把对应地址和模型名传给命令。
决策端默认地址是 `http://127.0.0.1:30000/v1`，默认模型是 `Qwen4-35B`。

## 9. 手动执行键鼠输入

执行前确认计划坐标落在正确的桌面目标上。指针坐标单位是截图像素；
默认坐标范围为 `2560×1440`：

```bash
./result/bin/dwl-input move 640 360
./result/bin/dwl-input click 640 360
./result/bin/dwl-input click 640 360 right
./result/bin/dwl-input key enter
```

屏幕尺寸不同则显式提供坐标范围：

```bash
./result/bin/dwl-input click 640 360 1920 1080 left
```

指针命令需要当前用户能访问 `/dev/uinput`。若打开设备失败，请检查
内核模块、设备权限和当前用户所属组；不要在没有确认目标时执行模型生成
的坐标。按键命令一次按下并释放一个键，不支持组合键或输入任意文本。

## 10. OCR 缓存和反馈

OCR 本地 SQLite 记忆默认启用，数据库位于
`$XDG_STATE_HOME/dwl-ctl/ocr-memory.sqlite3`，或
`$HOME/.local/state/dwl-ctl/ocr-memory.sqlite3`。缓存根据图像内容指纹和
模型键关联标准化结果；数据库不保存原始截图。

选择其他数据库目录：

```bash
./result/bin/dwl-ctl \
  --image-file ./capture.png \
  --memory-dir ./state/dwl-ctl \
  --feedback success \
  --task-id tutorial-001
```

记录识别失败，并保存人工校正文本：

```bash
./result/bin/dwl-ctl \
  --image-file ./capture.png \
  --memory-dir ./state/dwl-ctl \
  --feedback failure \
  --corrected-text "校正后的识别文本" \
  --task-id tutorial-001
```

`--corrected-text` 和 `--label-guess` 都需要同时指定 `--feedback`。
成功反馈的标签猜测积累到三张不同图片后，会形成供人工审核的候选；
它不会自动应用，也不会更新模型权重。若不需要持久化，可用
`--no-memory`；它不能和 `--memory-dir` 或反馈选项同时使用。

## 11. 常见问题

- **连接模型服务失败**：确认服务进程正在运行、地址和端口可达，且
  `--model` 与服务端名称一致。模型服务不是由 `dwl-ctl` 自动启动的。
- **模型不识别图像**：确认使用的是支持图像输入的视觉模型；文本模型
  只能用于决策步骤。
- **`dwl-capture` 找不到 `grim`**：检查 Wayland 会话和 `grim` 安装。
  Nix 构建产物中的 `dwl-capture` 会包装 Nix 提供的 `grim`。
- **`dwl-input` 无法打开 `/dev/uinput`**：检查设备是否存在、内核
  `uinput` 模块是否加载，以及当前用户是否有设备访问权限。
- **计划点击位置偏移**：确认截图尺寸、`--screen-width`、
  `--screen-height` 和 `dwl-input` 的坐标范围相同；裁剪截图还需要加回
  区域偏移量。
- **决策结果没有动作**：检查 `status` 和 `reason`；模型可能需要更多
  信息，也可能认为目标已经满足。

## 当前能力边界

目前没有自动串接“捕获 → 识别 → 决策 → 输入 → 再捕获”的运行器。
`dwl-decide` 的输出需要人工检查，输入命令需要人工单独调用。PID 发现、
稳定的屏幕区域跟踪、任意文本输入和自主闭环执行已在规划中，这是实现no-human-in-the-loop的一步，实现后将进行gui的开发。
