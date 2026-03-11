/**
 * main_schemeC_kmeans.cpp  —  Scheme C-K Protocol (K-means routing + batch FHE)
 *
 * Same batch FHE matching as C-H, but uses K-means cluster routing instead of HNSW.
 * Receiver queries public K-means centroids (plaintext), selects T closest clusters,
 * and all candidate vectors from those clusters are batched into 1 CT.
 *
 * Trade-offs vs Scheme C-H:
 *   Routing: O(K×d) centroid lookup vs O(ef×log N) HNSW traversal
 *   Recall: potentially lower (cluster boundary effects) vs HNSW's better ANN approximation
 *   Offline structure: K centroids (K×d×8 bytes) vs HNSW graph file
 *   Candidate batch: N/K vectors per cluster vs ef from HNSW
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
#include <numeric>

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
    int K               = 16;   // number of K-means clusters
    int T               = 1;    // number of clusters to probe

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
    if (argc > 3) K               = std::stoi(argv[3]);
    if (argc > 4) T               = std::stoi(argv[4]);
    if (argc > 5) receiverSetSize = std::stoi(argv[5]);

    if      (dim >= 512) threshold = 0.17;
    else if (dim >= 256) threshold = 0.23;
    else if (dim >= 128) threshold = 0.31;
    else if (dim >= 64)  threshold = 0.45;
    else if (dim >= 32)  threshold = 0.60;
    else                 threshold = 0.78;

    batchSize = ringDim / 2;
    int M = batchSize / dim;

    std::cout << "=== Scheme C-K: Batch FHE + K-means routing ===\n";
    std::cout << "dim=" << dim << "  senderN=" << senderSetSize
              << "  K=" << K << "  T=" << T
              << "  M(batch capacity)=" << M << "\n";
    std::cout << "alpha=" << alpha << " eps=2^-8  multDepth=" << multDepth
              << "  ringDim=" << ringDim << "\n\n";

    double tKmeans = 0, tRouting = 0, tKeyGen = 0, tEncQ = 0;
    double tSenderOnline = 0, tDec = 0;
    size_t commOffline = 0, commRtoS = 0, commStoR = 0;

    // ── Data ─────────────────────────────────────────────────
    std::cout << "[1] Generating data\n";
    MakeDataSample(dim, receiverSetSize, senderSetSize);
    std::vector<std::vector<double>> recvFlat, sndFlat;
    int setSizeR, setSizeS;
    LoadFlatDatabase(recvFlat, sndFlat, setSizeR, setSizeS);
    std::cout << "  receiver=" << setSizeR << "  sender=" << setSizeS << "\n\n";

    // ── Sender Offline: K-means ───────────────────────────────
    std::cout << "[2] Sender offline: Spherical K-means (K=" << K << ")\n";
    auto t0 = Clock::now();
    std::vector<std::vector<double>> centroids;
    std::vector<std::vector<int>> clusters;
    BuildKMeans(sndFlat, K, 50, centroids, clusters);
    SaveCentroids(centroids, "centroids_c.txt");
    tKmeans = elapsed(t0, Clock::now());

    // Centroid transmission size
    commOffline = static_cast<size_t>(K * dim * sizeof(double));
    std::cout << "  K-means time: " << tKmeans << " ms\n";
    std::cout << "  Centroid size (offline comm): "
              << commOffline / 1024.0 << " KB\n";
    // Print cluster sizes
    int minSz = INT_MAX, maxSz = 0;
    for (const auto& cl : clusters) {
        minSz = std::min(minSz, (int)cl.size());
        maxSz = std::max(maxSz, (int)cl.size());
    }
    std::cout << "  Cluster sizes: min=" << minSz << " max=" << maxSz
              << " avg=" << setSizeS / K << "\n\n";

    // ── Receiver: K-means routing ─────────────────────────────
    std::cout << "[3] Receiver: K-means routing (T=" << T << " clusters)\n";
    const std::vector<double>& query = recvFlat[0];
    auto tR0 = Clock::now();
    std::vector<int> selectedClusters = RouteQueryKMeans(query, centroids, T);
    tRouting = elapsed(tR0, Clock::now());
    // Gather candidate vectors
    int maxBucketSize = 0;
    std::vector<std::vector<double>> candidateVectors =
        GatherClusterCandidates(sndFlat, clusters, selectedClusters, maxBucketSize);
    // Build candidateIdx for ground truth comparison
    std::vector<int> candidateIdx;
    for (int ci : selectedClusters)
        for (int idx : clusters[ci])
            candidateIdx.push_back(idx);

    std::cout << "  Selected clusters: ";
    for (int ci : selectedClusters) std::cout << ci << " ";
    std::cout << "\n";
    std::cout << "  Candidates total: " << candidateVectors.size()
              << " (M=" << M << ")\n";
    std::cout << "  Routing time: " << tRouting << " ms\n\n";

    if ((int)candidateVectors.size() > M) {
        std::cout << "  [Note] Truncating to M=" << M << " candidates\n";
        candidateVectors.resize(M);
        candidateIdx.resize(M);
    }

    // ── Receiver: FHE setup ───────────────────────────────────
    std::cout << "[4] Receiver: FHE setup\n";
    auto tK0 = Clock::now();
    auto [cc, keys] = MakeFHEPara(EXEC_EVALUATION, multDepth, scaleModSize,
                                   batchSize, ringDim, dim);
    tKeyGen = elapsed(tK0, Clock::now());
    std::cout << "  Keygen time: " << tKeyGen << " ms\n\n";

    // ── Receiver: query encryption ────────────────────────────
    std::cout << "[5] Receiver: column-wise encrypt query\n";
    auto tE0 = Clock::now();
    Ciphertext<DCRTPoly> ctQuery =
        EncryptQueryColumnWise(cc, keys.publicKey, query, batchSize, dim);
    tEncQ = elapsed(tE0, Clock::now());
    size_t ctBytes = EstimateCiphertextBytes(cc, ctQuery);
    commRtoS = ctBytes + selectedClusters.size() * sizeof(int);
    std::cout << "  Encrypt time: " << tEncQ << " ms\n";
    std::cout << "  CT size: " << ctBytes / 1024.0 / 1024.0 << " MB\n";
    std::cout << "  R→S comm: " << commRtoS / 1024.0 / 1024.0 << " MB\n\n";

    // ── Sender Online: batch matching ─────────────────────────
    std::cout << "[6] Sender online: K-means batch matching ("
              << candidateVectors.size() << " candidates in 1 CT)\n";
    auto tS0 = Clock::now();
    Ciphertext<DCRTPoly> ctSign =
        SchemeCFPHC_KMeans(cc, EXEC_EVALUATION,
                            ctQuery, candidateVectors, candidateIdx,
                            batchSize, dim, ringDim, scaleModSize,
                            alpha, epsilon, threshold, statParam);
    tSenderOnline = elapsed(tS0, Clock::now());
    commStoR = EstimateCiphertextBytes(cc, ctSign);
    std::cout << "  Sender online time: " << tSenderOnline << " ms\n";
    std::cout << "  S→R comm (1 batch CT): "
              << commStoR / 1024.0 / 1024.0 << " MB\n\n";

    // ── Receiver: decode ──────────────────────────────────────
    std::cout << "[7] Receiver: decoding\n";
    auto tD0 = Clock::now();
    std::vector<int> matchedIdx =
        DecodeBatchOutput(cc, keys.secretKey, ctSign, candidateIdx);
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
    std::cout << "=== Scheme C-K (K-means) Results ===\n";
    std::cout << "------------------------------------------------------------\n";
    std::cout << std::fixed << std::setprecision(2);
    std::cout << "  K-means build time:   " << tKmeans       << " ms\n";
    std::cout << "  Receiver routing:     " << tRouting      << " ms\n";
    std::cout << "  Receiver keygen:      " << tKeyGen       << " ms\n";
    std::cout << "  Receiver encrypt:     " << tEncQ         << " ms\n";
    std::cout << "  Sender online:        " << tSenderOnline << " ms\n";
    std::cout << "  Receiver decrypt:     " << tDec          << " ms\n";
    double onlineTotal = tRouting + tEncQ + tSenderOnline + tDec;
    std::cout << "  Total online:         " << onlineTotal   << " ms\n";
    std::cout << "------------------------------------------------------------\n";
    std::cout << "  Comm offline (K cen): " << commOffline / 1024.0 << " KB\n";
    std::cout << "  Comm R→S (ct_q+Idx):  "
              << commRtoS / 1024.0 / 1024.0 << " MB\n";
    std::cout << "  Comm S→R (1 batch):   "
              << commStoR / 1024.0 / 1024.0 << " MB\n";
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

    return 0;
}
