#ifndef DATA_GENERATOR_H
#define DATA_GENERATOR_H

#include <vector>
#include <string>

class DataGenerator {
public:
    // Generate FaceNet-like 512-dimensional vectors on unit sphere
    static std::vector<std::vector<double>> GenerateFaceNetData(size_t n, size_t d = 512);

    // Generate query vectors similar to database (with some noise)
    static std::vector<std::vector<double>> GenerateQueries(
        const std::vector<std::vector<double>>& database,
        size_t queryCount,
        double noiseLevel = 0.1);

    // Normalize vector to unit sphere
    static std::vector<double> Normalize(const std::vector<double>& vec);

    // Load data from CSV file
    static std::vector<std::vector<double>> LoadFromCSV(const std::string& filename);

    // Save data to CSV file
    static void SaveToCSV(const std::vector<std::vector<double>>& data, const std::string& filename);

    // Compute cosine similarity between two vectors
    static double CosineSimilarity(const std::vector<double>& a, const std::vector<double>& b);
};

#endif // DATA_GENERATOR_H
