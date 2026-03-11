#include "Construction.h"

#include <iostream>
#include <fstream>
#include <sstream>
#include <cmath>
#include <random>
#include <algorithm>
#include <numeric>
#include <stdexcept>

// ============================================================
// Data Generation
// ============================================================

void MakeDataSample(int dim, int receiverSetSize, int senderSetSize) {
    std::mt19937 rng(42);
    std::normal_distribution<double> ndist(0.0, 1.0);

    auto writeSet = [&](const std::string& fname, int n) {
        std::ofstream f(fname);
        for (int i = 0; i < n; ++i) {
            std::vector<double> v(dim);
            double norm = 0;
            for (auto& x : v) { x = ndist(rng); norm += x * x; }
            norm = std::sqrt(norm);
            f << "[";
            for (int j = 0; j < dim; ++j)
                f << (j ? "," : "") << std::fixed << (v[j] / norm);
            f << "] ";
        }
    };
    writeSet("receiver_set.txt", receiverSetSize);
    writeSet("sender_set.txt",   senderSetSize);
}

// ============================================================
// LoadFlatDatabase
// ============================================================

static std::vector<std::vector<double>> parseVectors(const std::string& fname) {
    std::ifstream f(fname);
    if (!f.is_open()) throw std::runtime_error("Cannot open " + fname);
    std::string token;
    std::vector<std::vector<double>> result;
    while (std::getline(f, token, ' ')) {
        if (token.empty()) continue;
        auto& v = result.emplace_back();
        std::string s = token.substr(1, token.size() - 2); // strip []
        std::replace(s.begin(), s.end(), ',', ' ');
        std::istringstream iss(s);
        double x;
        while (iss >> x) v.push_back(x);
    }
    return result;
}

void LoadFlatDatabase(std::vector<std::vector<double>>& receiverFlat,
                      std::vector<std::vector<double>>& senderFlat,
                      int& setSizeR, int& setSizeS) {
    receiverFlat = parseVectors("receiver_set.txt");
    senderFlat   = parseVectors("sender_set.txt");
    setSizeR = static_cast<int>(receiverFlat.size());
    setSizeS = static_cast<int>(senderFlat.size());
}

// ============================================================
// ExactFSI (single receiver query, index 0)
// ============================================================

std::vector<std::pair<int, int>> ExactFSI(
    const std::vector<std::vector<double>>& receiverSet,
    const std::vector<std::vector<double>>& senderSet,
    double threshold) {
    std::vector<std::pair<int, int>> result;
    int R = static_cast<int>(receiverSet.size());
    int S = static_cast<int>(senderSet.size());
    for (int r = 0; r < R; ++r)
        for (int s = 0; s < S; ++s) {
            double dot = 0;
            for (int j = 0; j < (int)receiverSet[r].size(); ++j)
                dot += receiverSet[r][j] * senderSet[s][j];
            if (dot >= threshold) result.emplace_back(r, s);
        }
    return result;
}

// ============================================================
// HNSW Index
// ============================================================

hnswlib::HierarchicalNSW<float>* BuildHNSWIndex(
    const std::vector<std::vector<double>>& database,
    int dim, int M, int efConstruction) {
    auto* space = new hnswlib::InnerProductSpace(dim);
    auto* index = new hnswlib::HierarchicalNSW<float>(
        space, database.size(), M, efConstruction);
    for (size_t i = 0; i < database.size(); ++i) {
        std::vector<float> v(database[i].begin(), database[i].end());
        index->addPoint(v.data(), i);
    }
    return index;
}

void SaveHNSWIndex(hnswlib::HierarchicalNSW<float>* index,
                   const std::string& filename) {
    index->saveIndex(filename);
}

hnswlib::HierarchicalNSW<float>* LoadHNSWIndex(
    const std::string& filename, int dim,
    hnswlib::SpaceInterface<float>** spaceOut) {
    auto* space = new hnswlib::InnerProductSpace(dim);
    if (spaceOut) *spaceOut = space;
    return new hnswlib::HierarchicalNSW<float>(space, filename);
}

// ============================================================
// K-means
// ============================================================

static double dot(const std::vector<double>& a, const std::vector<double>& b) {
    double s = 0;
    for (size_t i = 0; i < a.size(); ++i) s += a[i] * b[i];
    return s;
}

static void normalize(std::vector<double>& v) {
    double n = std::sqrt(dot(v, v));
    if (n > 1e-12) for (auto& x : v) x /= n;
}

void BuildKMeans(const std::vector<std::vector<double>>& database,
                 int K, int maxIter,
                 std::vector<std::vector<double>>& centroids,
                 std::vector<std::vector<int>>& clusters) {
    int N = static_cast<int>(database.size());
    int d = static_cast<int>(database[0].size());
    // Init: pick K random points
    std::mt19937 rng(12345);
    std::vector<int> perm(N);
    std::iota(perm.begin(), perm.end(), 0);
    std::shuffle(perm.begin(), perm.end(), rng);
    centroids.assign(K, std::vector<double>(d, 0.0));
    for (int k = 0; k < K; ++k) centroids[k] = database[perm[k]];

    std::vector<int> assign(N, 0);
    for (int iter = 0; iter < maxIter; ++iter) {
        // Assignment
        for (int i = 0; i < N; ++i) {
            int best = 0; double bestSim = -1e18;
            for (int k = 0; k < K; ++k) {
                double s = dot(database[i], centroids[k]);
                if (s > bestSim) { bestSim = s; best = k; }
            }
            assign[i] = best;
        }
        // Update
        std::vector<std::vector<double>> nc(K, std::vector<double>(d, 0.0));
        std::vector<int> cnt(K, 0);
        for (int i = 0; i < N; ++i) {
            int k = assign[i]; cnt[k]++;
            for (int j = 0; j < d; ++j) nc[k][j] += database[i][j];
        }
        for (int k = 0; k < K; ++k) { if (cnt[k] > 0) normalize(nc[k]); }
        centroids = nc;
    }
    // Build clusters
    clusters.assign(K, {});
    for (int i = 0; i < N; ++i) clusters[assign[i]].push_back(i);
}

void SaveCentroids(const std::vector<std::vector<double>>& centroids,
                   const std::string& filename) {
    std::ofstream f(filename);
    for (const auto& c : centroids) {
        for (size_t i = 0; i < c.size(); ++i) f << (i ? "," : "") << c[i];
        f << "\n";
    }
}

void LoadCentroids(const std::string& filename,
                   std::vector<std::vector<double>>& centroids) {
    centroids.clear();
    std::ifstream f(filename);
    std::string line;
    while (std::getline(f, line)) {
        if (line.empty()) continue;
        auto& v = centroids.emplace_back();
        std::replace(line.begin(), line.end(), ',', ' ');
        std::istringstream iss(line);
        double x;
        while (iss >> x) v.push_back(x);
    }
}

// ============================================================
// GatherClusterCandidates
// ============================================================

std::vector<std::vector<double>> GatherClusterCandidates(
    const std::vector<std::vector<double>>& database,
    const std::vector<std::vector<int>>& clusters,
    const std::vector<int>& selectedClusters,
    int& maxBucketSize) {
    // Find max bucket size among selected clusters
    maxBucketSize = 0;
    for (int ci : selectedClusters)
        maxBucketSize = std::max(maxBucketSize,
                                  static_cast<int>(clusters[ci].size()));

    int dim = static_cast<int>(database[0].size());
    std::vector<std::vector<double>> result;
    for (int ci : selectedClusters)
        for (int idx : clusters[ci])
            result.push_back(database[idx]);

    return result;
}
