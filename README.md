# Prism: Efficient Fuzzy Private Set Intersection via Compact Fuzzy Mapping

This repository contains the implementation of **Prism**, a family of efficient, provably-secure Fuzzy Private Set Intersection (FPSI) protocols for cosine similarity, supporting privacy-preserving face recognition at industrial scale.

## Overview

Prism addresses the $O(N_s)$ communication and computation bottleneck of the state-of-the-art FPHC baseline (Son et al., ASIACRYPT 2024) through a *Cluster-then-Match* design:

1. A lightweight ANN routing phase prunes the sender database to $L \leq M$ candidates before any FHE computation.
2. **Column-wise batch encoding** packs all $L$ candidates into a *single* CKKS ciphertext.
3. **GroupEvalSum** computes all $L$ inner products via $\lceil \log_2 d \rceil$ rotations at zero extra multiplicative depth.
4. A **reduced-depth composite sign** (multDepth 41 → 25) shrinks every ciphertext by 38%.

Two routing variants are provided:

| Protocol | Routing | Complexity | Notes |
|----------|---------|------------|-------|
| **Prism-K** (`prism_kmeans`) | Spherical K-means | $O(Kd)$ query | Static databases |
| **Prism-H** (`prism_hnsw`) | HNSW graph | $O(\log N_s)$ query | Supports dynamic insertion |
| **FPHC baseline** (`fphc_baseline`) | Linear scan | $O(N_s)$ | Son et al., ASIACRYPT 2024 |

At $(N_r=64, N_s=2^{14}, d=128)$, Prism achieves **94× less communication** (108 MB vs 9.84 GB) and **55× faster sender computation** (~18 s vs ~943 s) compared to FPHC, with Recall = 1.0.

---

## Repository Structure

```
.
├── CMakeLists.txt               # Build configuration
├── src/
│   ├── prism/                   # Prism-K and Prism-H implementation
│   │   ├── prism_kmeans_main.cpp
│   │   ├── prism_hnsw_main.cpp
│   │   ├── Construction.{cpp,h} # Data I/O, K-means, HNSW index
│   │   ├── Receiver.{cpp,h}     # FHE key generation, query encryption, decryption
│   │   └── Sender.{cpp,h}       # Batch plaintext assembly, EvalMult, GroupEvalSum, Sign
│   ├── fphc_baseline/           # FPHC linear-scan baseline (C++ reproduction)
│   │   ├── main_baseline.cpp
│   │   ├── fphe_protocol.{cpp,h}
│   └── common/                  # Shared utilities
│       ├── data_generator.{cpp,h}
│       ├── fhe_utils.{cpp,h}
│       └── evaluation.{cpp,h}
├── fphc_python/                 # Python FPHC benchmark (used for sweep experiments)
│   ├── Construction.py
│   ├── Sender.py
│   ├── Receiver.py
│   ├── fphc_bench.py            # Standalone benchmark, outputs JSON
│   └── requirements.txt
├── third_party/
│   └── hnswlib/                 # hnswlib header-only library (v0.8)
├── experiments/
│   ├── run_nr_sweep.py          # Full N_r × N_s grid experiment (reproduces Table in paper)
│   ├── run_fphc_only.py         # Run FPHC + Prism for a fixed N_r
│   └── gen_nr_table.py          # Generate LaTeX table from results JSON
└── results/
    ├── nr_sweep_results.json    # Full experimental results (N_r × N_s grid)
    └── *.csv                    # Raw benchmark data
```

---

## Dependencies

### C++ Build

- **CMake** ≥ 3.14
- **C++17** compiler (GCC ≥ 9 or Clang ≥ 10)
- **OpenFHE** ≥ 1.1.0 — CKKS homomorphic encryption library

#### Installing OpenFHE

```bash
git clone https://github.com/openfheorg/openfhe-development.git
cd openfhe-development
mkdir build && cd build
cmake .. -DBUILD_UNITTESTS=OFF -DBUILD_EXAMPLES=OFF
make -j$(nproc)
sudo make install    # installs to /usr/local by default
```

Alternatively, build without installing and pass the path to CMake (see below).

### Python FPHC Benchmark

```bash
cd fphc_python
pip install -r requirements.txt
```

Requirements: `numpy`, `torch`, `openfhe` (Python bindings for OpenFHE).

To install the `openfhe` Python package:
```bash
pip install openfhe
```
> If `pip install openfhe` fails, build from source following the [OpenFHE Python bindings guide](https://github.com/openfheorg/openfhe-python).

---

## Building

```bash
mkdir build && cd build

# Option A: OpenFHE installed system-wide (sudo make install was run)
cmake ..

# Option B: OpenFHE built locally (not installed)
cmake .. -DOpenFHE_DIR=/path/to/openfhe-development/build

make -j$(nproc)
```

This produces three executables in `build/`:
- `prism_kmeans` — Prism-K protocol
- `prism_hnsw` — Prism-H protocol
- `fphc_baseline` — FPHC linear-scan baseline

---

## Running a Single Experiment

### Prism-K

```bash
cd build
./prism_kmeans <dim> <N_s> <K> <T>
# Example: d=128, N_s=1024, K=8 clusters, T=2 probes
./prism_kmeans 128 1024 8 2
```

### Prism-H

```bash
cd build
./prism_hnsw <dim> <N_s> <ef>
# Example: d=128, N_s=1024, ef=100 search candidates
./prism_hnsw 128 1024 100
```

### FPHC Baseline (C++)

```bash
cd build
./fphc_baseline <dim> <N_r> <N_s>
# Example: d=128, N_r=32, N_s=2048
./fphc_baseline 128 32 2048
```

> **Note**: FPHC requires $N_r \times N_s \equiv 0 \pmod{\mathtt{ringDim}/2}$. With the default `ringDim=131072`, valid $N_s$ values at $N_r=32$ are multiples of 2048: {2048, 4096, 8192, 16384}.

### FPHC Baseline (Python, used in sweep experiments)

```bash
cd fphc_python
python3 fphc_bench.py <N_s> [dim] [N_r]
# Example:
python3 fphc_bench.py 2048 128 32
```

Output: JSON result to stdout, progress to stderr.

---

## Reproducing Paper Experiments

The full $N_r \times N_s$ performance grid from the paper can be reproduced with:

```bash
# Ensure binaries are built first (see Building section)
cd experiments
python3 run_nr_sweep.py
```

This runs all combinations of:
- $N_r \in \{8, 16, 32, 64, 128, 256\}$
- $N_s \in \{2^8, 2^9, \ldots, 2^{14}\}$
- $d = 128$

Results are saved to `results/nr_sweep_results.json`.

**Estimated runtime**: Each Prism run takes ~18–20 s; FPHC runs take 55–950 s depending on $N_s$. Full sweep may take several hours.

To generate the LaTeX table from results:

```bash
cd experiments
python3 gen_nr_table.py
# Output: results/nr_sweep_table.tex
```

### Parameter Mapping to Paper Table

| Paper parameter | Binary flag | Default |
|----------------|-------------|---------|
| $d$ (dimension) | 1st arg | 128 |
| $N_s$ (sender size) | 2nd arg | 1024 |
| $K$ (K-means clusters, Prism-K) | 3rd arg | `max(8, ⌈N_s/256⌉)` |
| $T$ (probed clusters, Prism-K) | 4th arg | 2 |
| $ef$ (HNSW search beam, Prism-H) | 3rd arg | 100 |

---

## Experimental Results

Pre-computed results from our evaluation machine (single-threaded, Intel Xeon, LAN) are provided in `results/nr_sweep_results.json`. A summary at $(N_r=64, N_s=2^{14})$:

| Protocol | Comm. (GB) | $T_R$ (s) | $T_S$ (s) |
|----------|------------|-----------|-----------|
| FPHC baseline | 9.88 | 91.8 | 942.7 |
| **Prism-K** | **0.105** | **0.53** | **18.0** |
| **Prism-H** | **0.105** | **0.54** | **17.3** |

$T_R$: receiver online time (encrypt + decrypt); $T_S$: sender online time.

---

## Protocol Description

Both Prism-K and Prism-H share the same FHE matching core. The protocol proceeds as follows:

**Offline Phase (Sender)**:
1. Embed and normalize all $N_s$ face vectors onto $S^{d-1}$.
2. Build routing index: K-means centroids (Prism-K) or HNSW graph (Prism-H).
3. Publish the routing structure to the Receiver.

**Offline Phase (Receiver)**:
1. Generate CKKS keys: $(pk, sk, evk)$ with `multDepth=25`, `ringDim=131072`.

**Online Phase**:
1. *Receiver*: Encode query $\mathbf{q}$ with column-wise layout: $\mathtt{ct}_q[i \cdot M + m] = q_i$.
2. *Receiver*: Route query via centroids (Prism-K) or HNSW traversal (Prism-H) to get candidate indices $Idx$.
3. *R→S*: Send $(\mathtt{ct}_q, Idx)$.
4. *Sender*: Assemble candidate batch plaintext: $\mathtt{pt}[i \cdot M + m] = x_{m,i}$.
5. *Sender*: $\mathtt{ct}_\mathrm{prod} \leftarrow \mathsf{EvalMult}(\mathtt{ct}_q, \mathtt{pt})$.
6. *Sender*: $\mathtt{ct}_\mathrm{dot} \leftarrow \mathsf{GroupEvalSum}(\mathtt{ct}_\mathrm{prod}, d, M)$ — slot $[m] = \langle \mathbf{q}, \mathbf{x}_m \rangle$.
7. *Sender*: $\mathtt{ct}_\mathrm{final} \leftarrow \mathsf{Sign}(\mathtt{ct}_\mathrm{dot} - \tau) + \mathsf{NoiseFlood}$.
8. *S→R*: Send $\mathtt{ct}_\mathrm{final}$ (single ciphertext, ~54 MB).
9. *Receiver*: Decrypt and read slots $[0, \ldots, L-1]$; slot $> 0.5$ indicates a match.

---

## Security

Both protocols are proven secure in the semi-honest model:
- **Receiver privacy**: $\mathtt{ct}_q$ is IND-CPA secure under CKKS.
- **Sender database privacy**: $\mathtt{ct}_\mathrm{final}$ is statistically indistinguishable from a fresh encryption via noise flooding.
- The public routing structure (centroids / HNSW graph) constitutes authorised leakage consistent with the ideal FPSI functionality.

---

## License

This code is released for academic review purposes only.
