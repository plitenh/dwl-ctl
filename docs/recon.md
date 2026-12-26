# RDNA3 / gfx1100 SGLang recon

Target: single AMD Radeon PRO W7900D 48GB, gfx1100, RDNA3, ROCm.

## Environment

- Repo: `dwl-ctl`
- SGLang submodule commit: `ee2f7f12a7580a1aa145a1635f2cb1058424b9d2`
- Upstream commit exists at `sgl-project/sglang`, 2026-12-23.
- Current recon host: NixOS x86_64, Intel iGPU + NVIDIA RTX 3050 Ti Mobile.
- No ROCm runtime on recon host: `rocminfo`, `rocm-smi`, `hipcc` absent.
- GPU validation on W7900D: NOT DONE.

## Verified local chain

Build from local submodule succeeds:

```bash
cd /home/kernel_dev/w/dwl-ctl
nix run .#sglang-local-build
```

Result: editable install into `.venv-sglang`, Python 3.11.18, torch 2.15.0+cu134.

Important caveat: the current flake app installs the CUDA PyTorch wheel. That is
fine for source/import validation only, not for the RDNA3 deployment. A ROCm
deployment must use `pyproject_other.toml` + an ROCm base image, as
`docker/rocm-gfx1151.Dockerfile` does for gfx1151.

Import probe requires the Nix devShell because `torch` needs `libstdc++.so.6`:

```bash
nix develop .#sglang --command .venv-sglang/bin/python - <<'PY'
import torch, sglang
from sglang.srt.layers.quantization.gptq.gptq import GPTQConfig
print(sglang.__version__, torch.__version__, torch.version.hip)
print(GPTQConfig.get_supported_act_dtypes())
PY
```

Observed on recon host:

- `sglang 0.0.0.dev0`
- `torch 2.15.0+cu134`, `torch.version.hip=None`, `torch.cuda.is_available()=False`
- `GPTQConfig.get_supported_act_dtypes()` -> `[torch.float16]`
- `SGLANG_USE_AITER` default -> `False`

## Platform detection

File: `benchmarks/cases/sglang/python/sglang/srt/utils/device.py`

Current explicit AMD probes:

- `is_gfx95_supported`: gfx95
- `is_gfx942_supported`: gfx942
- `is_gfx115_supported`: gfx115x only, RDNA3.5
- `is_gfx1250_supported`: gfx1250, RDNA4

There is no `gfx1100`/RDNA3 probe. W7900D will therefore not take the
gfx115-tuned kernel paths and will use generic HIP/Triton paths.

## GPTQ Int4 path

File: `benchmarks/cases/sglang/python/sglang/srt/layers/quantization/gptq/gptq.py`

- On HIP, `GPTQConfig.get_linear_scheme()` returns `GPTQTritonLinearScheme`.
- Kernel file: `.../hardware_backend/gpu/quantization/gptq_triton_kernels.py`.
- Triton kernels: `.../sglang/kernels/ops/quantization/gptq_triton.py`.

Known constraints for ROCm GPTQ:

- 4-bit only.
- `desc_act=True` not supported.
- Supported group sizes: `{-1, 32, 64, 128, 256}`.
- Marlin/gptq_marlin is NOT the main path.

Tuned gfx115x W4A16 configs are gated by `_is_gfx1151()` in
`gptq_triton.py` / `_w4a16_config.py`; on gfx1100 the generic config is used.
This is the first expected performance gap to measure.

## AWQ secondary path

- AWQ on HIP uses Triton dequant path; no Marlin.
- Supported group sizes: `{-1, 32, 64, 128}`.
- Priority remains GPTQ Int4; AWQ is a fallback if a chosen checkpoint is AWQ.

## AOT sgl-kernel

File: `benchmarks/cases/sglang/python/sglang/kernels/aot/setup_rocm.py`

Current arch allowlist is `["gfx942", "gfx950", "gfx1250"]`; it rejects other
targets. `docker/patches/sgl-kernel-gfx1151.sh` shows the required patch pattern
for gfx1151: add arch to allowlist, and force wave32 `WARP_SIZE`.

For first gfx1100 bring-up, prefer `BUILD_SGL_KERNEL=0` and Triton-only. An AOT
gfx1100 build needs an equivalent guarded patch plus hardware validation.

## Attention / scheduling defaults

- `SGLANG_USE_AITER` defaults to `False`.
- For RDNA wave32, upstream gfx1151 guidance is `--attention-backend triton`
  and keep `SGLANG_USE_AITER=0`.
- gfx1100 initial launch should use:
  `--attention-backend triton --tp-size 1 --disable-cuda-graph --mem-fraction-static 0.85`.

## Deployment base image

Current `ci/docker/Dockerfile` ROCm default is:

`rocm/sgl-dev:v0.5.20-rocm724-gfx1151-20260924`

That tag targets Strix Halo gfx1151, not discrete W7900D gfx1100. Docker Hub
tag verification failed from this host (`Connection reset by peer`), so image
availability is unverified here and must be checked on a host with registry
access. Candidate base families to verify: AMD `rocm/pytorch` stable ROCm tags
that ship gfx1100 support.

## First minimal verifiable experiment

On W7900D, after obtaining a GPTQ Int4 checkpoint:

1. Inspect `config.json` quantization block first. It must satisfy:
   - `quantization_config.quant_method == "gptq"`
   - `bits == 4`
   - `desc_act == false`
   - `group_size` in `{64, 128}` preferred
   - checkpoint format is not Marlin
2. Build/run ROCm image with `SGLANG_USE_AITER=0`.
3. Start:

```bash
python3 -m sglang.launch_server \
  --model-path "$MODEL_PATH" \
  --quantization gptq \
  --attention-backend triton \
  --disable-cuda-graph \
  --mem-fraction-static 0.85 \
  --tp-size 1 \
  --host 0.0.0.0 --port 30000
```

4. Record startup logs, first token output, and `python3 -m sglang.check_env`.
5. If it fails, capture whether the failure is allowlist, missing kernel,
   group-size, attention backend, or LDS-related.

## Unverified items

- Real W7900D execution, ROCm version, exact torch wheel.
- Docker Hub ROCm base image tags.
- gfx1100 GPTQ Triton correctness and performance.
- AOT sgl-kernel gfx1100 build.
