#!/usr/bin/env python3
"""
Full N_r × N_s sweep for FPHC, Prism-H, Prism-K.
N_r ∈ {8, 16, 32, 64, 128, 256}
N_s ∈ {2^8, …, 2^14}
Results stored in results/nr_sweep_results.json
"""
import subprocess, json, os, sys, time, math

# ── paths ───────────────────────────────────────────────────────────────────
ROOT_DIR   = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD_DIR  = os.path.join(ROOT_DIR, "build")
FPHC_DIR   = os.path.join(ROOT_DIR, "fphc_python")
RESULT_DIR = os.path.join(ROOT_DIR, "results")
os.makedirs(RESULT_DIR, exist_ok=True)

BIN_H = os.path.join(BUILD_DIR, "prism_hnsw")
BIN_K = os.path.join(BUILD_DIR, "prism_kmeans")
FPHC_BENCH = os.path.join(FPHC_DIR, "fphc_bench.py")

# ── sweep parameters ─────────────────────────────────────────────────────────
NR_VALUES  = [8, 16, 32, 64, 128, 256]
NS_VALUES  = [2**k for k in range(8, 15)]   # 256 … 16384
DIM        = 128
EF_SEARCH  = 100
T_PROBE    = 2
RING_DIM   = 131072
BATCH_SIZE = RING_DIM // 2                   # 65536
COMP_CUTOFF_S = 1000.0                        # mark "--" if T_S > 1000 s

def kmeans_K(N_s):
    return max(8, math.ceil(N_s / 256))

# ── helpers ──────────────────────────────────────────────────────────────────
def run(cmd, cwd=None, timeout=3600):
    try:
        r = subprocess.run(cmd, capture_output=True, text=True,
                           timeout=timeout, cwd=cwd)
        return r.stdout + r.stderr, r.returncode
    except subprocess.TimeoutExpired:
        return "TIMEOUT", -1

def parse_scheme_c(out, variant):
    import re
    def g(pat, s, cast=float):
        m = re.search(pat, s)
        return cast(m.group(1)) if m else None
    return {
        "t_s_offline_ms":  g(r"Sender offline.*?(\d+\.\d+)\s*ms", out),
        "t_r_keygen_ms":   g(r"Receiver keygen.*?(\d+\.\d+)\s*ms", out),
        "t_r_routing_ms":  g(r"Receiver routing.*?(\d+\.\d+)\s*ms", out),
        "t_r_encrypt_ms":  g(r"Receiver encrypt.*?(\d+\.\d+)\s*ms", out),
        "t_s_online_ms":   g(r"Sender online.*?(\d+\.\d+)\s*ms", out),
        "t_r_decrypt_ms":  g(r"Receiver decrypt.*?(\d+\.\d+)\s*ms", out),
        "comm_offline_mb": g(r"Offline comm.*?(\d+\.\d+)\s*MB", out),
        "comm_rtos_mb":    g(r"Comm R->S.*?(\d+\.\d+)\s*MB", out),
        "comm_stor_mb":    g(r"Comm S->R.*?(\d+\.\d+)\s*MB", out),
        "recall":          g(r"Recall.*?(\d+\.\d+)", out),
        "correct":         "YES" if "Correct:              YES" in out else "NO",
        "rc":              0,
    }

def parse_fphc(out):
    for line in out.splitlines():
        if line.startswith("FPHC_JSON:"):
            return json.loads(line[len("FPHC_JSON:"):])
    return None

# ── load existing results ────────────────────────────────────────────────────
RESULT_FILE = os.path.join(RESULT_DIR, "nr_sweep_results.json")
if os.path.exists(RESULT_FILE):
    with open(RESULT_FILE) as f:
        results = json.load(f)
else:
    results = {}

def save():
    with open(RESULT_FILE, "w") as f:
        json.dump(results, f, indent=2)

# ── main sweep ───────────────────────────────────────────────────────────────
total = len(NR_VALUES) * len(NS_VALUES) * 3
done  = 0

for N_r in NR_VALUES:
    for N_s in NS_VALUES:
        key = f"Nr{N_r}_Ns{N_s}"
        if key not in results:
            results[key] = {}

        # ── FPHC ──────────────────────────────────────────────────────────
        if "FPHC" not in results[key]:
            done += 1
            # constraint check
            if (N_r * N_s) % BATCH_SIZE != 0:
                results[key]["FPHC"] = {"status": "constraint_violated"}
                print(f"[{done}/{total}] FPHC Nr={N_r} Ns={N_s}: constraint violated")
            else:
                iter_sign = N_r * N_s // BATCH_SIZE
                # pre-estimate: T_S ~ iter_sign * 55.3 s (from N_r=32, N_s=2048 baseline)
                est_ts = iter_sign * 55.3
                if est_ts > COMP_CUTOFF_S:
                    results[key]["FPHC"] = {
                        "status": "estimated_over_cutoff",
                        "est_ts_s": round(est_ts, 1)
                    }
                    print(f"[{done}/{total}] FPHC Nr={N_r} Ns={N_s}: estimated {est_ts:.0f}s > {COMP_CUTOFF_S}s, skip")
                else:
                    print(f"[{done}/{total}] FPHC Nr={N_r} Ns={N_s} (iter_sign={iter_sign}, est {est_ts:.0f}s) ...",
                          end=" ", flush=True)
                    t0 = time.time()
                    out, rc = run(
                        [sys.executable, FPHC_BENCH,
                         str(N_s), str(DIM), str(N_r)],
                        cwd=FPHC_DIR, timeout=1800
                    )
                    elapsed = time.time() - t0
                    if out == "TIMEOUT":
                        results[key]["FPHC"] = {"status": "timeout"}
                        print(f"TIMEOUT ({elapsed:.0f}s)")
                    else:
                        parsed = parse_fphc(out)
                        if parsed:
                            # actual cutoff check on T_S online
                            ts_s = parsed.get("t_s_online_ms", 0) / 1000
                            if ts_s > COMP_CUTOFF_S:
                                parsed["status"] = "over_cutoff"
                            results[key]["FPHC"] = parsed
                            print(f"done T_S={ts_s:.1f}s ({elapsed:.0f}s wall)")
                        else:
                            results[key]["FPHC"] = {"status": "parse_error", "output": out[:400]}
                            print(f"parse error")
            save()
        else:
            done += 1

        # ── Prism-H ───────────────────────────────────────────────────────
        if "Prism-H" not in results[key]:
            done += 1
            K = kmeans_K(N_s)
            print(f"[{done}/{total}] Prism-H Nr={N_r} Ns={N_s} ef={EF_SEARCH} ...",
                  end=" ", flush=True)
            t0 = time.time()
            out, rc = run(
                [BIN_H, str(DIM), str(N_s), str(EF_SEARCH), str(N_r)],
                cwd=BUILD_DIR
            )
            elapsed = time.time() - t0
            parsed = parse_scheme_c(out, "hnsw")
            parsed["rc"] = rc
            results[key]["Prism-H"] = parsed
            ts = (parsed.get("t_s_online_ms") or 0) / 1000
            print(f"done T_S={ts:.1f}s ({elapsed:.0f}s wall) correct={parsed.get('correct','?')}")
            save()
        else:
            done += 1

        # ── Prism-K ───────────────────────────────────────────────────────
        if "Prism-K" not in results[key]:
            done += 1
            K = kmeans_K(N_s)
            print(f"[{done}/{total}] Prism-K Nr={N_r} Ns={N_s} K={K} T={T_PROBE} ...",
                  end=" ", flush=True)
            t0 = time.time()
            out, rc = run(
                [BIN_K, str(DIM), str(N_s), str(K), str(T_PROBE), str(N_r)],
                cwd=BUILD_DIR
            )
            elapsed = time.time() - t0
            parsed = parse_scheme_c(out, "kmeans")
            parsed["rc"] = rc
            results[key]["Prism-K"] = parsed
            ts = (parsed.get("t_s_online_ms") or 0) / 1000
            print(f"done T_S={ts:.1f}s ({elapsed:.0f}s wall) correct={parsed.get('correct','?')}")
            save()
        else:
            done += 1

print("\n=== Sweep complete ===")
print(f"Results saved to {RESULT_FILE}")
