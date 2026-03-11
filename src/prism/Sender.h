#ifndef SCHEMEC_SENDER_H
#define SCHEMEC_SENDER_H

#include <openfhe.h>
#include <vector>

using namespace lbcrypto;

// ============================================================
// GroupEvalSum — sum d columns of width M using rotation tree
//
// Input:  ct where slot[i*M + m] = q[i] * x_m[i]
//         (product of column-wise encoded query and batch)
// Output: ct where slot[m] = <q, x_m> = sum_{i=0}^{d-1} q[i] * x_m[i]
//
// Algorithm: for k = 0..log2(d)-1:
//   ct = EvalAdd(ct, EvalRotate(ct, 2^k * M))
//
// Correctness: d*M = batchSize ensures cyclic rotations align columns.
// Depth cost: 0 (only EvalRotate + EvalAdd, no ct×ct multiplication)
// ============================================================

Ciphertext<DCRTPoly> GroupEvalSum(CryptoContext<DCRTPoly> cc,
                                   Ciphertext<DCRTPoly> ct,
                                   int dim, int M);

// ============================================================
// CipherSignFunc  (Scheme C: same as Scheme B, alpha=28, eps=2^-8)
//   iterG=4, iterF=2 → 6 EvalPoly(deg-9) × 4 levels = 24 levels
// ============================================================

Ciphertext<DCRTPoly> CipherSignFunc(CryptoContext<DCRTPoly> cc,
                                     Ciphertext<DCRTPoly> ciphertext,
                                     int alpha, double epsilon);

// ============================================================
// SchemeCFPHC_HNSW — Batch matching for HNSW routing
//
// Packs all candidateIdx vectors into a single plaintext batch CT,
// then computes inner products for all candidates simultaneously.
//
// Steps:
//   1. Build column-wise plaintext for all candidates
//   2. ctProd = EvalMult(ct_q, pt_batch)         [ct × plaintext, 0 depth]
//   3. ctDot  = GroupEvalSum(ctProd, d, M)        [0 depth]
//   4. ctDot -= threshold                          [0 depth]
//   5. ctSign = CipherSignFunc(ctDot, alpha=28)   [24 levels]
//   6. + noise flooding
//
// Returns: single CT; slot[m] ≈ 1 if x_{candidateIdx[m]} matches, else ≈ 0
// ============================================================

Ciphertext<DCRTPoly> SchemeCFPHC_HNSW(
    CryptoContext<DCRTPoly> cc,
    ExecutionMode fheMode,
    const Ciphertext<DCRTPoly>& ctQuery,
    const std::vector<std::vector<double>>& database,
    const std::vector<int>& candidateIdx,
    int batchSize, int dim, int ringDim, int scaleModSize,
    int alpha, double epsilon, double threshold, int statParam);

// ============================================================
// SchemeCFPHC_KMeans — Batch matching for K-means routing
// Same as HNSW version, candidates are gathered cluster vectors.
// ============================================================

Ciphertext<DCRTPoly> SchemeCFPHC_KMeans(
    CryptoContext<DCRTPoly> cc,
    ExecutionMode fheMode,
    const Ciphertext<DCRTPoly>& ctQuery,
    const std::vector<std::vector<double>>& candidateVectors,
    const std::vector<int>& candidateIdx,
    int batchSize, int dim, int ringDim, int scaleModSize,
    int alpha, double epsilon, double threshold, int statParam);

#endif // SCHEMEC_SENDER_H
