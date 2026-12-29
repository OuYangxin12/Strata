#!/usr/bin/env python3
"""Minimal launcher for the trimmed Qwen3.8-Flash-Next Python API server.

Auto-prepares native pack (`terminal/tools/iq_pack.py`) and optional MTP runtime
(`terminal/tools/mtp_rt.py`) on first run, configures `strata` + optional `strata-vision`,
and launches `terminal/serve/server.py` (OpenAI /v1/chat/completions, /v1/responses,
Anthropic /v1/messages, Vision, /health, and /v1/telemetry).

Examples:
  # Smoke test API endpoints without model weights or GPU:
  python serve_qwen38.py --mock --port 8080

  # Preview generated strata-qwen38.json and command:
  python serve_qwen38.py --model D:\\models\\Qwen3.8-Flash-Next-IQ2_XS-00001-of-00002.gguf --dry-run

  # Launch with real model on Windows 11 (auto-runs iq_pack.py once if pack dir is missing):
  python serve_qwen38.py --model D:\\models\\Qwen3.8-Flash-Next-IQ2_XS-00001-of-00002.gguf ^
      --mtp D:\\models\\mtp\\rt ^
      --mmproj D:\\models\\mmproj-Qwen3.8-Flash-Next-BF16.gguf ^
      --port 8080
"""
from __future__ import annotations

import argparse
import json
import os
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent
TERMINAL_DIR = ROOT / "terminal"
TOOLS_DIR = TERMINAL_DIR / "tools"
DATA_DIR = TERMINAL_DIR / "data"

SHARD_RE = re.compile(r"^(.*)-(\d{5})-of-(\d{5})\.gguf$", re.IGNORECASE)


def detect_default_exe() -> Path | None:
    candidates = [
        ROOT / "build-win11" / "Release" / "strata.exe",
        ROOT / "build-win11" / "strata.exe",
        ROOT / "build-wsl2" / "strata",
    ]
    for c in candidates:
        if c.is_file():
            return c
    return None


def detect_default_vision_exe() -> Path | None:
    candidates = [
        ROOT / "build-win11-vision" / "Release" / "strata-vision.exe",
        ROOT / "build-win11-vision" / "strata-vision.exe",
        ROOT / "build-wsl2-vision" / "strata-vision",
    ]
    for c in candidates:
        if c.is_file():
            return c
    return None


def detect_ple_gguf(model_path: Path) -> Path | None:
    m = SHARD_RE.match(model_path.name)
    if not m:
        return None
    prefix, _idx, total_s = m.group(1), int(m.group(2)), m.group(3)
    total = int(total_s)
    if total <= 1:
        return None
    # Standard ISTA-DASLab Qwen3.8-Flash-Next packs keep the 29 GB PLE lookup table in the last shard.
    last_shard = model_path.parent / f"{prefix}-{total:05d}-of-{total_s}.gguf"
    return last_shard


def default_pack_dir(model_path: Path) -> Path:
    stem = model_path.stem
    m = SHARD_RE.match(model_path.name)
    if m:
        stem = m.group(1)
    safe = re.sub(r"[^a-zA-Z0-9._-]+", "_", stem).strip("_").lower() or "qwen38"
    return ROOT / "packs" / safe


def build_env() -> dict[str, str]:
    env = os.environ.copy()
    existing_pp = env.get("PYTHONPATH", "")
    parts = [str(TERMINAL_DIR), str(TOOLS_DIR)]
    if existing_pp:
        parts.append(existing_pp)
    env["PYTHONPATH"] = os.pathsep.join(parts)
    return env


def ensure_pack(model_path: Path, pack_dir: Path, env: dict[str, str]) -> None:
    if (pack_dir / "index.txt").is_file() and (pack_dir / "tokenizer").is_dir():
        return
    iq_pack = TOOLS_DIR / "iq_pack.py"
    if not iq_pack.is_file():
        raise FileNotFoundError(f"iq_pack.py not found at {iq_pack}")
    pack_dir.mkdir(parents=True, exist_ok=True)
    cmd = [sys.executable, str(iq_pack), "--gguf", str(model_path), "--out", str(pack_dir)]
    print("Preparing native pack:", " ".join(cmd), flush=True)
    rc = subprocess.call(cmd, env=env)
    if rc != 0:
        raise RuntimeError(f"iq_pack.py failed with exit code {rc}")


def ensure_mtp_rt(mtp_gguf: Path, mtp_out: Path, env: dict[str, str]) -> None:
    if (mtp_out / "dense.txt").is_file():
        return
    mtp_rt = TOOLS_DIR / "mtp_rt.py"
    if not mtp_rt.is_file():
        raise FileNotFoundError(f"mtp_rt.py not found at {mtp_rt}")
    mtp_out.mkdir(parents=True, exist_ok=True)
    cmd = [sys.executable, str(mtp_rt), "--gguf", str(mtp_gguf), "--out", str(mtp_out)]
    print("Preparing MTP runtime:", " ".join(cmd), flush=True)
    rc = subprocess.call(cmd, env=env)
    if rc != 0:
        raise RuntimeError(f"mtp_rt.py failed with exit code {rc}")


def build_config(args: argparse.Namespace, model_path: Path, pack_dir: Path, mtp_dir: Path | None) -> dict:
    exe = Path(args.exe) if args.exe else detect_default_exe()
    exe_str = str(exe) if exe else ("build-win11\\Release\\strata.exe" if os.name == "nt" else "build-wsl2/strata")

    profile = Path(args.profile) if args.profile else (
        DATA_DIR / ("expert-profile-coder.bin" if args.coder else "expert-profile.bin")
    )

    ple_path = Path(args.ple_gguf) if args.ple_gguf else detect_ple_gguf(model_path)

    engine_args = [
        "--pack", str(pack_dir),
        "--native", str(model_path),
    ]
    if ple_path is not None:
        engine_args += ["--ple-gguf", str(ple_path)]
    engine_args += [
        "--expert-profile", str(profile),
        "--expert-cache", "auto",
        "--prefill", args.prefill,
        "--spec", str(args.spec),
        "--spec-min-p", str(args.spec_min_p),
        "--max-context", str(args.max_context),
        "--kv", args.kv,
    ]
    if mtp_dir is not None:
        engine_args += ["--mtp", str(mtp_dir)]
    if args.extra_args:
        engine_args += args.extra_args

    cfg: dict = {
        "exe": exe_str,
        "args": engine_args,
        "cwd": str(ROOT),
        "tokenizer": str(pack_dir / "tokenizer"),
        "model_name": args.model_alias,
        "port": args.port,
    }
    if args.mmproj:
        vis_exe = Path(args.vision_exe) if args.vision_exe else detect_default_vision_exe()
        vis_exe_str = str(vis_exe) if vis_exe else (
            "build-win11-vision\\Release\\strata-vision.exe" if os.name == "nt" else "build-wsl2-vision/strata-vision"
        )
        cfg["vision"] = {
            "exe": vis_exe_str,
            "mmproj": str(Path(args.mmproj)),
            "model": str(model_path),
            "gpu": args.vision_mode == "gpu",
        }
        if "--vision" not in cfg["args"]:
            cfg["args"].append("--vision")
    if args.api_key:
        cfg["api_key"] = args.api_key
    return cfg


def main() -> int:
    ap = argparse.ArgumentParser(description="Launch trimmed Qwen3.8-Flash-Next OpenAI/Anthropic Python API server.")
    ap.add_argument("--mock", action="store_true", help="Run with MockEngine (no GPU or model weights required).")
    ap.add_argument("--exe", default="", help="Path to strata executable (auto-detected if omitted).")
    ap.add_argument("--vision-exe", default="", help="Path to strata-vision executable (auto-detected if omitted).")
    ap.add_argument("--model", default="", help="Path to Qwen3.8-Flash-Next shard 1 GGUF.")
    ap.add_argument("--ple-gguf", default="", help="Path to PLE lookup shard (auto-detects last shard if omitted).")
    ap.add_argument("--pack", default="", help="Output/existing native pack folder (defaults to packs/<model>).")
    ap.add_argument("--prepare-only", action="store_true", help="Only run iq_pack.py / mtp_rt.py and write config.")
    ap.add_argument("--coder", action="store_true", help="Use expert-profile-coder.bin (for Coder IQ1_M pack).")
    ap.add_argument("--profile", default="", help="Override expert profile .bin path.")
    ap.add_argument("--mtp", default="", help="Path to prepared MTP runtime directory (containing dense.txt).")
    ap.add_argument("--mtp-gguf", default="", help="Optional MTP GGUF; auto-runs mtp_rt.py into packs/mtp-rt.")
    ap.add_argument("--mmproj", default="", help="Optional Qwen3.8 vision projector GGUF path.")
    ap.add_argument("--vision-mode", default="gpu", choices=["gpu", "cpu"],
                    help="Vision tower placement (4090D 24 GB defaults to 'gpu').")
    ap.add_argument("--model-alias", default="qwen3.8-flash-next", help="Model name exposed over HTTP API.")
    ap.add_argument("--max-context", type=int, default=131072, help="Context length (4090D + 64 GB default: 131072).")
    ap.add_argument("--kv", default="int8", choices=["fp16", "int8", "q4_0"], help="KV cache precision.")
    ap.add_argument("--prefill", default="auto", help="Prefill chunk size (default: auto).")
    ap.add_argument("--spec", type=int, default=4, help="Speculative decoding window depth.")
    ap.add_argument("--spec-min-p", type=float, default=0.5, help="Draft confidence threshold.")
    ap.add_argument("--host", default="127.0.0.1", help="Bind address (keep 127.0.0.1 unless LAN access is intended).")
    ap.add_argument("--port", type=int, default=8080, help="HTTP listen port.")
    ap.add_argument("--api-key", default="", help="Optional API key (defaults to STRATA_API_KEY env var if set).")
    ap.add_argument("--config-out", default=str(ROOT / "strata-qwen38.json"), help="Path to write run config JSON.")
    ap.add_argument("--dry-run", action="store_true", help="Print generated config and server command without writing.")
    ap.add_argument("extra_args", nargs="*", help="Extra flags forwarded to strata (use after '--').")
    args = ap.parse_args()

    if not args.api_key:
        args.api_key = os.environ.get("STRATA_API_KEY", "")

    env = build_env()
    server_py = TERMINAL_DIR / "serve" / "server.py"
    if not server_py.is_file():
        print(f"Error: server script not found at {server_py}", file=sys.stderr)
        return 1

    if args.mock:
        cmd = [sys.executable, str(server_py), "--engine", "mock", "--host", args.host, "--port", str(args.port)]
        if args.dry_run:
            print("DRY-RUN CMD:", " ".join(cmd))
            return 0
        print(f"Starting Mock Qwen3.8 API server on http://{args.host}:{args.port}")
        return subprocess.call(cmd, env=env)

    if not args.model:
        ap.error("--model is required unless --mock is specified.")

    model_path = Path(args.model)
    pack_dir = Path(args.pack) if args.pack else default_pack_dir(model_path)

    mtp_dir: Path | None = Path(args.mtp) if args.mtp else None
    if args.mtp_gguf and mtp_dir is None:
        mtp_dir = ROOT / "packs" / "mtp-rt"

    cfg = build_config(args, model_path, pack_dir, mtp_dir)
    cmd = [
        sys.executable, str(server_py),
        "--engine", "strata",
        "--config", args.config_out,
        "--host", args.host,
        "--port", str(args.port),
    ]
    if args.dry_run:
        print("DRY-RUN CONFIG:")
        print(json.dumps(cfg, ensure_ascii=False, indent=2))
        print("DRY-RUN CMD:", " ".join(cmd))
        return 0

    if not model_path.is_file():
        print(f"Error: model file not found: {model_path}", file=sys.stderr)
        return 2

    ensure_pack(model_path, pack_dir, env)
    if args.mtp_gguf:
        assert mtp_dir is not None
        ensure_mtp_rt(Path(args.mtp_gguf), mtp_dir, env)

    Path(args.config_out).write_text(json.dumps(cfg, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(f"Wrote {args.config_out}")
    if args.prepare_only:
        return 0

    exe_p = Path(cfg["exe"])
    if not exe_p.is_file():
        print(f"Warning: executable not found yet at {exe_p}. Run build_win11_4090d.ps1 or build_wsl2_4090d.sh first.", file=sys.stderr)
        return 2

    print(f"Starting Qwen3.8-Flash-Next API server on http://{args.host}:{args.port}")
    return subprocess.call(cmd, env=env)


if __name__ == "__main__":
    raise SystemExit(main())
