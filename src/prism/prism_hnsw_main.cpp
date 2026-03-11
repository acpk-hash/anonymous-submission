/**
 * main_schemeC_hnsw.cpp  —  Scheme C-H Protocol (HNSW routing + batch FHE)
 *
 * Key optimization over Scheme B: column-wise batch encoding
 *   - Pack all ef=100 candidates into 1 CT (M=512 capacity for d=128)
 *   - GroupEvalSum via 7 EvalRotate+EvalAdd (0 extra levels)
 *   - EvalMult(ct_q, pt_batch): plaintext multiplication
 *   - Result: 1 output CT covering all candidates  vs  ef CTs in Scheme B
 *   - multDepth=25, ringDim=131072 (same as Scheme B)
 *
 * Communication improvement over Scheme B:
 *   S→R: 1 CT (54 MB) vs ef × CT = 5.4 GB  →  ~100× less
 *   Total: ~108 MB vs ~5.4 GB  →  ~50× less
 *
 * vs FPHC baseline (32q × 2048 senders, column-wise, 128 CTs R→S):
 *   R→S: 54 MB vs 11.3 GB  →  208× less
 *   Per query total comm: ~108 MB vs ~307 MB  →  ~3× less
 */

#include "Construction.h"
#include "Receiver.h"
#include "Sender.h"

#include <openfhe.h>
#include <iostream>
#include <iomanip>
#include <chrono>
#include <cmath>
#include <set>
#include <algorithm>
#include <fstream>

using namespace lbcrypto;
using Clock = std::chrono::high_resolution_clock;
using Ms    = std::chrono::duration<double, std::milli>;

static double elapsed(Clock::time_point s, Clock::time_point e) {
    return Ms(e - s).count();
}

int main(int argc, char* argv[]) {
    // ── Parameters ───────────────────────────────────────────
    int dim             = 128;
    int receiverSetSize = 32;
    int senderSetSize   = 2048;
    int M_hnsw          = 16;
    int efConst         = 200;
    int efSearch        = 100;

    int    alpha        = 28;
    double epsilon      = std::pow(2.0, -8);
    double threshold    = 0.31;
    int    multDepth    = 25;
    int    scaleModSize = 59;
    int    ringDim      = 131072;
    int    batchSize    = ringDim / 2;
    int    statParam    = 40;

    if (argc > 1) dim             = std::stoi(argv[1]);
    if (argc > 2) senderSetSize   = std::stoi(argv[2]);
    if (argc > 3) efSearch        = std::stoi(argv[3]);
    if (argc > 4) receiverSetSize = std::stoi(argv[4]);

    if      (dim >= 512) threshold = 0.17;
    else if (dim >= 256) threshold = 0.23;
    else if (dim >= 128) threshold = 0.31;
    else if (dim >= 64)  threshold = 0.45;
    else if (dim >= 32)  threshold = 0.60;
    else                 threshold = 0.78;

    batchSize = ringDim / 2;
    int M = batchSize / dim;  // max candidates per batch CT

    std::cout << "=== Scheme C-H: Batch FHE + HNSW routing ===\n";
    std::cout << "dim=" << dim << "  senderN=" << senderSetSize
              << "  ef=" << efSearch << "  M(batch capacity)=" << M << "\n";
    std::cout << "alpha=" << alpha << " eps=2^-8  multDepth=" << multDepth
              << "  ringDim=" << ringDim << "\n\n";

    double tBuildIdx = 0, tRouting = 0, tKeyGen = 0, tEncQ = 0;
    double tSenderOnline = 0, tDec = 0;
    size_t commOffline = 0, commRtoS = 0, commStoR = 0;

    // ── Data ─────────────────────────────────────────────────
    std::cout << "[1] Generating data\n";
    MakeDataSample(dim, receiverSetSize, senderSetSize);
    std::vector<std::vector<double>> recvFlat, sndFlat;
    int setSizeR, setSizeS;
    LoadFlatDatabase(recvFlat, sndFlat, setSizeR, setSizeS);
    std::cout << "  receiver=" << setSizeR << "  sender=" << setSizeS << "\n\n";

    // ── Sender Offline: build HNSW ────────────────────────────
    std::cout << "[2] Sender offline: HNSW index\n";
    auto t0 = Clock::now();
    hnswlib::HierarchicalNSW<float>* sndIndex =
        BuildHNSWIndex(sndFlat, dim, M_hnsw, efConst);
    SaveHNSWIndex(sndIndex, "hnsw_index_c.bin");
    tBuildIdx = elapsed(t0, Clock::now());
    {
        std::ifstream f("hnsw_index_c.bin", std::ios::binary | std::ios::ate);
        if (f.is_open()) commOffline = static_cast<size_t>(f.tellg());
    }
    std::cout << "  Build time: " << tBuildIdx << " ms\n";
    std::cout << "  Index size: " << commOffline / 1024.0 << " KB\n\n";

    // ── Receiver: HNSW routing ────────────────────────────────
    std::cout << "[3] Receiver: plaintext HNSW routing\n";
    hnswlib::SpaceInterface<float>* recvSpace = nullptr;
    hnswlib::HierarchicalNSW<float>* recvIndex =
        LoadHNSWIndex("hnsw_index_c.bin", dim, &recvSpace);
    const std::vector<double>& query = recvFlat[0];
    auto tR0 = Clock::now();
    std::vector<int> Idx = RouteQueryHNSW(query, recvIndex, efSearch);
    tRouting = elapsed(tR0, Clock::now());
    std::cout << "  Candidates: " << Idx.size()
              << "  (capacity M=" << M << ")\n";
    std::cout << "  Routing time: " << tRouting << " ms\n\n";

    // ── Receiver: FHE setup ───────────────────────────────────
    std::cout << "[4] Receiver: FHE setup (rotation keys for GroupEvalSum)\n";
    auto tK0 = Clock::now();
    auto [cc, keys] = MakeFHEPara(EXEC_EVALUATION, multDepth, scaleModSize,
                                   batchSize, ringDim, dim);
    tKeyGen = elapsed(tK0, Clock::now());
    std::cout << "  Keygen time: " << tKeyGen << " ms\n\n";

    // ── Receiver: column-wise query encryption ────────────────
    std::cout << "[5] Receiver: column-wise encrypt query\n";
    std::cout << "  [Encoding: slot[i*M+m]=q[i], M=" << M
              << ", 1 CT for entire query]\n";
    auto tE0 = Clock::now();
    Ciphertext<DCRTPoly> ctQuery =
        EncryptQueryColumnWise(cc, keys.publicKey, query, batchSize, dim);
    tEncQ = elapsed(tE0, Clock::now());
    size_t ctBytes = EstimateCiphertextBytes(cc, ctQuery);
    commRtoS = ctBytes + Idx.size() * sizeof(int);
    std::cout << "  Encrypt time: " << tEncQ << " ms\n";
    std::cout << "  CT size: " << ctBytes / 1024.0 / 1024.0 << " MB\n";
    std::cout << "  R→S comm: " << commRtoS / 1024.0 / 1024.0 << " MB\n\n";

    // ── Sender Online: batch matching ─────────────────────────
    std::cout << "[6] Sender online: batch HE matching ("
              << Idx.size() << " candidates in 1 CT)\n";
    std::cout << "  [EvalMult(ct_q, pt_batch) + GroupEvalSum(7 rotations)"
              << " + CipherSignFunc(6 poly) + noise]\n";
    auto tS0 = Clock::now();
    Ciphertext<DCRTPoly> ctSign =
        SchemeCFPHC_HNSW(cc, EXEC_EVALUATION,
                          ctQuery, sndFlat, Idx,
                          batchSize, dim, ringDim, scaleModSize,
                          alpha, epsilon, threshold, statParam);
    tSenderOnline = elapsed(tS0, Clock::now());
    commStoR = EstimateCiphertextBytes(cc, ctSign);  // 1 CT for all candidates
    std::cout << "  Sender online time: " << tSenderOnline << " ms\n";
    std::cout << "  S→R comm (1 batch CT): "
              << commStoR / 1024.0 / 1024.0 << " MB\n\n";

    // ── Receiver: decode ──────────────────────────────────────
    std::cout << "[7] Receiver: decrypting batch result\n";
    auto tD0 = Clock::now();
    std::vector<int> matchedIdx = DecodeBatchOutput(cc, keys.secretKey, ctSign, Idx);
    tDec = elapsed(tD0, Clock::now());
    std::cout << "  Decrypt time: " << tDec << " ms\n\n";

    // ── Ground truth ──────────────────────────────────────────
    auto exactPairs = ExactFSI(recvFlat, sndFlat, threshold);
    std::set<int> exactSet;
    for (const auto& p : exactPairs)
        if (p.first == 0) exactSet.insert(p.second);
    std::set<int> outputSet(matchedIdx.begin(), matchedIdx.end());

    // ── Results ───────────────────────────────────────────────
    std::cout << "\n============================================================\n";
    std::cout << "=== Scheme C-H (HNSW) Results ===\n";
    std::cout << "------------------------------------------------------------\n";
    std::cout << std::fixed << std::setprecision(2);
    std::cout << "  HNSW build time:      " << tBuildIdx     << " ms\n";
    std::cout << "  Receiver routing:     " << tRouting      << " ms\n";
    std::cout << "  Receiver keygen:      " << tKeyGen       << " ms\n";
    std::cout << "  Receiver encrypt:     " << tEncQ         << " ms\n";
    std::cout << "  Sender online:        " << tSenderOnline << " ms\n";
    std::cout << "  Receiver decrypt:     " << tDec          << " ms\n";
    double onlineTotal = tRouting + tEncQ + tSenderOnline + tDec;
    std::cout << "  Total online:         " << onlineTotal   << " ms\n";
    std::cout << "------------------------------------------------------------\n";
    std::cout << "  Comm offline (HNSW):  " << commOffline / 1024.0 << " KB\n";
    std::cout << "  Comm R→S (ct_q+Idx):  "
              << commRtoS / 1024.0 / 1024.0 << " MB\n";
    std::cout << "  Comm S→R (1 batch):   "
              << commStoR / 1024.0 / 1024.0 << " MB  [ef="
              << Idx.size() << " in 1 CT, Scheme B needs " << Idx.size() << " CTs]\n";
    double totalMB = (commOffline + commRtoS + commStoR) / 1024.0 / 1024.0;
    std::cout << "  Total comm:           " << totalMB << " MB\n";
    std::cout << "------------------------------------------------------------\n";
    std::cout << "  Exact matches:        " << exactSet.size()  << "\n";
    std::cout << "  Output size:          " << outputSet.size() << "\n";

    int tp = 0;
    for (int i : outputSet) if (exactSet.count(i)) tp++;
    double recall    = exactSet.empty()  ? 1.0 : (double)tp / exactSet.size();
    double precision = outputSet.empty() ? 1.0 : (double)tp / outputSet.size();
    double f1 = (precision + recall > 0)
                ? 2.0 * precision * recall / (precision + recall) : 0.0;
    std::cout << std::fixed << std::setprecision(4);
    std::cout << "  Recall:               " << recall    << "\n";
    std::cout << "  Precision:            " << precision << "\n";
    std::cout << "  F1:                   " << f1        << "\n";
    std::cout << "  Correct:              "
              << (exactSet == outputSet ? "YES" : "NO") << "\n";
    std::cout << "============================================================\n";

    delete sndIndex;
    delete recvIndex;
    delete recvSpace;
    return 0;
}
