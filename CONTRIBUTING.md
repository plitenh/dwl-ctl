# Contributing to dwl-ctl

> 仓库属性：public、默认分支 `main`、允许 fork、Issues 开启、Wiki 关闭、Projects 开启。

## 环境准备

```bash
git clone https://github.com/plitenh/dwl-ctl.git
cd dwl-ctl
git submodule update --init --recursive
nix develop
```

如果你用 GitHub CLI：

```bash
gh auth login
gh repo set-default plitenh/dwl-ctl
```

## 分支与提交

- 不要直接向 `main` push。
- 从最新 `main` 创建分支，命名建议：
  - `feat/<topic>`
  - `fix/<topic>`
  - `bench/<topic>`
  - `docs/<topic>`
- 一个 PR 只做一件事。
- commit message 使用 Conventional Commits：
  - `feat: add screen capture scaffold`
  - `fix: pin rocm base image`
  - `bench: add qwen4-35b baseline`

## 代码风格

```bash
nix fmt
make flake-check
```

尚未写应用代码前，提交内容必须保持仓库骨架清晰；新增实现时补对应测试。

## SGLang patch 流程

所有 SGLang 改动以 patch 方式进入，不能直接改 submodule 后提交主仓库。

```bash
cd third_party/sglang
git switch -c dwl-ctl/<topic>
# 修改、测试
git add -A
git commit
git format-patch -1 -o ../../patches/sglang
cd ../..
```

然后：

1. 更新 `patches/sglang/NOTES.md`。
2. 只提交 `patches/sglang/*.patch` 和 `NOTES.md`。
3. 不要把 submodule 的 patched commit 作为主仓库 gitlink 提交。
4. 需要同步上游时，先把 submodule 拉回基础 commit，再更新主仓库指针。

验证 patch：

```bash
make patch-apply
```

## PR 检查

PR 必须满足：

- CI 全绿
- 文档与代码同步更新
- 不包含敏感信息
- 大文件已忽略
- 对 `PROTECT.md` 的红线逐条自检

## Issue

公开仓库开启 Issues，欢迎提交：

- 缺陷复现步骤与环境
- 性能优化思路
- 文档错误

不要通过 Issue 暴露 token、ADP ID 或个人联系方式。
