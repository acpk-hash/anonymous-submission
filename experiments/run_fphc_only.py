#!/usr/bin/env python3
"""
run_fphc_only.py  —  Run FPHC experiments for valid N_s values and update
                     exp_results.json with results.

Also re-runs Prism-H (ef=100) and Prism-K (T=2) for better recall.
"""

import subprocess
import os
import re
import sys
import json
import math
from datetime import datetime
from pathlib import Path

BASE_DIR   = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD_DIR  = os.path.join(BASE_DIR, "build")
FPHC_DIR   = os.path.join(BASE_DIR, "fphc_python")
RESULT_DIR = os.path.join(BASE_DIR, "results")
LOG_DIR    = os.path.join(RESULT_DIR, "logs")
os.makedirs(LOG_DIR, exist_ok=True)

DIM     = 128
N_R     = 32
RING_DIM = 131072
BATCH_SIZE = RING_DIM >> 1
SENDER_SIZES = [256, 512, 1024, 2048, 4096, 8192, 16384]


def run_cmd(cmd, cwd, log_file, timeout=1800):
    print(f"\n[RUN] {' '.join(cmd)}", flush=True)
    lines = []
    rc = -2
    try:
        with open(log_file, 'w') as flog:
            flog.write(f"# CMD: {' '.join(cmd)}\n# START: {datetime.now()}\n\n")
            proc = subprocess.Popen(
                cmd, cwd=cwd,
                stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                text=True, bufsize=1
            )
            for line in proc.stdout:
                sys.stdout.write(line); sys.stdout.flush()
                flog.write(line); lines.append(line)
            proc.wait(timeout=timeout)
            rc = proc.returncode
            flog.write(f"\n# END: {datetime.now()}  RC={rc}\n")
    except subprocess.TimeoutExpired:
        proc.kill()
        rc = -1
    return ''.join(lines), rc


def flt(text, pattern):
    m = re.search(pattern, text)
    return float(m.group(1)) if m else None


def parse_fphc_output(out):
    for line in reversed(out.strip().split('\n')):
        line = line.strip()
        if line.startswith('FPHC_JSON:'):
            try:
                return json.loads(line[len('FPHC_JSON:'):])
            except json.JSONDecodeError:
                pass
    return {}


def parse_scheme_c(out, variant):
    r = {}
    if variant == 'hnsw':
        r['t_s_offline_ms'] = flt(out, r'HNSW build time:\s+([\d.]+)')
    else:
        r['t_s_offline_ms'] = flt(out, r'K-means build time:\s+([\d.]+)')
    r['t_r_keygen_ms']     = flt(out, r'Receiver keygen:\s+([\d.]+)')
    r['t_r_routing_ms']    = flt(out, r'Receiver routing:\s+([\d.]+)')
    r['t_r_encrypt_ms']    = flt(out, r'Receiver encrypt:\s+([\d.]+)')
    r['t_s_online_ms']     = flt(out, r'Sender online:\s+([\d.]+)')
    r['t_r_decrypt_ms']    = flt(out, r'Receiver decrypt:\s+([\d.]+)')
    r['t_total_online_ms'] = flt(out, r'Total online:\s+([\d.]+)')
    off_kb                 = flt(out, r'Comm offline[^:]*:\s+([\d.]+)\s+KB')
    r['comm_offline_mb']   = off_kb / 1024.0 if off_kb else 0.0
    r['comm_rtos_mb']      = flt(out, r'Comm R.S[^:]*:\s+([\d.]+)\s+MB') or 0.0
    r['comm_stor_mb']      = flt(out, r'Comm S.R[^:]*:\s+([\d.]+)\s+MB') or 0.0
    r['recall']            = flt(out, r'Recall:\s+([\d.]+)')
    r['correct']           = ('YES' if 'Correct:              YES' in out
                              else 'NO' if 'Correct:              NO' in out
                              else 'unknown')
    return r


def kmeans_K(N_s):
    return max(8, math.ceil(N_s / 256))


def main():
    # Load existing results
    json_path = f"{RESULT_DIR}/exp_results.json"
    with open(json_path) as f:
        all_results = json.load(f)
    # JSON keys are strings
    all_results = {int(k): v for k, v in all_results.items()}

    print("=" * 60)
    print("  Step 1: Running FPHC for valid N_s values")
    print("=" * 60, flush=True)

    fphc_ns_list = [N_s for N_s in SENDER_SIZES if (N_R * N_s) % BATCH_SIZE == 0]
    print(f"  Valid FPHC N_s: {fphc_ns_list}", flush=True)

    for N_s in fphc_ns_list:
        log_f = f"{LOG_DIR}/exp_fphc_{N_s}_v2.log"
        out_f, rc_f = run_cmd(
            ['python3', 'fphc_bench.py', str(N_s), str(DIM)],
            FPHC_DIR, log_f, timeout=1800
        )
        r_f = parse_fphc_output(out_f)
        if r_f:
            r_f['rc'] = rc_f
            all_results.setdefault(N_s, {})['FPHC'] = r_f
            print(f"  [FPHC N_s={N_s}] comm={r_f.get('comm_total_gb',0):.3f}GB "
                  f"s_online={r_f.get('t_s_online_ms',0)/1000:.1f}s "
                  f"correct={r_f.get('correct','?')}", flush=True)
        else:
            print(f"  [FPHC N_s={N_s}] FAILED (rc={rc_f})", flush=True)

    print("\n" + "=" * 60)
    print("  Step 2: Re-run Prism-H (ef=100) for better recall")
    print("=" * 60, flush=True)

    for N_s in SENDER_SIZES:
        log_h = f"{LOG_DIR}/exp_prism_h_{N_s}_ef100.log"
        out_h, rc_h = run_cmd(
            [f"{BUILD_DIR}/prism_hnsw", str(DIM), str(N_s), '100'],
            BUILD_DIR, log_h, timeout=600
        )
        if rc_h == 0:
            r_h = parse_scheme_c(out_h, 'hnsw')
            r_h['rc'] = rc_h
            all_results.setdefault(N_s, {})['Prism-H'] = r_h
            print(f"  [Prism-H N_s={N_s}] s_online={r_h.get('t_s_online_ms',0)/1000:.1f}s "
                  f"recall={r_h.get('recall','?')} correct={r_h.get('correct','?')}", flush=True)
        else:
            print(f"  [Prism-H N_s={N_s}] FAILED (rc={rc_h})", flush=True)

    print("\n" + "=" * 60)
    print("  Step 3: Re-run Prism-K (T=2) for better recall")
    print("=" * 60, flush=True)

    for N_s in SENDER_SIZES:
        K = kmeans_K(N_s)
        log_k = f"{LOG_DIR}/exp_prism_k_{N_s}_T2.log"
        out_k, rc_k = run_cmd(
            [f"{BUILD_DIR}/prism_kmeans", str(DIM), str(N_s), str(K), '2'],
            BUILD_DIR, log_k, timeout=600
        )
        if rc_k == 0:
            r_k = parse_scheme_c(out_k, 'kmeans')
            r_k['rc'] = rc_k
            all_results.setdefault(N_s, {})['Prism-K'] = r_k
            print(f"  [Prism-K N_s={N_s}] s_online={r_k.get('t_s_online_ms',0)/1000:.1f}s "
                  f"recall={r_k.get('recall','?')} correct={r_k.get('correct','?')}", flush=True)
        else:
            print(f"  [Prism-K N_s={N_s}] FAILED (rc={rc_k})", flush=True)

    # Save updated results
    # Convert keys back to strings for JSON
    all_results_str = {str(k): v for k, v in all_results.items()}
    with open(json_path, 'w') as jf:
        json.dump(all_results_str, jf, indent=2, default=str)
    print(f"\n[✓] Updated results saved to {json_path}", flush=True)

    # Print summary
    print("\n" + "=" * 60)
    print("  UPDATED SUMMARY")
    print("=" * 60)
    for N_s in SENDER_SIZES:
        for proto in ['FPHC', 'Prism-H', 'Prism-K']:
            d = all_results.get(N_s, {}).get(proto, {})
            if 'error' in d:
                print(f"  N_s={N_s} {proto:>10}: ERROR={d['error']}")
            else:
                comm_mb = (d.get('comm_rtos_mb', 0) + d.get('comm_stor_mb', 0) +
                           d.get('comm_offline_mb', 0))
                comm_gb = (comm_mb / 1024 + d.get('comm_rtos_gb', 0) +
                           d.get('comm_stor_gb', 0))
                t_s = d.get('t_s_online_ms', 0) / 1000
                co  = d.get('correct', '?')
                rc  = d.get('recall', '?')
                print(f"  N_s={N_s} {proto:>10}: comm={comm_gb:.3f}GB "
                      f"s_online={t_s:.1f}s recall={rc} correct={co}")


if __name__ == '__main__':
    main()
