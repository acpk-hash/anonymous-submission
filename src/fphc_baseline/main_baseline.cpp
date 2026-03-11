#include "fphe_protocol.h"
#include <iostream>
#include <iomanip>

int main(int argc, char* argv[]) {
    // Parse command line arguments
    size_t datasetSize = 1024; // Default: 2^10
    size_t queryCount = 10;
    double threshold = 0.7;

    if (argc > 1) {
        datasetSize = static_cast<size_t>(std::stoi(argv[1]));
    }

    if (argc > 2) {
        queryCount = static_cast<size_t>(std::stoi(argv[2]));
    }

    if (argc > 3) {
        threshold = std::stod(argv[3]);
    }

    std::cout << "=== FPHE Baseline Protocol Evaluation ===" << std::endl;
    std::cout << "Parameters:" << std::endl;
    std::cout << "  - Dataset size: " << datasetSize << std::endl;
    std::cout << "  - Query count: " << queryCount << std::endl;
    std::cout << "  - Threshold: " << threshold << std::endl;
    std::cout << std::endl;

    // Generate test data
    std::cout << "Generating test data..." << std::endl;
    auto database = DataGenerator::GenerateFaceNetData(datasetSize);
    auto queries = DataGenerator::GenerateQueries(database, queryCount);
    std::cout << "Generated " << database.size() << " database entries and "
              << queries.size() << " queries" << std::endl;
    std::cout << std::endl;

    // Run protocol
    std::cout << "Running FPHE protocol..." << std::endl;
    FPHETestbed testbed(database, queries, threshold);
    ProtocolMetrics metrics = testbed.RunProtocol();

    // Print results
    std::cout << "\n=== Results ===" << std::endl;
    std::cout << std::fixed << std::setprecision(2);
    std::cout << "Offline Time: " << metrics.offlineTime << " ms" << std::endl;
    std::cout << "Online Time: " << metrics.onlineTime << " ms" << std::endl;
    std::cout << "Communication: " << metrics.communication << " MB" << std::endl;
    std::cout << "Recall: " << std::fixed << std::setprecision(4) << metrics.recall << std::endl;
    std::cout << "Precision: " << std::fixed << std::setprecision(4) << metrics.precision << std::endl;
    std::cout << "F1 Score: " << std::fixed << std::setprecision(4) << metrics.f1Score << std::endl;
    std::cout << "Matches Found: " << metrics.matchesFound << " / " << metrics.totalQueries << std::endl;

    // Save results to file
    std::vector<BenchmarkResult> results;
    BenchmarkResult result;
    result.protocolName = "FPHE-Baseline";
    result.datasetSize = datasetSize;
    result.metrics = metrics;
    results.push_back(result);

    std::string filename = "fphe_baseline_results_N" + std::to_string(datasetSize) +
                          "_Q" + std::to_string(queryCount) + ".csv";
    Evaluation::SaveResultsToCSV(results, filename);
    std::cout << "\nResults saved to " << filename << std::endl;

    return 0;
}
