# Docker

## 镜像选择

| 文件 | 基础镜像 | 适用 |
|---|---|---|
| `Dockerfile.dev` | `python:3.12-slim-bookworm` | Windows/macOS/Linux 通用开发；多架构，Apple Silicon 可用 |
| `Dockerfile.rocm` | `rocm/pytorch:rocm7.2.4_ubuntu24.04_py3.12_pytorch_release_2.10.0` | Linux + AMD GPU，用于 ROCm/SGLang 构建和基准 |
| `Dockerfile.contest` | 赛事统一 SGLang 镜像（提交时填 digest） | 方向二提交镜像模板 |

## 使用

Windows/macOS 用户先安装 Docker Desktop，然后：

```bash
docker compose -f docker/compose.yaml run --rm dev
```

Linux AMD 机器构建 ROCm 镜像：

```bash
docker compose -f docker/compose.yaml --profile gpu build sglang-rocm
```

## 注意

- `Dockerfile.dev` 故意不内置 `/dev/uinput`，因为 Windows/macOS 容器无法直接注入 Linux 输入设备。
- 真实键鼠控制只能在 Linux 宿主机或远程 AMD 实例上运行。
- 参赛 Dockerfile 正式提交前，必须替换 `SGLANG_BASE_IMAGE` 并写入赛事镜像 digest。
