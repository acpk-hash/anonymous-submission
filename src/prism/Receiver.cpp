#include "Receiver.h"

#include <iostream>
#include <cmath>
#include <algorithm>

// ============================================================
// MakeFHEPara
// For Scheme C, generate rotation keys for GroupEvalSum:
//   rots = {M, 2M, 4M, ..., (d/2)*M}  where M = batchSize/dim
// NO EvalSumKeyGen (unlike Scheme B)
// ============================================================

std::pair<CryptoContext<DCRTPoly>, KeyPair<DCRTPoly>>
MakeFHEPara(ExecutionMode fheMode, int multDepth, int scaleModSize,
            int batchSize, int ringDim, int dim) {
    CCParams<CryptoContextCKKSRNS> params;
    params.SetMultiplicativeDepth(multDepth);
    params.SetScalingModSize(scaleModSize);
    params.SetBatchSize(batchSize);
    params.SetScalingTechnique(FLEXIBLEAUTOEXT);
    params.SetRingDim(ringDim);
    params.SetSecurityLevel(HEStd_128_classic);
    params.SetExecutionMode(fheMode);
    if (fheMode == EXEC_NOISE_ESTIMATION)
        params.SetDecryptionNoiseMode(NOISE_FLOODING_DECRYPT);

    CryptoContext<DCRTPoly> cc = GenCryptoContext(params);
    cc->Enable(PKE);
    cc->Enable(KEYSWITCH);
    cc->Enable(LEVELEDSHE);
    cc->Enable(ADVANCEDSHE);

    KeyPair<DCRTPoly> keys = cc->KeyGen();
    cc->EvalMultKeyGen(keys.secretKey);

    // Rotation keys for GroupEvalSum: rotations by M, 2M, 4M, ..., (d/2)*M
    int M = batchSize / dim;
    std::vector<int32_t> rots;
    int logD = static_cast<int>(std::ceil(std::log2(static_cast<double>(dim))));
    for (int k = 0; k < logD; ++k)
        rots.push_back(static_cast<int32_t>((1 << k) * M));
    cc->EvalRotateKeyGen(keys.secretKey, rots);

    return {cc, keys};
}

// ============================================================
// RouteQueryHNSW
// ============================================================

std::vector<int> RouteQueryHNSW(const std::vector<double>& query,
                                  hnswlib::HierarchicalNSW<float>* index,
                                  int efSearch) {
    index->setEf(efSearch);
    int dim = static_cast<int>(query.size());
    std::vector<float> qf(dim);
    for (int i = 0; i < dim; ++i) qf[i] = static_cast<float>(query[i]);
    auto pq = index->searchKnn(qf.data(), efSearch);
    std::vector<int> candidates;
    candidates.reserve(pq.size());
    while (!pq.empty()) {
        candidates.push_back(static_cast<int>(pq.top().second));
        pq.pop();
    }
    std::reverse(candidates.begin(), candidates.end());
    return candidates;
}

// ============================================================
// RouteQueryKMeans
// ============================================================

std::vector<int> RouteQueryKMeans(const std::vector<double>& query,
                                    const std::vector<std::vector<double>>& centroids,
                                    int T) {
    std::vector<std::pair<double, int>> sims;
    for (int k = 0; k < (int)centroids.size(); ++k) {
        double s = 0;
        for (size_t j = 0; j < query.size(); ++j) s += query[j] * centroids[k][j];
        sims.emplace_back(s, k);
    }
    std::sort(sims.begin(), sims.end(),
              [](const auto& a, const auto& b) { return a.first > b.first; });
    std::vector<int> result;
    for (int i = 0; i < T && i < (int)sims.size(); ++i)
        result.push_back(sims[i].second);
    return result;
}

// ============================================================
// EncryptQueryColumnWise
//
// Column-wise encoding:
//   slot[i * M + m] = q[i]  for i = 0..d-1, m = 0..M-1
//   where M = batchSize / dim
// ============================================================

Ciphertext<DCRTPoly> EncryptQueryColumnWise(
    CryptoContext<DCRTPoly> cc,
    PublicKey<DCRTPoly> pk,
    const std::vector<double>& query,
    int batchSize, int dim) {
    int M = batchSize / dim;
    std::vector<double> packed(batchSize, 0.0);
    for (int i = 0; i < dim; ++i)
        for (int m = 0; m < M; ++m)
            packed[i * M + m] = query[i];
    return cc->Encrypt(pk, cc->MakeCKKSPackedPlaintext(packed));
}

// ============================================================
// DecodeBatchOutput
// slot[m] ≈ 1.0 → match, ≈ 0.0 → no match
// ============================================================

std::vector<int> DecodeBatchOutput(
    CryptoContext<DCRTPoly> cc,
    PrivateKey<DCRTPoly> sk,
    const Ciphertext<DCRTPoly>& ctSign,
    const std::vector<int>& candidateIdx) {
    Plaintext pt;
    cc->Decrypt(sk, ctSign, &pt);
    auto vals = pt->GetRealPackedValue();
    std::vector<int> matches;
    for (size_t m = 0; m < candidateIdx.size(); ++m)
        if (m < vals.size() && vals[m] > 0.5)
            matches.push_back(candidateIdx[m]);
    return matches;
}

// ============================================================
// EstimateCiphertextBytes
// ============================================================

size_t EstimateCiphertextBytes(CryptoContext<DCRTPoly> cc,
                                const Ciphertext<DCRTPoly>& ct) {
    auto params = cc->GetCryptoParameters()->GetElementParams();
    usint ringDim = params->GetCyclotomicOrder() / 2;
    size_t numLimbs = params->GetParams().size();
    return 2 * ringDim * numLimbs * 8;
}
