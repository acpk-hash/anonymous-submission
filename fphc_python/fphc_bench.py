#!/usr/bin/env python3
"""
fphc_bench.py  —  FPHC benchmark with configurable N_s

Usage:  python3 fphc_bench.py <N_s> [dim]
Output: JSON on stdout (look for line starting with '{'), progress to stderr

Constraint (N_R=32, ring_dim=131072):
    N_R * N_s must be divisible by ring_dim/2 = 65536
    => N_s must be a multiple of 2048
    Valid in our range: 2048, 4096, 8192, 16384
"""

import sys
import os
import time
import math
import json

# ── Working directory: FPHC dir (for receiver_set.txt / sender_set.txt) ──────
FPHC_DIR = os.path.dirname(os.path.abspath(__file__))
os.chdir(FPHC_DIR)
sys.path.insert(0, FPHC_DIR)

import Construction
import Sender
import Receiver
from openfhe import *
import numpy as np


def bench(dim: int = 128, N_r: int = 32, N_s: int = 2048) -> dict:
    ring_dim   = 131072
    batch_size = ring_dim >> 1  # 65536

    # ── Divisibility constraint check ────────────────────────────────────────
    if (N_r * N_s) % batch_size != 0:
        err = (f"N_r*N_s = {N_r}*{N_s} = {N_r*N_s} is not divisible by "
               f"ring_dim/2 = {batch_size}")
        print(f"[FPHC] SKIP: {err}", file=sys.stderr)
        return {"error": err, "N_r": N_r, "N_s": N_s, "dim": dim}

    # ── FHE parameters ───────────────────────────────────────────────────────
    alpha          = 66
    epsilon        = 2.0 ** (-16)
    mult_depth     = 41
    scale_mod_size = 59

    tbl = [(512, 0.17), (256, 0.23), (128, 0.31), (64, 0.45), (32, 0.60)]
    threshold = 0.78
    for cutoff, t in tbl:
        if dim >= cutoff:
            threshold = t
            break

    print(f"[FPHC] START  N_r={N_r} N_s={N_s} dim={dim} "
          f"threshold={threshold} alpha={alpha} multDepth={mult_depth}",
          file=sys.stderr, flush=True)

    # ── Data generation ──────────────────────────────────────────────────────
    Construction.make_data_sample(dim, N_r, N_s)
    recv_list, snd_list, sz_r, sz_s, iter_sign = \
        Construction.open_set(dim, ring_dim)

    iter_r = ring_dim // (sz_r << 1)
    iter_s = ring_dim // ((sz_s << 1) // iter_sign)
    ct_t   = (1 << 9) * iter_sign
    # NOTE: scale_mod_size - (alpha - 1) = 59 - 65 = -6 < 0, so use float 2**x not bit-shift
    acc    = (2 ** (scale_mod_size - (alpha - 1))) * iter_sign
    print(f"[FPHC]   iter_sign={iter_sign}  iter_r={iter_r}  iter_s={iter_s}",
          file=sys.stderr, flush=True)

    # ── Phase 1: Receiver KeyGen (offline) ───────────────────────────────────
    print("[FPHC] Phase 1: Receiver KeyGen ...", file=sys.stderr, flush=True)
    t0 = time.time()
    cc, keys = Receiver.make_fhe_para(
        EXEC_EVALUATION, mult_depth, scale_mod_size, batch_size, ring_dim)
    t_r_keygen_ms = (time.time() - t0) * 1000
    print(f"[FPHC]   KeyGen: {t_r_keygen_ms:.1f} ms", file=sys.stderr, flush=True)

    # ── Phase 2: Sender offline — encode plaintexts ──────────────────────────
    print("[FPHC] Phase 2: Sender make plaintexts ...", file=sys.stderr, flush=True)
    t0 = time.time()
    sender_ptx = Sender.sender_make_plaintext(
        cc, snd_list, dim, iter_s, iter_sign)
    t_s_offline_ms = (time.time() - t0) * 1000
    print(f"[FPHC]   S offline: {t_s_offline_ms:.1f} ms", file=sys.stderr, flush=True)

    # ── Phase 3: Receiver encrypts query (online) ────────────────────────────
    print("[FPHC] Phase 3: Receiver encrypt query ...", file=sys.stderr, flush=True)
    t0 = time.time()
    recv_enc = [
        cc.Encrypt(keys.publicKey,
                   cc.MakeCKKSPackedPlaintext(recv_list[i] * iter_r))
        for i in range(dim)
    ]
    t_r_encrypt_ms = (time.time() - t0) * 1000
    print(f"[FPHC]   R encrypt: {t_r_encrypt_ms:.1f} ms", file=sys.stderr, flush=True)

    # ── Phase 4: Sender online FHE computation ───────────────────────────────
    print("[FPHC] Phase 4: Sender online FHE ...", file=sys.stderr, flush=True)
    t0 = time.time()
    z = Sender.FPHC(cc, EXEC_EVALUATION, recv_enc, sender_ptx,
                    dim, ring_dim, scale_mod_size, alpha, epsilon,
                    threshold, iter_sign, ct_t, acc)
    t_s_online_ms = (time.time() - t0) * 1000
    print(f"[FPHC]   S online: {t_s_online_ms:.1f} ms", file=sys.stderr, flush=True)

    # ── Phase 5: Receiver decrypts result ────────────────────────────────────
    t0 = time.time()
    output = Receiver.decode_output(cc, keys.secretKey, z, ring_dim, sz_r)
    t_r_decrypt_ms = (time.time() - t0) * 1000
    print(f"[FPHC]   R decrypt: {t_r_decrypt_ms:.1f} ms", file=sys.stderr, flush=True)

    # ── Communication volume ─────────────────────────────────────────────────
    # From original formula in test_protocol.py:
    #   comm = ((logQ + scaleModSize*multDepth) * ringDim/8/2^30 * (dim+1) * 2)
    #        + (logQ * ringDim/8/2^30 * iter_sign * 2)
    # R→S: (dim+1) full-depth CTs (both polys), S→R: iter_sign result CTs
    logQ         = math.log2(9.066955176322703e+23)   # ~79.55 bits
    gb_per_poly  = ring_dim / 8 / (1 << 30)           # bytes → GB
    comm_rtos_gb = (logQ + scale_mod_size * mult_depth) * gb_per_poly * (dim + 1) * 2
    comm_stor_gb = logQ * gb_per_poly * iter_sign * 2
    comm_total_gb = comm_rtos_gb + comm_stor_gb

    # ── Correctness ──────────────────────────────────────────────────────────
    exact   = Construction.exact_fsi(recv_list, snd_list, iter_sign,
                                     dim, threshold, sz_s, sz_r)
    correct = (set(exact) == set(output))

    t_total_online_ms = t_r_encrypt_ms + t_s_online_ms + t_r_decrypt_ms

    result = {
        "protocol":           "FPHC",
        "N_r":                sz_r,
        "N_s":                sz_s,
        "dim":                dim,
        "iter_sign":          iter_sign,
        "t_r_keygen_ms":      round(t_r_keygen_ms,     2),
        "t_s_offline_ms":     round(t_s_offline_ms,    2),
        "t_r_encrypt_ms":     round(t_r_encrypt_ms,    2),
        "t_s_online_ms":      round(t_s_online_ms,     2),
        "t_r_decrypt_ms":     round(t_r_decrypt_ms,    2),
        "t_total_online_ms":  round(t_total_online_ms, 2),
        "comm_rtos_mb":       round(comm_rtos_gb * 1024, 2),
        "comm_stor_mb":       round(comm_stor_gb * 1024, 4),
        "comm_rtos_gb":       round(comm_rtos_gb,  4),
        "comm_stor_gb":       round(comm_stor_gb,  6),
        "comm_total_gb":      round(comm_total_gb, 4),
        "correct":            correct,
    }

    print(f"[FPHC] DONE   Comm={comm_total_gb:.3f} GB  "
          f"TotalOnline={t_total_online_ms/1000:.1f}s  Correct={correct}",
          file=sys.stderr, flush=True)

    # Print JSON result (must be last line starting with '{' for parser)
    print("FPHC_JSON:" + json.dumps(result))
    return result


if __name__ == "__main__":
    N_s = int(sys.argv[1]) if len(sys.argv) > 1 else 2048
    dim = int(sys.argv[2]) if len(sys.argv) > 2 else 128
    N_r = int(sys.argv[3]) if len(sys.argv) > 3 else 32
    bench(dim=dim, N_r=N_r, N_s=N_s)
