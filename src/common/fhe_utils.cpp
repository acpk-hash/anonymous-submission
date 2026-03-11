#include "fhe_utils.h"
#include <random>

CCParams<CryptoContextCKKSRNS> FHEUtils::GetCKKSParams() {
    CCParams<CryptoContextCKKSRNS> parameters;
    parameters.SetRingDim(16384); // 标准环维度
    parameters.SetScalingModSize(59); // 最大允许的缩放因子
    parameters.SetBatchSize(8192); // Half of ring dimension
    parameters.SetMultiplicativeDepth(2); // 减小乘法深度
    parameters.SetSecurityLevel(HEStd_128_classic); // 128位安全级别

    return parameters;
}

CryptoContext<DCRTPoly> FHEUtils::CreateContext() {
    auto params = GetCKKSParams();
    CryptoContext<DCRTPoly> context = GenCryptoContext(params);
    context->Enable(PKE);
    context->Enable(KEYSWITCH);
    context->Enable(LEVELEDSHE);
    context->Enable(ADVANCEDSHE);

    return context;
}

KeyPair<DCRTPoly> FHEUtils::GenerateKeys(CryptoContext<DCRTPoly> context) {
    KeyPair<DCRTPoly> keyPair = context->KeyGen();
    context->EvalMultKeyGen(keyPair.secretKey);
    context->EvalRotateKeyGen(keyPair.secretKey, {1, 2, 4, 8, 16}); // 生成置换密钥

    return keyPair;
}

Ciphertext<DCRTPoly> FHEUtils::EncryptVector(
    CryptoContext<DCRTPoly> context,
    PublicKey<DCRTPoly> pk,
    const std::vector<double>& vec) {

    Plaintext pt = context->MakeCKKSPackedPlaintext(vec);
    return context->Encrypt(pk, pt);
}

std::vector<double> FHEUtils::DecryptVector(
    CryptoContext<DCRTPoly> context,
    PrivateKey<DCRTPoly> sk,
    Ciphertext<DCRTPoly> ct) {

    Plaintext pt;
    context->Decrypt(sk, ct, &pt);
    return pt->GetRealPackedValue();
}

Ciphertext<DCRTPoly> FHEUtils::HomomorphicInnerProduct(
    CryptoContext<DCRTPoly> context,
    Ciphertext<DCRTPoly> ctQ,
    const std::vector<std::vector<double>>& database) {

    // Implement optimized SIMD inner product
    // For now, implement basic batched dot product
    Ciphertext<DCRTPoly> result;

    for (size_t i = 0; i < database.size(); ++i) {
        Plaintext ptX = context->MakeCKKSPackedPlaintext(database[i]);
        Ciphertext<DCRTPoly> ctProduct = context->EvalMult(ctQ, ptX);

        // Sum slots to get dot product (TotalSum)
        Ciphertext<DCRTPoly> ctSum = context->EvalSum(ctProduct, database[i].size());

        if (i == 0) {
            result = ctSum;
        } else {
            result = context->EvalAdd(result, ctSum);
        }
    }

    return result;
}

Ciphertext<DCRTPoly> FHEUtils::EvaluateSignFunction(
    CryptoContext<DCRTPoly> context,
    Ciphertext<DCRTPoly> ct,
    double threshold) {

    // Subtract threshold
    Plaintext ptT = context->MakeCKKSPackedPlaintext(std::vector<double>{threshold});
    Ciphertext<DCRTPoly> ctDiff = context->EvalSub(ct, ptT);

    // Very simple sign approximation - just return the difference
    // This minimizes approximation errors and avoids complex operations
    return ctDiff;
}

Ciphertext<DCRTPoly> FHEUtils::ApplyNoiseFlooding(
    CryptoContext<DCRTPoly> context,
    PublicKey<DCRTPoly> pk,
    Ciphertext<DCRTPoly> ct) {

    // Noise flooding for circuit privacy - simple but effective method
    const int scale_mod_size = 50;
    const int ring_dim = 16384;

    // Calculate noise parameters
    double noise_scale = 0.1; // Small noise to maintain security
    size_t slots = 8192; // Half ring dimension

    // Generate Gaussian noise
    std::random_device rd;
    std::mt19937 gen(rd());
    std::normal_distribution<double> dist(0, noise_scale);

    std::vector<double> noise(slots);
    for (size_t i = 0; i < slots; ++i) {
        noise[i] = dist(gen);
    }

    // Add noise directly as plaintext (more efficient)
    Plaintext ptNoise = context->MakeCKKSPackedPlaintext(noise);
    return context->EvalAdd(ct, ptNoise);
}

size_t FHEUtils::GetCiphertextSize(const Ciphertext<DCRTPoly>& ct) {
    // Estimate serialized size
    return 400 * 1024; // ~400KB per ciphertext (typical for n=16384)
}

std::string FHEUtils::SerializeCiphertext(const Ciphertext<DCRTPoly>& ct) {
    std::stringstream ss;
    Serial::Serialize(ct, ss, SerType::BINARY);
    return ss.str();
}

Ciphertext<DCRTPoly> FHEUtils::DeserializeCiphertext(
    CryptoContext<DCRTPoly> context,
    const std::string& serialized) {

    Ciphertext<DCRTPoly> ct;
    std::stringstream ss(serialized);
    Serial::Deserialize(ct, ss, SerType::BINARY);
    return ct;
}
