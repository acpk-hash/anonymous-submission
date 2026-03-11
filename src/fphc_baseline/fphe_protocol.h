#ifndef FPHE_PROTOCOL_H
#define FPHE_PROTOCOL_H

#include "../utils/fhe_utils.h"
#include "../utils/data_generator.h"
#include "../utils/evaluation.h"
#include <vector>

class FPHEServer {
public:
    FPHEServer(const std::vector<std::vector<double>>& database)
        : database_(database) {}

    // Offline phase: Preprocess and encrypt database
    void OfflinePhase();

    // Online phase: Process encrypted query and return encrypted results
    std::vector<Ciphertext<DCRTPoly>> OnlinePhase(
        Ciphertext<DCRTPoly> encryptedQuery,
        double threshold = 0.7);

    // Get precomputed encrypted database (for serialization)
    const std::vector<Ciphertext<DCRTPoly>>& GetEncryptedDatabase() const {
        return encryptedDatabase_;
    }

    // Performance metrics
    double GetOfflineTime() const { return offlineTimeMs_; }
    double GetOnlineTime() const { return onlineTimeMs_; }
    double GetCommunication() const { return communicationMB_; }

private:
    std::vector<std::vector<double>> database_;
    std::vector<Ciphertext<DCRTPoly>> encryptedDatabase_;
    CryptoContext<DCRTPoly> context_;
    double offlineTimeMs_ = 0;
    double onlineTimeMs_ = 0;
    double communicationMB_ = 0;
};

class FPHEClient {
public:
    FPHEClient() {}

    // Initialize crypto context and generate keys
    void Initialize();

    // Offline phase: Receive encrypted database from server
    void OfflinePhase(const std::vector<Ciphertext<DCRTPoly>>& encryptedDatabase);

    // Online phase: Encrypt query and send to server
    Ciphertext<DCRTPoly> EncryptQuery(const std::vector<double>& query);

    // Decrypt and decode server response
    std::vector<bool> DecryptResults(const std::vector<Ciphertext<DCRTPoly>>& encryptedResults);

    // Get keys (for simulation)
    const PublicKey<DCRTPoly>& GetPublicKey() const { return publicKey_; }
    const PrivateKey<DCRTPoly>& GetPrivateKey() const { return privateKey_; }
    CryptoContext<DCRTPoly> GetContext() const { return context_; }

private:
    CryptoContext<DCRTPoly> context_;
    PublicKey<DCRTPoly> publicKey_;
    PrivateKey<DCRTPoly> privateKey_;
    Evaluation::Timer timer_;
};

class FPHETestbed {
public:
    FPHETestbed(const std::vector<std::vector<double>>& database,
                const std::vector<std::vector<double>>& queries,
                double threshold = 0.7);

    // Run complete protocol and evaluate
    ProtocolMetrics RunProtocol();

private:
    std::vector<std::vector<double>> database_;
    std::vector<std::vector<double>> queries_;
    double threshold_;
    std::vector<std::vector<bool>> groundTruth_;
};

#endif // FPHE_PROTOCOL_H
