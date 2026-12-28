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

### 2.1 模型与数据路径

后续示例统一使用仓库内的 `artifacts/` 路径。先创建这些目录：

```bash
mkdir -p "$PWD/artifacts/models/ocr" \
         "$PWD/artifacts/models/qwen4" \
         "$PWD/artifacts/models/daisy-rose" \
         "$PWD/artifacts/tutorial" \
         "$PWD/artifacts/outputs"
```

本地可通过 Flake 拉取三个固定模型：

```bash
nix run .#pull-ocr
nix run .#pull-qwen4
nix run .#pull-daisy
```

默认下载到 `artifacts/models/`。用环境变量锁定本地或 CI 地址：

```bash
DWL_CTL_MODEL_ROOT="$PWD/artifacts/models" \
MODEL_PULL_MODE=full \
MODEL_PULL_TOTAL_TIMEOUT=0 \
nix run .#pull-ocr
```

CI 使用 `MODEL_PULL_MODE=metadata` 先拉取配置和 tokenizer，验证仓库地址
可达；完整权重在本地或 GPU runner 上再执行 `MODEL_PULL_MODE=full`。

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
SGLANG_MODEL_DIR="$PWD/artifacts/models/ocr" \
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

启动 Ollama 服务，并安装一个支持图像输入的模型：

```bash
ollama serve
ollama pull llava:latest
```

在另一个终端向它发送图像时，使用兼容 API 地址和已安装的视觉模型名：

```bash
--base-url http://127.0.0.1:11434/v1 --model llava:latest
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
SGLANG_MODEL_DIR="$PWD/artifacts/models/ocr" \
SGLANG_MODEL=PaddlePaddle/PaddleOCR-VL-1.6 \
nix run .#sglang-local-test
```

服务默认监听 `127.0.0.1:30000`，脚本会等待健康检查并运行一次 OCR
集成流程。首次构建或模型下载可能需要较长时间和较多磁盘、显存空间。
可通过 `SGLANG_HOST`、`SGLANG_PORT`、`SGLANG_EXTRA_ARGS` 修改服务设置；
更多 Docker 子命令可运行 `bash ci/docker/build.sh help` 查看。

### FreeToken（ROCm 可选）

FreeToken 是 `third_party/FreeToken` submodule 提供的即时部署推理服务，
用于在 AMD RDNA3/RDNA4 GPU 上运行本地模型。安装步骤见
`third_party/FreeToken/docs/install_amd.md`；ROCm 路径不要安装 `[accel]`、
`[fi]` 或 `[sgl]` extras。

初始化 submodule 后，在 ROCm 环境中安装：

```bash
git submodule update --init --recursive
cd third_party/FreeToken
python -m pip install apache-tvm-ffi==0.1.13.post3
python -m pip install --no-build-isolation -e .
cd "$OLDPWD"
```

FreeToken 会启动 Qwen4 和 DaisyRose 两个服务，默认模型目录为
`/tmp/dwl-ctl/models`，端口为 `1919` 和 `1920`。可先用 Flake 拉取模型到
该目录，再启动服务：

```bash
DWL_CTL_MODEL_ROOT=/tmp/dwl-ctl/models nix run .#pull-qwen4
DWL_CTL_MODEL_ROOT=/tmp/dwl-ctl/models nix run .#pull-daisy
FREETOKEN_ROCM_ARCH=gfx1100 PYTORCH_ROCM_ARCH=gfx1100 \
FREETOKEN_MODEL_ROOT=/tmp/dwl-ctl/models \
bash ci/freetoken/serve_models.sh
```

`serve_models.sh` 只负责启动和健康检查；实际服务命令是 `ft serve`，
可按 FreeToken 文档追加参数。CPU/NVIDIA 机器无法验证 ROCm 路径，只能
做脚本和 submodule 静态检查。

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
  --model llava:latest \
  --image-file ./capture.png \
  --output ./outputs/recognition.json
```

也可以传入远程图片：

```bash
./result/bin/dwl-ctl \
  --base-url http://127.0.0.1:30000/v1 \
  --model PaddleOCR-VL-1.6 \
  --image-url 'https://resources.modelscope.cn/race/image/7a76610c-befe-4f56-8e6a-5f00ed57a0c6.png' \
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

## 11. 容器功能与使用

仓库用 `ci/docker/Dockerfile` 定义多阶段镜像，并由
`ci/docker/build.sh` 提供构建和运行快捷命令。需要安装 Docker Engine；
Buildx 用于额外的 Dockerfile 静态检查。进入项目根目录后，先查看参数：

```bash
bash ci/docker/build.sh help
```

### 镜像用途

| Target | 镜像和功能 | GPU |
|---|---|---|
| `ci-runtime` | Ubuntu + Nix + 仓库源码，用于容器内执行构建和 CI 命令 | 不需要 |
| `demo-desktop` | CI 环境加 dwl/Wayland 工具、Flatpak、Steam；Feishu Flatpak 尽力安装 | 不需要 |
| `sglang-runtime` | 基于预构建 SGLang 镜像，加入 `dwl-ctl` 和 ModelScope；用于 OCR 模型服务联调 | 需要与基础镜像匹配的 GPU 环境 |
| `sglang-source-local` | 基于 GPU 开发镜像安装仓库 submodule 中的 SGLang，并应用 `patches/sglang` | 需要对应 CUDA 或 ROCm 开发环境 |
| `sglang-source-upstream` | 克隆指定 SGLang 仓库和分支，应用项目补丁并安装源码 | 需要对应 CUDA 或 ROCm 开发环境 |

容器默认命令是 `sleep infinity`，供运行脚本传入任务命令或使用者进入
容器。模型权重不会打包进这些镜像。

### CI 工具容器

```bash
bash ci/docker/build.sh ci-runtime
bash ci/docker/build.sh run-ci bash -lc 'cd /workspace && nix build .#dwl-ctl'
```

`ci-runtime` 会把当前源码复制到 `/workspace`，并预装 Nix。`run-ci`
使用 `--rm`，容器退出后自动删除。若要让容器中的命令写出需保留的文件，
可将主机目录挂载到容器：

```bash
mkdir -p "$PWD/artifacts"
docker run --rm -it \
  -v "$PWD/artifacts:/workspace/artifacts" \
  dwl-ctl:ci-runtime bash
```

### Wayland / Flatpak 桌面 smoke 容器

```bash
bash ci/docker/build.sh demo-desktop
bash ci/docker/build.sh run-demo ci/wayland/wayland_flatpak_steam.sh
```

该镜像准备独立的 headless `dwl` Wayland 会话，检查 Flatpak Steam
启动流程，并在 Feishu Flatpak 可用时一并检查。运行脚本会自行创建临时
Wayland socket，不连接主机桌面，也不执行 `dwl-ctl` 自动操作任务。
`run-demo` 使用 `--privileged` 以支持容器里的 Flatpak/FUSE；只在隔离的
测试环境运行此 smoke 流程。`--privileged` 会扩大容器可访问的主机设备
和内核接口。

### SGLang OCR 容器

```bash
bash ci/docker/build.sh sglang-runtime
bash ci/docker/build.sh run-sglang ci/sglang/serve_ocr.sh
```

`run-sglang` 默认把 GPU 暴露给容器，将容器的 30000 和 8080 端口绑定到
主机的 `127.0.0.1`，并使用 16 GiB shared memory。OCR 服务脚本会检查
服务健康状态、运行一次图像识别和 JSON 序列化。默认会从 ModelScope
下载 PaddleOCR-VL 到容器中的 `/workspace/models/ocr`，并把结果写到
`/workspace/outputs/ocr_colors.json`；由于快捷命令使用 `--rm`，需要持久
保存模型和结果时应直接使用 `docker run` 并挂载目录：

```bash
mkdir -p "$PWD/models" "$PWD/outputs"
docker run --rm --gpus all --ipc host --shm-size 16g \
  -p 127.0.0.1:30000:30000 \
  -p 127.0.0.1:8080:8080 \
  -v "$PWD/models:/workspace/models" \
  -v "$PWD/outputs:/workspace/outputs" \
  dwl-ctl:sglang-runtime \
  bash /workspace/ci/sglang/serve_ocr.sh
```

直接运行容器时，可用 `-e` 传入 `MODEL_DIR`、`SGLANG_MODEL`、
`SGLANG_HOST`、`SGLANG_PORT`、`SGLANG_EXTRA_ARGS` 或 `OUTPUT`。例如，
挂载的模型目录下可用 `-e MODEL_DIR=/workspace/models/ocr`
覆盖默认模型路径。需要让 `dwl-ctl` 使用已有服务时，把 endpoint 设为
`http://127.0.0.1:30000/v1`。若主机没有 NVIDIA CUDA GPU，可设置
`GPU_BACKEND=rocm` 并通过 `SGLANG_IMAGE` 提供兼容的 ROCm SGLang 基础
镜像；容器镜像、设备映射和主机驱动必须使用相符的后端。
构建和运行时都要选择 ROCm 后端，例如：

```bash
GPU_BACKEND=rocm \
SGLANG_IMAGE=rocm/sgl-dev:v0.5.20-rocm724-gfx1151-20260924 \
bash ci/docker/build.sh sglang-runtime
GPU_BACKEND=rocm bash ci/docker/build.sh run-sglang ci/sglang/serve_ocr.sh
```

### SGLang 源码开发容器

```bash
GPU_BACKEND=cuda bash ci/docker/build.sh sglang-source-local
docker run --rm -it --gpus all --ipc host --shm-size 16g \
  dwl-ctl:sglang-source-local bash
```

`sglang-source-local` 使用已初始化的 `third_party/sglang` submodule，
构建镜像时应用 `patches/sglang`。当前 Dockerfile 要求 submodule 的
`third_party/sglang/.git` 是目录，并且 Docker build context 会忽略
`.git`；常规 Git submodule 的 `.git` 是文件，因此当前本地源码镜像构建
会在此检查处失败。`sglang-source-upstream` 则从
`SGLANG_REPO` 和 `SGLANG_REF` 指定的远端仓库/分支克隆源码：

```bash
SGLANG_REPO=https://github.com/plitenh/sglang.git \
SGLANG_REF=main \
GPU_BACKEND=cuda \
bash ci/docker/build.sh sglang-source-upstream
```

这两个 target 用于源码构建和调试，不会自动启动推理服务。进入容器后，
可以按 SGLang 的命令行参数手动启动服务。AMD ROCm 构建时使用
`GPU_BACKEND=rocm`，并按显卡设置 `GPU_ARCH` 和
`PYTORCH_ROCM_ARCH`；运行容器时需要映射 `/dev/kfd` 和 `/dev/dri`。

`ci/docker/configuration.nix` 还描述了一个带 dwl、Wayland 工具、Flatpak
和桌面用户的 NixOS 容器配置。它是供 NixOS 容器使用的配置文件；
上述 Docker helper 实际构建和运行的是 `ci/docker/Dockerfile` 中的
镜像阶段。

### 容器构建参数

常用覆盖项：

- `GPU_BACKEND=cuda|rocm`：GPU 后端，默认 `cuda`。
- `GPU_ARCH`、`PYTORCH_ROCM_ARCH`：GPU 代码生成目标。
- `SGLANG_IMAGE`：预构建 SGLang 运行时基础镜像。
- `SGLANG_REPO`、`SGLANG_REF`：上游源码容器所用的仓库和分支。
- `SGLANG_PORT`、`AGENT_PORT`：主机映射端口，默认 `30000`、`8080`。
- `CI_IMAGE`、`DEMO_IMAGE`、`SGLANG_RUNTIME_IMAGE`：本地镜像标签。

GitHub Actions 中的 Docker jobs 会检查脚本和 Dockerfile，运行 SGLang OCR
容器联调，以及 headless Wayland/Flatpak 桌面 smoke。它们不构成模型自主
操作桌面的端到端测试。

## 12. 常见问题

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
