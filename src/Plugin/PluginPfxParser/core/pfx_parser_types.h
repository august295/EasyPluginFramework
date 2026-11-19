#ifndef __PFX_PARSER_TYPES_H__
#define __PFX_PARSER_TYPES_H__

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace core
{
/**
 * @brief PFX/P12 解析错误码
 */
enum class PfxError
{
    None,
    Validation,
    InputDecode,
    Asn1Parse,
    Structure,
    UnsupportedAlgorithm,
    Password,
    Decrypt,
    CertificateParse,
    PrivateKeyParse,
    EmptyContent,
};

/**
 * @brief PFX/P12 解析请求
 */
struct PfxParseRequest
{
    std::string pfxData;  // Base64/PEM 文本或二进制 DER 内容
    std::string password; // 密码（UTF-8）
};

/**
 * @brief PFX 中的证书信息
 */
struct PfxCertificateInfo
{
    std::size_t          index              = 0U;
    std::string          subject;
    std::string          issuer;
    std::string          serialNumber;
    std::string          notBefore;
    std::string          notAfter;
    std::string          signatureAlgorithm;
    std::string          publicKeyAlgorithm;
    std::string          fingerprintSha1;
    std::string          friendlyName;
    std::string          localKeyId;
    bool                 hasMatchedPrivateKey = false;
    std::vector<uint8_t> derBytes;
    std::string          pem;
};

/**
 * @brief PFX 中的私钥信息（已解密为 PKCS#8）
 */
struct PfxPrivateKeyInfo
{
    std::size_t          index       = 0U;
    std::string          algorithm;
    std::string          algorithmOid;
    std::size_t          keyBits     = 0U;
    std::string          friendlyName;
    std::string          localKeyId;
    std::string          protectionAlgorithm;
    std::vector<uint8_t> derBytes; // 解密后的 PKCS#8 PrivateKeyInfo
    std::string          pem;
};

/**
 * @brief PFX/P12 解析结果
 */
struct PfxParseResult
{
    bool        success  = false;
    PfxError    error    = PfxError::None;
    std::string message;

    std::size_t parsedBytes            = 0U;
    long        pfxVersion             = 0;
    std::size_t safeContentsCount      = 0U;
    std::size_t encryptedContentsCount = 0U;

    bool        hasMac        = false;
    bool        macVerified   = false;
    std::string macAlgorithm;
    std::string macSalt;
    long        macIterations = 0;
    std::string macDetail;

    std::vector<PfxCertificateInfo> certificates;
    std::vector<PfxPrivateKeyInfo>  privateKeys;
    std::vector<std::string>        notes;
    std::string                     allCertificatesPem;
};
}

#endif
