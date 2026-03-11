#ifndef SCHEMEC_CONSTRUCTION_H
#define SCHEMEC_CONSTRUCTION_H

#include <vector>
#include <string>
#include <utility>

#include "../lib/hnswlib/hnswlib/hnswlib.h"

// ============================================================
// Data Generation & File I/O
// ============================================================

void MakeDataSample(int dim, int receiverSetSize, int senderSetSize);

void LoadFlatDatabase(std::vector<std::vector<double>>& receiverFlat,
                      std::vector<std::vector<double>>& senderFlat,
                      int& setSizeR, int& setSizeS);

std::vector<std::pair<int, int>> ExactFSI(
    const std::vector<std::vector<double>>& receiverSet,
    const std::vector<std::vector<double>>& senderSet,
    double threshold);

// ============================================================
// HNSW Index (for Scheme C-H)
// ============================================================

hnswlib::HierarchicalNSW<float>* BuildHNSWIndex(
    const std::vector<std::vector<double>>& database,
    int dim, int M = 16, int efConstruction = 200);

void SaveHNSWIndex(hnswlib::HierarchicalNSW<float>* index,
                   const std::string& filename);

hnswlib::HierarchicalNSW<float>* LoadHNSWIndex(
    const std::string& filename, int dim,
    hnswlib::SpaceInterface<float>** spaceOut = nullptr);

// ============================================================
// K-means (for Scheme C-K)
// ============================================================

void BuildKMeans(const std::vector<std::vector<double>>& database,
                 int K, int maxIter,
                 std::vector<std::vector<double>>& centroids,
                 std::vector<std::vector<int>>& clusters);

void SaveCentroids(const std::vector<std::vector<double>>& centroids,
                   const std::string& filename = "centroids_c.txt");

void LoadCentroids(const std::string& filename,
                   std::vector<std::vector<double>>& centroids);

// Gather all vectors in selected clusters (padded uniformly)
std::vector<std::vector<double>> GatherClusterCandidates(
    const std::vector<std::vector<double>>& database,
    const std::vector<std::vector<int>>& clusters,
    const std::vector<int>& selectedClusters,
    int& maxBucketSize);

#endif // SCHEMEC_CONSTRUCTION_H
