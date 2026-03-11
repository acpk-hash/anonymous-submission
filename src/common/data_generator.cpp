#include "data_generator.h"
#include <random>
#include <fstream>
#include <sstream>
#include <cmath>

std::vector<std::vector<double>> DataGenerator::GenerateFaceNetData(size_t n, size_t d) {
    std::random_device rd;
    std::mt19937 gen(rd());
    std::normal_distribution<double> dist(0, 1);

    std::vector<std::vector<double>> data;
    data.reserve(n);

    for (size_t i = 0; i < n; ++i) {
        std::vector<double> vec(d);
        for (size_t j = 0; j < d; ++j) {
            vec[j] = dist(gen);
        }
        data.push_back(Normalize(vec));
    }

    return data;
}

std::vector<std::vector<double>> DataGenerator::GenerateQueries(
    const std::vector<std::vector<double>>& database,
    size_t queryCount,
    double noiseLevel) {

    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<size_t> idxDist(0, database.size() - 1);
    std::normal_distribution<double> noiseDist(0, noiseLevel);

    std::vector<std::vector<double>> queries;
    queries.reserve(queryCount);

    for (size_t i = 0; i < queryCount; ++i) {
        size_t idx = idxDist(gen);
        const auto& baseVec = database[idx];

        std::vector<double> queryVec(baseVec.size());
        for (size_t j = 0; j < baseVec.size(); ++j) {
            queryVec[j] = baseVec[j] + noiseDist(gen);
        }

        queries.push_back(Normalize(queryVec));
    }

    return queries;
}

std::vector<double> DataGenerator::Normalize(const std::vector<double>& vec) {
    double norm = 0;
    for (double x : vec) {
        norm += x * x;
    }
    norm = std::sqrt(norm);

    std::vector<double> result(vec.size());
    for (size_t i = 0; i < vec.size(); ++i) {
        result[i] = vec[i] / norm;
    }

    return result;
}

std::vector<std::vector<double>> DataGenerator::LoadFromCSV(const std::string& filename) {
    std::vector<std::vector<double>> data;
    std::ifstream file(filename);

    if (!file.is_open()) {
        return data;
    }

    std::string line;
    while (std::getline(file, line)) {
        std::vector<double> row;
        std::stringstream ss(line);
        std::string cell;

        while (std::getline(ss, cell, ',')) {
            try {
                row.push_back(std::stod(cell));
            } catch (...) {
                continue;
            }
        }

        if (!row.empty()) {
            data.push_back(row);
        }
    }

    return data;
}

void DataGenerator::SaveToCSV(const std::vector<std::vector<double>>& data, const std::string& filename) {
    std::ofstream file(filename);

    for (const auto& row : data) {
        for (size_t i = 0; i < row.size(); ++i) {
            if (i > 0) {
                file << ",";
            }
            file << row[i];
        }
        file << "\n";
    }
}

double DataGenerator::CosineSimilarity(const std::vector<double>& a, const std::vector<double>& b) {
    double dot = 0;
    double normA = 0;
    double normB = 0;

    for (size_t i = 0; i < a.size(); ++i) {
        dot += a[i] * b[i];
        normA += a[i] * a[i];
        normB += b[i] * b[i];
    }

    if (normA == 0 || normB == 0) {
        return 0;
    }

    return dot / (std::sqrt(normA) * std::sqrt(normB));
}
