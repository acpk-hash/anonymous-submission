#include "Sender.h"

#include <iostream>
#include <cmath>
#include <random>
#include <algorithm>

// ============================================================
// GroupEvalSum
//
// Computes sum across d "columns" of width M via rotation tree.
// Input: slot[i*M + m] = q[i] * x_m[i]
// Output: slot[m] = sum_{i=0}^{d-1} q[i]*x_m[i] = <q, x_m>
//
// Correctness: since d*M = batchSize, cyclic rotations by 2^k*M
// fold columns without contamination between candidates.
//
// Depth: 0 (EvalRotate + EvalAdd only, no ct×ct multiplication)
// ============================================================

Ciphertext<DCRTPoly> GroupEvalSum(CryptoContext<DCRTPoly> cc,
                                   Ciphertext<DCRTPoly> ct,
                                   int dim, int M) {
    int logD = static_cast<int>(std::ceil(std::log2(static_cast<double>(dim))));
    for (int k = 0; k < logD; ++k) {
        int rot = (1 << k) * M;
        ct = cc->EvalAdd(ct, cc->EvalRotate(ct, rot));
    }
    return ct;
}

// ============================================================
// CipherSignFunc  (Scheme C: alpha=28, eps=2^-8, iterG=4, iterF=2)
// ============================================================

Ciphertext<DCRTPoly> CipherSignFunc(CryptoContext<DCRTPoly> cc,
                                     Ciphertext<DCRTPoly> ciphertext,
                                     int alpha, double epsilon) {
    int iterG = static_cast<int>(
        std::ceil((1.0 / std::log(5850.0 / 1024.0)) * std::log(1.0 / epsilon)));
    int iterF = static_cast<int>(
        std::ceil(0.5 * std::log(static_cast<double>(alpha - 2))));

    Ciphertext<DCRTPoly> x = ciphertext;

    // Step 1: g(x/2)
    x = cc->EvalPoly(x, {0,  5850.0/2048,  0, -34974.0/8192,   0,
                              97015.0/32768, 0, -113492.0/131072, 0,
                              46623.0/524288});
    // Step 2: g(x) × (iterG - 1)
    for (int i = 0; i < iterG - 1; ++i)
        x = cc->EvalPoly(x, {0,  5850.0/1024,  0, -34974.0/1024,  0,
                                  97015.0/1024,  0, -113492.0/1024, 0,
                                  46623.0/1024});
    // Step 3: f(x) × (iterF - 1)
    for (int i = 0; i < iterF - 1; ++i)
        x = cc->EvalPoly(x, {0,  315.0/128,  0, -420.0/128,  0,
                                  378.0/128,  0, -180.0/128,  0,
                                  35.0/128});
    // Step 4: f(x)/2 + 0.5
    x = cc->EvalPoly(x, {0,  315.0/256,  0, -420.0/256,  0,
                              378.0/256,  0, -180.0/256,  0,
                              35.0/256});
    Plaintext ptHalf = cc->MakeCKKSPackedPlaintext(std::vector<double>(1, 0.5));
    x = cc->EvalAdd(x, ptHalf);

    return x;
}

// ============================================================
// Internal helper: build batch plaintext + EvalMult + GroupEvalSum
//   Used by both HNSW and K-means variants
// ============================================================

static Ciphertext<DCRTPoly> BatchMatchCore(
    CryptoContext<DCRTPoly> cc,
    ExecutionMode fheMode,
    const Ciphertext<DCRTPoly>& ctQuery,
    const std::vector<std::vector<double>>& candidates,  // vector of d-dim vectors
    int batchSize, int dim, int ringDim, int scaleModSize,
    int alpha, double epsilon, double threshold, int statParam) {

    int M = batchSize / dim;
    int nCand = static_cast<int>(candidates.size());

    // Build column-wise plaintext: slot[i*M + m] = x_m[i]
    std::vector<double> packed(batchSize, 0.0);
    for (int m = 0; m < nCand && m < M; ++m)
        for (int i = 0; i < dim; ++i)
            packed[i * M + m] = candidates[m][i];

    // EvalMult(ct_q, pt_batch): ct × plaintext, 0 depth consumed (for sign levels)
    Plaintext ptBatch = cc->MakeCKKSPackedPlaintext(packed);
    Ciphertext<DCRTPoly> ctProd = cc->EvalMult(ctQuery, ptBatch);

    // GroupEvalSum: slot[m] = <q, x_m>, 0 extra depth
    Ciphertext<DCRTPoly> ctDot = GroupEvalSum(cc, ctProd, dim, M);

    // Subtract threshold (scalar broadcast)
    ctDot = cc->EvalSub(ctDot, threshold);

    // BSGS sign (alpha=28, eps=2^-8, iterG=4, iterF=2, 24 levels)
    Ciphertext<DCRTPoly> ctSign = CipherSignFunc(cc, ctDot, alpha, epsilon);

    // Noise flooding (circuit privacy)
    if (fheMode == EXEC_EVALUATION) {
        std::mt19937 rng(std::random_device{}());
        std::normal_distribution<double> ndist(0.0, 1.0);
        double sigmaStar = std::sqrt(24.0 * ringDim) * (1LL << (statParam / 2));
        double sigma = sigmaStar * std::sqrt(static_cast<double>(ringDim));
        std::vector<double> err(ringDim >> 1);
        for (auto& e : err)
            e = ndist(rng) * (sigma / (1LL << scaleModSize));
        Plaintext ptErr = cc->MakeCKKSPackedPlaintext(err);
        ctSign = cc->EvalAdd(ctSign, ptErr);
    }

    return ctSign;
}

// ============================================================
// SchemeCFPHC_HNSW
// ============================================================

Ciphertext<DCRTPoly> SchemeCFPHC_HNSW(
    CryptoContext<DCRTPoly> cc,
    ExecutionMode fheMode,
    const Ciphertext<DCRTPoly>& ctQuery,
    const std::vector<std::vector<double>>& database,
    const std::vector<int>& candidateIdx,
    int batchSize, int dim, int ringDim, int scaleModSize,
    int alpha, double epsilon, double threshold, int statParam) {

    int M = batchSize / dim;
    if ((int)candidateIdx.size() > M)
        std::cerr << "[Warning] candidates=" << candidateIdx.size()
                  << " > M=" << M << ", truncating\n";

    // Gather candidate vectors from database
    std::vector<std::vector<double>> cands;
    for (int idx : candidateIdx) {
        if (idx < 0 || idx >= (int)database.size()) {
            std::cerr << "[Warning] idx=" << idx << " out of range\n";
            cands.push_back(std::vector<double>(dim, 0.0));
        } else {
            cands.push_back(database[idx]);
        }
        if ((int)cands.size() >= M) break;
    }

    return BatchMatchCore(cc, fheMode, ctQuery, cands,
                          batchSize, dim, ringDim, scaleModSize,
                          alpha, epsilon, threshold, statParam);
}

// ============================================================
// SchemeCFPHC_KMeans
// ============================================================

Ciphertext<DCRTPoly> SchemeCFPHC_KMeans(
    CryptoContext<DCRTPoly> cc,
    ExecutionMode fheMode,
    const Ciphertext<DCRTPoly>& ctQuery,
    const std::vector<std::vector<double>>& candidateVectors,
    const std::vector<int>& candidateIdx,
    int batchSize, int dim, int ringDim, int scaleModSize,
    int alpha, double epsilon, double threshold, int statParam) {

    int M = batchSize / dim;
    if ((int)candidateVectors.size() > M)
        std::cerr << "[Warning] candidates=" << candidateVectors.size()
                  << " > M=" << M << ", truncating\n";

    // candidateVectors already contains the actual vectors
    std::vector<std::vector<double>> cands = candidateVectors;
    if ((int)cands.size() > M) cands.resize(M);

    return BatchMatchCore(cc, fheMode, ctQuery, cands,
                          batchSize, dim, ringDim, scaleModSize,
                          alpha, epsilon, threshold, statParam);
}
