#ifndef FHE_UTILS_H
#define FHE_UTILS_H

#include "openfhe.h"
#include <vector>
#include <string>

using namespace lbcrypto;

class FHEUtils {
public:
    // CKKS parameters for face recognition (512-dim vectors)
    static CCParams<CryptoContextCKKSRNS> GetCKKSParams();

    // Create crypto context
    static CryptoContext<DCRTPoly> CreateContext();

    // Key generation
    static KeyPair<DCRTPoly> GenerateKeys(CryptoContext<DCRTPoly> context);

    // Encode and encrypt vector
    static Ciphertext<DCRTPoly> EncryptVector(
        CryptoContext<DCRTPoly> context,
        PublicKey<DCRTPoly> pk,
        const std::vector<double>& vec);

    // Decrypt and decode vector
    static std::vector<double> DecryptVector(
        CryptoContext<DCRTPoly> context,
        PrivateKey<DCRTPoly> sk,
        Ciphertext<DCRTPoly> ct);

    // Homomorphic inner product (vectorized)
    static Ciphertext<DCRTPoly> HomomorphicInnerProduct(
        CryptoContext<DCRTPoly> context,
        Ciphertext<DCRTPoly> ctQ,
        const std::vector<std::vector<double>>& database);

    // Sign function evaluation
    static Ciphertext<DCRTPoly> EvaluateSignFunction(
        CryptoContext<DCRTPoly> context,
        Ciphertext<DCRTPoly> ct,
        double threshold = 0.7);

    // Noise flooding for circuit privacy
    static Ciphertext<DCRTPoly> ApplyNoiseFlooding(
        CryptoContext<DCRTPoly> context,
        PublicKey<DCRTPoly> pk,
        Ciphertext<DCRTPoly> ct);

    // Get ciphertext size in bytes
    static size_t GetCiphertextSize(const Ciphertext<DCRTPoly>& ct);

    // Serialization
    static std::string SerializeCiphertext(const Ciphertext<DCRTPoly>& ct);
    static Ciphertext<DCRTPoly> DeserializeCiphertext(
        CryptoContext<DCRTPoly> context,
        const std::string& serialized);
};

#endif // FHE_UTILS_H
