#include "evaluation.h"
#include <fstream>
#include <iostream>
#include <iomanip>
#include <cmath>

ProtocolMetrics Evaluation::EvaluateProtocol(
    const std::vector<std::vector<double>>& database,
    const std::vector<std::vector<double>>& queries,
    const std::vector<std::vector<bool>>& groundTruth,
    const std::vector<std::vector<bool>>& protocolResults,
    double onlineTimeMs,
    double offlineTimeMs,
    double communicationMB) {

    ProtocolMetrics metrics;
    metrics.onlineTime = onlineTimeMs;
    metrics.offlineTime = offlineTimeMs;
    metrics.communication = communicationMB;
    metrics.totalQueries = queries.size();
    metrics.matchesFound = 0;

    size_t tp = 0; // True positives
    size_t fp = 0; // False positives
    size_t fn = 0; // False negatives
    size_t tn = 0; // True negatives

    for (size_t i = 0; i < queries.size(); ++i) {
        bool hasMatch = false;

        for (size_t j = 0; j < database.size(); ++j) {
            bool gt = groundTruth[i][j];
            bool pr = protocolResults[i][j];

            if (gt && pr) {
                tp++;
                hasMatch = true;
            } else if (!gt && pr) {
                fp++;
                hasMatch = true;
            } else if (gt && !pr) {
                fn++;
            } else {
                tn++;
            }
        }

        if (hasMatch) {
            metrics.matchesFound++;
        }
    }

    metrics.recall = (tp + fn > 0) ? static_cast<double>(tp) / (tp + fn) : 0.0;
    metrics.precision = (tp + fp > 0) ? static_cast<double>(tp) / (tp + fp) : 0.0;
    metrics.f1Score = (metrics.precision + metrics.recall > 0) ?
        2 * (metrics.precision * metrics.recall) / (metrics.precision + metrics.recall) : 0.0;

    return metrics;
}

std::vector<std::vector<bool>> Evaluation::GenerateGroundTruth(
    const std::vector<std::vector<double>>& database,
    const std::vector<std::vector<double>>& queries,
    double threshold) {

    std::vector<std::vector<bool>> groundTruth;
    groundTruth.reserve(queries.size());

    for (const auto& query : queries) {
        std::vector<bool> matches;
        matches.reserve(database.size());

        for (const auto& entry : database) {
            double dot = 0;
            double normQ = 0;
            double normX = 0;

            for (size_t i = 0; i < query.size(); ++i) {
                dot += query[i] * entry[i];
                normQ += query[i] * query[i];
                normX += entry[i] * entry[i];
            }

            double cosine = dot / (std::sqrt(normQ) * std::sqrt(normX));
            matches.push_back(cosine >= threshold);
        }

        groundTruth.push_back(matches);
    }

    return groundTruth;
}

void Evaluation::SaveResultsToCSV(
    const std::vector<BenchmarkResult>& results,
    const std::string& filename) {

    std::ofstream file(filename);

    file << "Protocol,DatasetSize,OnlineTimeMs,OfflineTimeMs,CommunicationMB,"
         << "Recall,Precision,F1Score,MatchesFound,TotalQueries\n";

    for (const auto& result : results) {
        file << result.protocolName << ","
             << result.datasetSize << ","
             << result.metrics.onlineTime << ","
             << result.metrics.offlineTime << ","
             << result.metrics.communication << ","
             << result.metrics.recall << ","
             << result.metrics.precision << ","
             << result.metrics.f1Score << ","
             << result.metrics.matchesFound << ","
             << result.metrics.totalQueries << "\n";
    }

    file.close();
}

void Evaluation::PrintResults(const std::vector<BenchmarkResult>& results) {
    std::cout << "=== Protocol Benchmark Results ===\n\n";

    std::cout << std::setw(20) << std::left << "Protocol"
              << std::setw(15) << std::right << "DatasetSize"
              << std::setw(15) << std::right << "OnlineTime(ms)"
              << std::setw(15) << std::right << "OfflineTime(ms)"
              << std::setw(15) << std::right << "Comm(MB)"
              << std::setw(10) << std::right << "Recall"
              << std::setw(10) << std::right << "Precision"
              << std::setw(10) << std::right << "F1 Score"
              << std::setw(10) << std::right << "Matches"
              << "\n";

    std::cout << std::string(115, '-') << "\n";

    for (const auto& result : results) {
        std::cout << std::setw(20) << std::left << result.protocolName
                  << std::setw(15) << std::right << result.datasetSize
                  << std::setw(15) << std::right << std::fixed << std::setprecision(2) << result.metrics.onlineTime
                  << std::setw(15) << std::right << std::fixed << std::setprecision(2) << result.metrics.offlineTime
                  << std::setw(15) << std::right << std::fixed << std::setprecision(2) << result.metrics.communication
                  << std::setw(10) << std::right << std::fixed << std::setprecision(4) << result.metrics.recall
                  << std::setw(10) << std::right << std::fixed << std::setprecision(4) << result.metrics.precision
                  << std::setw(10) << std::right << std::fixed << std::setprecision(4) << result.metrics.f1Score
                  << std::setw(10) << std::right << result.metrics.matchesFound
                  << "\n";
    }

    std::cout << "\n";
}
