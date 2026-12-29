#!/usr/bin/env python3
"""Minimal launcher for the trimmed DeepSeek-V4.1-Flash-1214 (strata-dsv41) Python API server.

Exposes OpenAI Chat Completions (/v1/chat/completions), OpenAI Responses (/v1/responses),
Anthropic Messages (/v1/messages), DSML tool calls, Vision, /health, and /v1/telemetry.

Examples:
  # Smoke test API endpoints without model weights or GPU:
  python serve_ds41.py --mock --port 8080

  # Launch with real model on Windows 11 (auto-detects build-win11/Release/strata-dsv41.exe):
  python serve_ds41.py --model D:\\models\\DeepSeek-V4.1-Flash-IQ1_S.gguf \\
      --engram D:\\models\\engram-IQ4_NL.gguf \\
      --dspark D:\\models\\dspark-3.gguf \\
      --mmproj D:\\models\\mmproj-Q8_0.gguf

  # Inspect generated strata-dsv41 config without starting:
  python serve_ds41.py --model D:\\models\\ds41.gguf --dry-run
"""
from __future__ import annotations

import argparse
import json
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent
TERMINAL_DIR = ROOT / "terminal"
TOOLS_DIR = TERMINAL_DIR / "tools"


def detect_default_exe() -> Path | None:
    candidates = [
        ROOT / "build-win11" / "Release" / "strata-dsv41.exe",
        ROOT / "build-win11" / "strata-dsv41.exe",
        ROOT / "build-wsl2" / "strata-dsv41",
    ]
    for c in candidates:
        if c.is_file():
            return c
    return None


def build_config(args: argparse.Namespace) -> dict:
    exe = Path(args.exe) if args.exe else detect_default_exe()
    exe_str = str(exe) if exe else ("build-win11\\Release\\strata-dsv41.exe" if os.name == "nt" else "build-wsl2/strata-dsv41")

    engine_args = ["--model", str(Path(args.model))]
    if args.engram:
        engine_args += ["--engram", str(Path(args.engram))]
    if args.dspark and args.dspark.lower() != "auto":
        engine_args += ["--dspark", args.dspark]
    if args.mmproj:
        engine_args += ["--mmproj", str(Path(args.mmproj)), "--vision-mode", args.vision_mode]
    if args.parallel and args.parallel > 1:
        engine_args += ["--parallel", str(args.parallel)]
    if args.extra_args:
        engine_args += args.extra_args

    cfg: dict = {
        "arch": "deepseek41",
        "model": args.model_alias,
        "exe": exe_str,
        "args": engine_args,
    }
    if args.api_key:
        cfg["api_key"] = args.api_key
    return cfg


def main() -> int:
    ap = argparse.ArgumentParser(description="Launch trimmed DS41 OpenAI/Anthropic Python API server.")
    ap.add_argument("--mock", action="store_true", help="Run with MockEngine (no GPU or model weights required).")
    ap.add_argument("--exe", default="", help="Path to strata-dsv41 executable (auto-detected if omitted).")
    ap.add_argument("--model", default="", help="Path to DS41 GGUF file or model directory.")
    ap.add_argument("--model-alias", default="deepseek-v4.1-flash-1214", help="Model name exposed over HTTP API.")
    ap.add_argument("--engram", default="", help="Optional path to Engram table (IQ4_NL GGUF / Q8_0 GGUF / safetensors).")
    ap.add_argument("--dspark", default="auto", help="DSpark-3 drafter path, 'auto', 'on', or 'off'.")
    ap.add_argument("--mmproj", default="", help="Optional Vision mmproj GGUF path.")
    ap.add_argument("--vision-mode", default="gpu", choices=["auto", "gpu", "cpu"],
                    help="Vision tower placement (4090D 24 GB defaults to 'gpu').")
    ap.add_argument("--parallel", type=int, default=1, help="Concurrent conversation slots (1..8).")
    ap.add_argument("--host", default="127.0.0.1", help="Bind address (keep 127.0.0.1 unless LAN access is intended).")
    ap.add_argument("--port", type=int, default=8080, help="HTTP listen port.")
    ap.add_argument("--api-key", default="", help="Optional API key (defaults to STRATA_API_KEY env var if set).")
    ap.add_argument("--config-out", default=str(ROOT / "strata-dsv41.json"), help="Path to write generated run config JSON.")
    ap.add_argument("--dry-run", action="store_true", help="Print generated config and server command without starting.")
    ap.add_argument("extra_args", nargs="*", help="Extra flags forwarded directly to strata-dsv41 (use after '--').")
    args = ap.parse_args()

    if not args.api_key:
        args.api_key = os.environ.get("STRATA_API_KEY", "")

    env = os.environ.copy()
    existing_pp = env.get("PYTHONPATH", "")
    pp_parts = [str(TERMINAL_DIR), str(TOOLS_DIR)]
    if existing_pp:
        pp_parts.append(existing_pp)
    env["PYTHONPATH"] = os.pathsep.join(pp_parts)

    server_py = TERMINAL_DIR / "serve" / "server.py"
    if not server_py.is_file():
        print(f"Error: server script not found at {server_py}", file=sys.stderr)
        return 1

    if args.mock:
        cmd = [
            sys.executable, str(server_py),
            "--engine", "mock",
            "--host", args.host,
            "--port", str(args.port),
        ]
        if args.dry_run:
            print("DRY-RUN CMD:", " ".join(cmd))
            return 0
        print(f"Starting Mock DS41 API server on http://{args.host}:{args.port}")
        return subprocess.call(cmd, env=env)

    if not args.model:
        ap.error("--model is required unless --mock is specified.")

    cfg = build_config(args)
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

    Path(args.config_out).write_text(json.dumps(cfg, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    exe_p = Path(cfg["exe"])
    if not exe_p.is_file():
        print(f"Warning: executable not found yet at {exe_p}. Run build_win11_4090d.ps1 or build_wsl2_4090d.sh first.", file=sys.stderr)
        return 2

    print(f"Wrote {args.config_out}")
    print(f"Starting DS41 API server on http://{args.host}:{args.port}")
    return subprocess.call(cmd, env=env)


if __name__ == "__main__":
    raise SystemExit(main())
