#ifndef EVALUATION_H
#define EVALUATION_H

#include <vector>
#include <string>
#include <chrono>
#include <map>

struct ProtocolMetrics {
    double onlineTime;     // Online phase time in milliseconds
    double offlineTime;    // Offline phase time in milliseconds
    double communication;  // Total communication in MB
    double recall;         // Recall@1
    double precision;      // Precision@1
    double f1Score;        // F1 score
    size_t matchesFound;   // Number of matches found
    size_t totalQueries;   // Total number of queries
};

struct BenchmarkResult {
    std::string protocolName;
    size_t datasetSize;
    ProtocolMetrics metrics;
};

class Evaluation {
public:
    // Evaluate protocol performance
    static ProtocolMetrics EvaluateProtocol(
        const std::vector<std::vector<double>>& database,
        const std::vector<std::vector<double>>& queries,
        const std::vector<std::vector<bool>>& groundTruth,
        const std::vector<std::vector<bool>>& protocolResults,
        double onlineTimeMs,
        double offlineTimeMs,
        double communicationMB);

    // Generate ground truth for queries
    static std::vector<std::vector<bool>> GenerateGroundTruth(
        const std::vector<std::vector<double>>& database,
        const std::vector<std::vector<double>>& queries,
        double threshold = 0.7);

    // Save evaluation results to CSV
    static void SaveResultsToCSV(
        const std::vector<BenchmarkResult>& results,
        const std::string& filename);

    // Print results to console
    static void PrintResults(const std::vector<BenchmarkResult>& results);

    // Helper for time measurements
    class Timer {
    public:
        Timer() : start_(std::chrono::high_resolution_clock::now()) {}

        double Elapsed() const {
            auto end = std::chrono::high_resolution_clock::now();
            std::chrono::duration<double, std::milli> duration = end - start_;
            return duration.count();
        }

        void Reset() {
            start_ = std::chrono::high_resolution_clock::now();
        }

    private:
        std::chrono::high_resolution_clock::time_point start_;
    };
};

#endif // EVALUATION_H
