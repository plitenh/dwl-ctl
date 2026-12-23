# PROTECT.md

> 本文件是 `dwl-ctl` 的代码保护与合入红线，所有贡献者必须遵守。

## 1. 分支保护

仓库属性：

- 可见性：public
- 默认分支：`main`
- fork：允许
- Issues：开启
- Wiki：关闭
- Projects：开启

`main` 是唯一受保护分支，推荐启用以下 GitHub branch protection：

- 禁止直接 push，所有变更必须通过 PR。
- 至少 1 人 review 并 approve。
- 必须通过 `ci.yml` 中的 `flake-check` 和 `docker-dev`。
- 禁止 force push，禁止删除分支。
- 使用 squash merge 或 rebase merge，保持线性历史。
- 提交默认要求签名；条件允许时开启 required linear history。

## 2. 受保护路径

| 路径 | 保护规则 |
|---|---|
| `third_party/sglang/` | SGLang submodule，禁止直接修改工作树；主仓库不得指向打过 patch 的 submodule commit |
| `patches/sglang/` | 只允许新增或更新有序 `.patch` 文件；不得随意删除历史 patch |
| `flake.nix` / `flake.lock` | `flake.lock` 由 `nix flake lock` 生成，禁止手改 |
| `.github/workflows/` | CI 修改必须额外说明影响 |
| `docker/` | 基础镜像和 digest 变更必须写清理由 |

## 3. 敏感信息

禁止提交：

- GitHub Token、ADP ID、密码、API key、私钥、证书
- 队员真实邮箱、手机号、姓名等个人身份信息
- `.env`、`.pem`、`.key`、credentials 文件
- 任何云资源地址和密钥

如需示例，只允许提交 `.env.example`，值使用占位符。

## 4. 大文件与模型产物

禁止提交：

- 模型权重、LoRA、量化权重
- 数据集、截图集、录屏原片
- core dump、`.nsys-rep`、`.ncu-rep`
- 大型 `.log`、临时构建产物

结果文件只放 `benchmarks/baselines/`，并遵守 `.gitignore`。

## 5. Submodule 与 Patch 红线

- SGLang 所有优化必须通过 `patches/sglang/` 表达。
- 不允许直接修改 `third_party/sglang` 工作树后提交主仓库。
- 主仓库中的 submodule 指针只能指向官方/上游基础 commit。
- 每个 patch 必须在 `patches/sglang/NOTES.md` 记录动机、影响和 benchmark。

## 6. 许可证

- `third_party/sglang` 是 Apache-2.0 fork，必须保留其 LICENSE 和版权声明。
- `dwl-ctl` 当前尚未选定许可证；在确定前不得引入与未来发布方式冲突的第三方代码。
- 任何新增第三方代码必须写清来源与许可证。

## 7. 质量门槛

合并前必须满足：

- `nix flake check` 通过
- Nix 文件通过 `nix fmt`
- Shell 脚本通过 `shellcheck` 和 `shfmt`
- Docker 配置通过 `docker compose config`
- 涉及 SGLang 的 patch 必须附 benchmark 或精度对比

## 8. 事故处理

如果误提交 token、密钥或个人数据：

1. 立即撤销/轮换对应凭据。
2. 标记问题为 security incident。
3. 不要只在后续 commit 中删除，必须重写历史或联系仓库 owner 处理。
