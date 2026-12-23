# SGLang Patch 工作区

不改 submodule 内部文件，所有 SGLang 优化以 patch 方式管理。

## 规则

- 修改前确认 submodule 在目标 commit，且工作区干净。
- 一个 patch 只解决一个问题。
- patch 文件名按应用顺序编号：`0001-*.patch`、`0002-*.patch`。
- 每个 patch 附一段 `patches/sglang/NOTES.md` 说明动机、影响和 benchmark。

## 工作流

```bash
cd third_party/sglang
# 修改、测试后
git add -A
git commit
git format-patch -1 -o ../../patches/sglang
```

应用全部 patch：

```bash
make patch-apply
```

重新生成单个 patch 时，先从 submodule 移除旧 patch 对应的提交，再重复生成。
