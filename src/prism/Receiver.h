#ifndef SCHEMEC_RECEIVER_H
#define SCHEMEC_RECEIVER_H

#include <openfhe.h>
#include <vector>
#include <utility>

#include "../lib/hnswlib/hnswlib/hnswlib.h"

using namespace lbcrypto;

// ============================================================
// FHE Parameter Setup (Scheme C)
//
// Key difference from Scheme B: EvalRotateKeyGen instead of EvalSumKeyGen
//   Rotations needed for GroupEvalSum: {M, 2M, 4M, ..., (d/2)*M}
//   where M = batchSize/d = 65536/128 = 512
//
// Parameters:
//   multDepth=25, ringDim=131072, scaleModSize=59
//   (same as Scheme B — batch processing adds 0 extra levels)
// ============================================================

std::pair<CryptoContext<DCRTPoly>, KeyPair<DCRTPoly>>
MakeFHEPara(ExecutionMode fheMode, int multDepth, int scaleModSize,
            int batchSize, int ringDim, int dim);

// ============================================================
// HNSW Routing (Scheme C-H)
// ============================================================

std::vector<int> RouteQueryHNSW(const std::vector<double>& query,
                                  hnswlib::HierarchicalNSW<float>* index,
                                  int efSearch = 100);

// ============================================================
// K-means Routing (Scheme C-K)
// ============================================================

std::vector<int> RouteQueryKMeans(const std::vector<double>& query,
                                    const std::vector<std::vector<double>>& centroids,
                                    int T = 1);

// ============================================================
// Query Encryption — Column-wise batch encoding
//
// Encoding: slot[i * M + m] = q[i]  for i = 0..d-1, m = 0..M-1
//   (each "column" of M slots holds the same coordinate q[i])
//
// This enables GroupEvalSum via 7 EvalRotate+EvalAdd (0 extra levels):
//   After GroupEvalSum on slot-wise product: slot[m] = <q, x_m>
// ============================================================

Ciphertext<DCRTPoly> EncryptQueryColumnWise(
    CryptoContext<DCRTPoly> cc,
    PublicKey<DCRTPoly> pk,
    const std::vector<double>& query,
    int batchSize, int dim);

// ============================================================
// Result Decoding — from batch output CT
// Read slot[m] for each candidate m = 0..nCandidates-1
// ============================================================

std::vector<int> DecodeBatchOutput(
    CryptoContext<DCRTPoly> cc,
    PrivateKey<DCRTPoly> sk,
    const Ciphertext<DCRTPoly>& ctSign,
    const std::vector<int>& candidateIdx);

size_t EstimateCiphertextBytes(CryptoContext<DCRTPoly> cc,
                                const Ciphertext<DCRTPoly>& ct);

#endif // SCHEMEC_RECEIVER_H
