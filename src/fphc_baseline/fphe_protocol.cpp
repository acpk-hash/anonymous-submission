#include "fphe_protocol.h"

void FPHEServer::OfflinePhase() {
    Evaluation::Timer timer;

    // Create context (simplified - in real protocol, parameters would be agreed)
    context_ = FHEUtils::CreateContext();

    // Generate dummy keys for precomputation (in real protocol, use client's public key)
    auto keys = FHEUtils::GenerateKeys(context_);

    // Encrypt entire database
    encryptedDatabase_.reserve(database_.size());
    for (const auto& entry : database_) {
        Ciphertext<DCRTPoly> ct = FHEUtils::EncryptVector(context_, keys.publicKey, entry);
        encryptedDatabase_.push_back(ct);
    }

    offlineTimeMs_ = timer.Elapsed();
}

std::vector<Ciphertext<DCRTPoly>> FPHEServer::OnlinePhase(
    Ciphertext<DCRTPoly> encryptedQuery,
    double threshold) {

    Evaluation::Timer timer;
    std::vector<Ciphertext<DCRTPoly>> results;
    results.reserve(encryptedDatabase_.size());

    // For each encrypted entry, compute encrypted dot product and sign
    for (const auto& ctX : encryptedDatabase_) {
        // Compute homomorphic inner product
        Ciphertext<DCRTPoly> ctDot = context_->EvalMult(encryptedQuery, ctX);
        Ciphertext<DCRTPoly> ctSum = context_->EvalSum(ctDot, 512); // Fixed dimension

        // Evaluate sign(x - t)
        Ciphertext<DCRTPoly> ctSign = FHEUtils::EvaluateSignFunction(context_, ctSum, threshold);

        // Apply noise flooding
        auto keys = FHEUtils::GenerateKeys(context_); // In real, use client's public key
        Ciphertext<DCRTPoly> ctFlooded = FHEUtils::ApplyNoiseFlooding(context_, keys.publicKey, ctSign);

        results.push_back(ctFlooded);

        // Track communication
        communicationMB_ += FHEUtils::GetCiphertextSize(ctFlooded) / (1024.0 * 1024.0);
    }

    onlineTimeMs_ = timer.Elapsed();
    return results;
}

void FPHEClient::Initialize() {
    context_ = FHEUtils::CreateContext();
    auto keys = FHEUtils::GenerateKeys(context_);
    publicKey_ = keys.publicKey;
    privateKey_ = keys.secretKey;
}

void FPHEClient::OfflinePhase(const std::vector<Ciphertext<DCRTPoly>>& encryptedDatabase) {
    // No client-specific offline phase needed for baseline
}

Ciphertext<DCRTPoly> FPHEClient::EncryptQuery(const std::vector<double>& query) {
    return FHEUtils::EncryptVector(context_, publicKey_, query);
}

std::vector<bool> FPHEClient::DecryptResults(const std::vector<Ciphertext<DCRTPoly>>& encryptedResults) {
    std::vector<bool> results;
    results.reserve(encryptedResults.size());

    for (const auto& ct : encryptedResults) {
        std::vector<double> plain = FHEUtils::DecryptVector(context_, privateKey_, ct);
        bool isMatch = false;

        for (double x : plain) {
            if (x > 0) { // Positive value indicates match
                isMatch = true;
                break;
            }
        }

        results.push_back(isMatch);
    }

    return results;
}

FPHETestbed::FPHETestbed(const std::vector<std::vector<double>>& database,
                         const std::vector<std::vector<double>>& queries,
                         double threshold)
    : database_(database), queries_(queries), threshold_(threshold) {

    groundTruth_ = Evaluation::GenerateGroundTruth(database_, queries_, threshold_);
}

ProtocolMetrics FPHETestbed::RunProtocol() {
    Evaluation::Timer totalTimer;

    // Initialize server and client
    FPHEServer server(database_);
    FPHEClient client;
    client.Initialize();

    // Offline phase
    Evaluation::Timer timer;
    server.OfflinePhase();
    double offlineTimeMs = timer.Elapsed();

    // Precompute encrypted database
    auto encryptedDb = server.GetEncryptedDatabase();

    // Online phase for all queries
    double totalOnlineTime = 0;
    double totalCommunication = 0;
    std::vector<std::vector<bool>> allResults;
    allResults.reserve(queries_.size());

    for (const auto& query : queries_) {
        // Client encrypts query
        Evaluation::Timer queryTimer;
        Ciphertext<DCRTPoly> encryptedQuery = client.EncryptQuery(query);
        double encryptTime = queryTimer.Elapsed();

        // Server processes query
        auto encryptedResults = server.OnlinePhase(encryptedQuery, threshold_);
        totalOnlineTime += server.GetOnlineTime() + encryptTime;
        totalCommunication += server.GetCommunication() +
                             FHEUtils::GetCiphertextSize(encryptedQuery) / (1024.0 * 1024.0);

        // Client decrypts results
        queryTimer.Reset();
        std::vector<bool> decryptedResults = client.DecryptResults(encryptedResults);
        totalOnlineTime += queryTimer.Elapsed();

        allResults.push_back(decryptedResults);
    }

    // Evaluate performance
    ProtocolMetrics metrics = Evaluation::EvaluateProtocol(
        database_,
        queries_,
        groundTruth_,
        allResults,
        totalOnlineTime,
        offlineTimeMs,
        totalCommunication
    );

    return metrics;
}
