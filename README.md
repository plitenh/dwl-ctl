# dwl-ctl

> SGLang Hackathon 2027 参赛项目。
> 方向一：Linux 桌面 Agent/应用；方向二：SGLang 推理优化（patch 方式）。

## 仓库形态

- `dwl-ctl`：主仓库，含应用、Docker、Flake/CI、文档、SGLang 优化 patch。
- `third_party/sglang`：SGLang submodule，保持上游干净，优化只以 patch 进入。
- `patches/sglang`：对 SGLang 的所有改动，按顺序维护 `.patch`。

## 目录

```text
apps/agent/          Agent 编排（占位，暂不落实现）
apps/control/        键鼠/输入控制（占位）
apps/vision/         截图/OCR/图色/内存（占位）
benchmarks/          SGLang 基线、压测、精度回归
docker/              开发、ROCm、参赛镜像与 compose
nix/                 devshell 与 checks
patches/             SGLang patch 工作区
scripts/             submodule、patch、构建辅助脚本
docs/                项目规划、架构、Roadmap、Benchmark
```

## 环境

环境维护、构建和 CI 全部走 Flake：

```bash
nix develop
nix flake check
nix fmt
```

跨平台开发镜像（Windows/macOS 可用 Docker Desktop）：

```bash
docker compose -f docker/compose.yaml run --rm dev
```

AMD/ROCm 镜像仅面向 Linux + AMD GPU：

```bash
docker compose -f docker/compose.yaml --profile gpu build sglang-rocm
```

## submodule 与 patch

```bash
make submodule-init
make patch-list
make patch-create
make patch-apply
```

当前是仓库骨架，应用与优化实现见 `docs/PLAN.md`。

## 规则

- 代码保护与合入红线：`PROTECT.md`
- 贡献、分支、patch 流程：`CONTRIBUTING.md`
