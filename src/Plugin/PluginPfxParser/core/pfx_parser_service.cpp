#include "pfx_parser_service.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <iomanip>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include <endecode/asn1/asn1.h>
#include <endecode/asn1/asn1_helper.h>
#include <endecode/base64/base64.h>
#include <endecode/sha1/sha1.h>

#include "pfx_crypto.h"

namespace
{
namespace oid
{
constexpr const char* kData            = "1.2.840.113549.1.7.1";
constexpr const char* kSignedData      = "1.2.840.113549.1.7.2";
constexpr const char* kEncryptedData   = "1.2.840.113549.1.7.6";
constexpr const char* kPbeSha1ThreeDes = "1.2.840.113549.1.12.1.3";
constexpr const char* kPbeSha1TwoDes   = "1.2.840.113549.1.12.1.4";
constexpr const char* kPbeSha1Rc2_128  = "1.2.840.113549.1.12.1.5";
constexpr const char* kPbeSha1Rc2_40   = "1.2.840.113549.1.12.1.6";
constexpr const char* kPbes2            = "1.2.840.113549.1.5.13";
constexpr const char* kPbkdf2           = "1.2.840.113549.1.5.12";
constexpr const char* kHmacWithSha1     = "1.2.840.113549.2.7";
constexpr const char* kHmacWithSha224   = "1.2.840.113549.2.8";
constexpr const char* kHmacWithSha256   = "1.2.840.113549.2.9";
constexpr const char* kHmacWithSha384   = "1.2.840.113549.2.10";
constexpr const char* kHmacWithSha512   = "1.2.840.113549.2.11";
constexpr const char* kAes128Cbc        = "2.16.840.1.101.3.4.1.2";
constexpr const char* kAes192Cbc        = "2.16.840.1.101.3.4.1.22";
constexpr const char* kAes256Cbc        = "2.16.840.1.101.3.4.1.42";
constexpr const char* kDesEde3Cbc       = "1.2.840.113549.3.7";
constexpr const char* kDesCbc           = "1.3.14.3.2.7";
constexpr const char* kSha1             = "1.3.14.3.2.26";
constexpr const char* kSha256           = "2.16.840.1.101.3.4.2.1";
constexpr const char* kKeyBag           = "1.2.840.113549.1.12.10.1.1";
constexpr const char* kShroudedKeyBag   = "1.2.840.113549.1.12.10.1.2";
constexpr const char* kCertBag          = "1.2.840.113549.1.12.10.1.3";
constexpr const char* kCrlBag           = "1.2.840.113549.1.12.10.1.4";
constexpr const char* kSecretBag        = "1.2.840.113549.1.12.10.1.5";
constexpr const char* kSafeContentsBag  = "1.2.840.113549.1.12.10.1.6";
constexpr const char* kX509Certificate  = "1.2.840.113549.1.9.22.1";
constexpr const char* kSdsiCertificate  = "1.2.840.113549.1.9.22.2";
constexpr const char* kFriendlyName     = "1.2.840.113549.1.9.20";
constexpr const char* kLocalKeyId       = "1.2.840.113549.1.9.21";
constexpr const char* kRsaEncryption    = "1.2.840.113549.1.1.1";
constexpr const char* kEcPublicKey      = "1.2.840.10045.2.1";
constexpr const char* kSm2              = "1.2.156.10197.1.301";
constexpr const char* kDsa              = "1.2.840.10040.4.1";
constexpr const char* kEd25519          = "1.3.101.112";
constexpr const char* kEd448            = "1.3.101.113";
constexpr const char* kX25519           = "1.3.101.110";
constexpr const char* kX448             = "1.3.101.111";
}

constexpr std::size_t kMaxSafeContentsDepth = 8U;

struct Asn1TreeDeleter
{
    void operator()(easy_asn1_tree_st* node) const
    {
        if (node != nullptr)
        {
            easy_asn1_free_tree(node);
        }
    }
};

using Asn1TreePtr = std::unique_ptr<easy_asn1_tree_st, Asn1TreeDeleter>;

struct BagAttributes
{
    std::string friendlyName;
    std::string localKeyId;
};

struct PbeOutcome
{
    bool                 ok          = false;
    bool                 unsupported = false;
    std::string          algorithmName;
    std::string          error;
    std::vector<uint8_t> plainText;
};

struct ParseContext
{
    core::PfxParseResult result;
    std::vector<uint8_t> passwordBytes;    // BMPString 编码（PKCS#12 KDF / MAC）
    std::vector<uint8_t> rawPasswordBytes; // 原始 UTF-8 字节（PBES2/PBKDF2）
};

std::string trimEdges(const std::string& text)
{
    const auto begin = std::find_if_not(text.begin(), text.end(), [](const unsigned char ch) { return std::isspace(ch) != 0; });
    if (begin == text.end())
    {
        return "";
    }
    const auto end = std::find_if_not(text.rbegin(), text.rend(), [](const unsigned char ch) { return std::isspace(ch) != 0; }).base();
    return std::string(begin, end);
}

std::string bytesToHex(const uint8_t* data, const std::size_t length)
{
    if (data == nullptr || length == 0U)
    {
        return "";
    }

    std::ostringstream stream;
    stream << std::uppercase << std::hex << std::setfill('0');
    for (std::size_t index = 0; index < length; ++index)
    {
        stream << std::setw(2) << static_cast<int>(data[index]);
        if (index + 1U < length)
        {
            stream << ':';
        }
    }
    return stream.str();
}

std::string bytesToHexCompact(const uint8_t* data, const std::size_t length)
{
    if (data == nullptr || length == 0U)
    {
        return "";
    }

    std::ostringstream stream;
    stream << std::uppercase << std::hex << std::setfill('0');
    for (std::size_t index = 0; index < length; ++index)
    {
        stream << std::setw(2) << static_cast<int>(data[index]);
    }
    return stream.str();
}

std::string derToPem(const std::vector<uint8_t>& der, const std::string& label)
{
    if (der.empty())
    {
        return "";
    }

    std::vector<char> base64(BASE64_ENCODE_OUT_SIZE(der.size()) + 1U, 0);
    const std::size_t encodedLength = base64_encode(der.data(), der.size(), base64.data());
    if (encodedLength == 0U)
    {
        return "";
    }

    std::string pem = "-----BEGIN " + label + "-----\n";
    for (std::size_t offset = 0; offset < encodedLength; offset += 64U)
    {
        pem.append(base64.data() + offset, std::min<std::size_t>(64U, encodedLength - offset));
        pem.push_back('\n');
    }
    pem += "-----END " + label + "-----\n";
    return pem;
}

Asn1TreePtr parseDer(const std::vector<uint8_t>& der)
{
    if (der.empty())
    {
        return Asn1TreePtr();
    }

    auto* node = static_cast<easy_asn1_tree_st*>(std::malloc(sizeof(easy_asn1_tree_st)));
    if (node == nullptr)
    {
        return Asn1TreePtr();
    }

    easy_asn1_parse(der.data(), der.size(), 0U, 0U, &node);
    return Asn1TreePtr(node);
}

const easy_asn1_tree_st* childAt(const easy_asn1_tree_st* node, const std::size_t index)
{
    if (node == nullptr)
    {
        return nullptr;
    }
    return easy_asn1_get_tree_item(node, index);
}

std::vector<uint8_t> nodeValue(const easy_asn1_tree_st* node)
{
    if (node == nullptr || node->value.value == nullptr || node->value.length == 0U)
    {
        return std::vector<uint8_t>();
    }
    return std::vector<uint8_t>(node->value.value, node->value.value + node->value.length);
}

/**
 * @brief 取出节点在源缓冲区中的完整 DER 编码
 *
 * 不能直接使用 easy_asn1_serialize：endecode 会把 OCTET STRING / BIT STRING
 * 内部可解析的内容当作子节点，序列化时只输出子节点而丢失外层标记。
 */
std::vector<uint8_t> nodeDer(const std::vector<uint8_t>& source, const easy_asn1_tree_st* node)
{
    if (node == nullptr || source.empty() || node->offset + 2U > source.size())
    {
        return std::vector<uint8_t>();
    }

    const uint8_t* header = source.data() + node->offset;
    std::size_t    lengthField = 1U;
    if ((header[1] & 0x80U) != 0U)
    {
        lengthField += header[1] & 0x7FU;
    }

    const std::size_t total = 1U + lengthField + node->value.length;
    if (node->offset + total > source.size())
    {
        return std::vector<uint8_t>();
    }

    return std::vector<uint8_t>(source.begin() + static_cast<std::ptrdiff_t>(node->offset),
                                source.begin() + static_cast<std::ptrdiff_t>(node->offset + total));
}

/**
 * @brief 将二进制 OID 转换为点分字符串（endecode 的 oid_to_string 不支持多字节首段）
 */
std::string oidToString(const uint8_t* data, const std::size_t length)
{
    if (data == nullptr || length == 0U)
    {
        return "";
    }

    std::vector<uint64_t> parts;
    uint64_t              value = 0U;
    for (std::size_t index = 0; index < length; ++index)
    {
        value = (value << 7) | static_cast<uint64_t>(data[index] & 0x7FU);
        if ((data[index] & 0x80U) == 0U)
        {
            parts.push_back(value);
            value = 0U;
        }
    }
    if (parts.empty())
    {
        return "";
    }

    std::ostringstream stream;
    const uint64_t     first = parts[0];
    if (first < 40U)
    {
        stream << "0." << first;
    }
    else if (first < 80U)
    {
        stream << "1." << (first - 40U);
    }
    else
    {
        stream << "2." << (first - 80U);
    }
    for (std::size_t index = 1; index < parts.size(); ++index)
    {
        stream << '.' << parts[index];
    }
    return stream.str();
}

std::string nodeOid(const easy_asn1_tree_st* node)
{
    if (node == nullptr || node->value.tag != EASY_ASN1_OBJECT)
    {
        return "";
    }
    return oidToString(node->value.value, node->value.length);
}

std::string utf16beToUtf8(const uint8_t* data, const std::size_t length)
{
    std::string result;
    for (std::size_t index = 0; index + 1U < length; index += 2U)
    {
        uint32_t codePoint = (static_cast<uint32_t>(data[index]) << 8) | data[index + 1U];
        if (codePoint >= 0xD800U && codePoint <= 0xDBFFU && index + 3U < length)
        {
            const uint32_t low = (static_cast<uint32_t>(data[index + 2U]) << 8) | data[index + 3U];
            if (low >= 0xDC00U && low <= 0xDFFFU)
            {
                codePoint = 0x10000U + ((codePoint - 0xD800U) << 10) + (low - 0xDC00U);
                index += 2U;
            }
        }

        if (codePoint < 0x80U)
        {
            result.push_back(static_cast<char>(codePoint));
        }
        else if (codePoint < 0x800U)
        {
            result.push_back(static_cast<char>(0xC0U | (codePoint >> 6)));
            result.push_back(static_cast<char>(0x80U | (codePoint & 0x3FU)));
        }
        else if (codePoint < 0x10000U)
        {
            result.push_back(static_cast<char>(0xE0U | (codePoint >> 12)));
            result.push_back(static_cast<char>(0x80U | ((codePoint >> 6) & 0x3FU)));
            result.push_back(static_cast<char>(0x80U | (codePoint & 0x3FU)));
        }
        else
        {
            result.push_back(static_cast<char>(0xF0U | (codePoint >> 18)));
            result.push_back(static_cast<char>(0x80U | ((codePoint >> 12) & 0x3FU)));
            result.push_back(static_cast<char>(0x80U | ((codePoint >> 6) & 0x3FU)));
            result.push_back(static_cast<char>(0x80U | (codePoint & 0x3FU)));
        }
    }
    return result;
}

std::string asn1ValueToText(const easy_asn1_tree_st* node)
{
    if (node == nullptr || node->value.value == nullptr || node->value.length == 0U)
    {
        return "";
    }

    if (node->value.tag == EASY_ASN1_BMPSTRING)
    {
        return utf16beToUtf8(node->value.value, node->value.length);
    }

    if (easy_asn1_print_string_try(node->value.value, node->value.length) == 1)
    {
        return std::string(reinterpret_cast<const char*>(node->value.value), node->value.length);
    }

    return bytesToHex(node->value.value, node->value.length);
}

std::string formatAsn1Time(const easy_asn1_tree_st* node)
{
    if (node == nullptr || node->value.value == nullptr || node->value.length == 0U)
    {
        return "";
    }

    char buffer[32] = {0};
    if (node->value.tag == EASY_ASN1_UTCTIME)
    {
        convertUTCTimeToStandard(reinterpret_cast<const char*>(node->value.value), node->value.length, 8U, buffer);
    }
    else if (node->value.tag == EASY_ASN1_GENERALIZEDTIME)
    {
        convertGeneralizedTimeToStandard(reinterpret_cast<const char*>(node->value.value), node->value.length, 8U, buffer);
    }
    else
    {
        return asn1ValueToText(node);
    }

    if (buffer[0] == '\0')
    {
        return asn1ValueToText(node);
    }
    return buffer;
}

std::string attributeShortName(const std::string& oidString)
{
    static const std::map<std::string, std::string> kShortNames = {
        {"2.5.4.3", "CN"},
        {"2.5.4.4", "SN"},
        {"2.5.4.5", "serialNumber"},
        {"2.5.4.6", "C"},
        {"2.5.4.7", "L"},
        {"2.5.4.8", "ST"},
        {"2.5.4.9", "STREET"},
        {"2.5.4.10", "O"},
        {"2.5.4.11", "OU"},
        {"2.5.4.12", "title"},
        {"2.5.4.42", "GN"},
        {"0.9.2342.19200300.100.1.1", "UID"},
        {"0.9.2342.19200300.100.1.25", "DC"},
        {"1.2.840.113549.1.9.1", "E"},
    };

    const auto iterator = kShortNames.find(oidString);
    return iterator == kShortNames.end() ? oidString : iterator->second;
}

std::string formatName(const easy_asn1_tree_st* nameNode)
{
    if (nameNode == nullptr)
    {
        return "";
    }

    std::string result;
    for (const easy_asn1_tree_st* rdnNode = nameNode->first_child; rdnNode != nullptr; rdnNode = rdnNode->next_sibling)
    {
        std::string rdnText;
        for (const easy_asn1_tree_st* attributeNode = rdnNode->first_child; attributeNode != nullptr;
             attributeNode                         = attributeNode->next_sibling)
        {
            const easy_asn1_tree_st* typeNode  = childAt(attributeNode, 0U);
            const easy_asn1_tree_st* valueNode = childAt(attributeNode, 1U);
            if (typeNode == nullptr || valueNode == nullptr)
            {
                continue;
            }

            if (!rdnText.empty())
            {
                rdnText += '+';
            }
            rdnText += attributeShortName(nodeOid(typeNode)) + "=" + asn1ValueToText(valueNode);
        }

        if (rdnText.empty())
        {
            continue;
        }
        if (!result.empty())
        {
            result += ", ";
        }
        result += rdnText;
    }
    return result;
}

std::string signatureAlgorithmName(const std::string& algorithmOid)
{
    static const std::map<std::string, std::string> kNames = {
        {"1.2.840.113549.1.1.5", "SHA1-RSA"},
        {"1.2.840.113549.1.1.11", "SHA256-RSA"},
        {"1.2.840.113549.1.1.12", "SHA384-RSA"},
        {"1.2.840.113549.1.1.13", "SHA512-RSA"},
        {"1.2.840.113549.1.1.10", "RSASSA-PSS"},
        {"1.2.840.10045.4.1", "ECDSA-SHA1"},
        {"1.2.840.10045.4.3.2", "ECDSA-SHA256"},
        {"1.2.840.10045.4.3.3", "ECDSA-SHA384"},
        {"1.2.840.10045.4.3.4", "ECDSA-SHA512"},
        {"1.2.156.10197.1.501", "SM2-SM3"},
        {"1.2.156.10197.1.504", "SM3-RSA"},
    };

    const auto iterator = kNames.find(algorithmOid);
    return iterator == kNames.end() ? algorithmOid : iterator->second;
}

std::string publicKeyAlgorithmName(const std::string& algorithmOid)
{
    static const std::map<std::string, std::string> kNames = {
        {oid::kRsaEncryption, "RSA"},
        {oid::kEcPublicKey, "EC"},
        {oid::kSm2, "SM2"},
        {oid::kDsa, "DSA"},
        {oid::kEd25519, "Ed25519"},
        {oid::kEd448, "Ed448"},
        {oid::kX25519, "X25519"},
        {oid::kX448, "X448"},
    };

    const auto iterator = kNames.find(algorithmOid);
    return iterator == kNames.end() ? algorithmOid : iterator->second;
}

std::string pbeAlgorithmName(const std::string& algorithmOid)
{
    static const std::map<std::string, std::string> kNames = {
        {oid::kPbeSha1ThreeDes, "pbeWithSHAAnd3-KeyTripleDES-CBC"},
        {oid::kPbeSha1TwoDes, "pbeWithSHAAnd2-KeyTripleDES-CBC"},
        {oid::kPbeSha1Rc2_128, "pbeWithSHAAnd128BitRC2-CBC"},
        {oid::kPbeSha1Rc2_40, "pbeWithSHAAnd40BitRC2-CBC"},
        {oid::kPbes2, "PBES2"},
        {"1.2.840.113549.1.5.1", "pbeWithMD5AndDES-CBC"},
        {"1.2.840.113549.1.5.3", "pbeWithMD5AndDES-CBC"},
        {"1.2.840.113549.1.5.10", "pbeWithSHA1AndDES-CBC"},
        {oid::kAes128Cbc, "AES-128-CBC"},
        {oid::kAes192Cbc, "AES-192-CBC"},
        {oid::kAes256Cbc, "AES-256-CBC"},
        {oid::kDesEde3Cbc, "DES-EDE3-CBC"},
        {oid::kDesCbc, "DES-CBC"},
    };

    const auto iterator = kNames.find(algorithmOid);
    return iterator == kNames.end() ? algorithmOid : iterator->second;
}

bool readInteger(const easy_asn1_tree_st* node, long& value)
{
    if (node == nullptr || node->value.tag != EASY_ASN1_INTEGER || node->value.value == nullptr)
    {
        return false;
    }
    if (node->value.length == 0U || node->value.length > 8U)
    {
        return false;
    }
    if ((node->value.value[0] & 0x80U) != 0U)
    {
        // 负数不作处理
        return false;
    }

    std::size_t start = 0U;
    while (start + 1U < node->value.length && node->value.value[start] == 0U)
    {
        ++start;
    }

    long result = 0;
    for (std::size_t index = start; index < node->value.length; ++index)
    {
        result = (result << 8) | static_cast<long>(node->value.value[index]);
    }
    value = result;
    return true;
}

std::size_t bitLengthOfInteger(const std::vector<uint8_t>& value)
{
    std::size_t offset = 0U;
    while (offset < value.size() && value[offset] == 0U)
    {
        ++offset;
    }
    if (offset >= value.size())
    {
        return 0U;
    }

    std::size_t bits = (value.size() - offset - 1U) * 8U;
    uint8_t     top  = value[offset];
    while (top != 0U)
    {
        ++bits;
        top = static_cast<uint8_t>(top >> 1);
    }
    return bits;
}

std::string curveName(const std::string& curveOid)
{
    static const std::map<std::string, std::string> kCurves = {
        {"1.2.840.10045.3.1.7", "prime256v1"},
        {"1.3.132.0.34", "secp384r1"},
        {"1.3.132.0.35", "secp521r1"},
        {"1.3.132.0.10", "secp256k1"},
        {"1.2.156.10197.1.301", "sm2p256v1"},
        {"1.3.132.0.33", "secp224r1"},
        {"1.3.132.0.32", "secp224k1"},
        {"1.2.840.10045.3.1.1", "prime192v1"},
    };

    const auto iterator = kCurves.find(curveOid);
    return iterator == kCurves.end() ? curveOid : iterator->second;
}

std::size_t curveBits(const std::string& curveOid)
{
    static const std::map<std::string, std::size_t> kBits = {
        {"1.2.840.10045.3.1.7", 256U},
        {"1.3.132.0.34", 384U},
        {"1.3.132.0.35", 521U},
        {"1.3.132.0.10", 256U},
        {"1.2.156.10197.1.301", 256U},
        {"1.3.132.0.33", 224U},
        {"1.3.132.0.32", 224U},
        {"1.2.840.10045.3.1.1", 192U},
    };

    const auto iterator = kBits.find(curveOid);
    return iterator == kBits.end() ? 0U : iterator->second;
}

bool containsOnlyBase64(const std::string& text)
{
    bool hasPayload = false;
    for (const char ch : text)
    {
        const unsigned char value = static_cast<unsigned char>(ch);
        if (std::isspace(value) != 0)
        {
            continue;
        }
        if (std::isalnum(value) != 0 || value == '+' || value == '/' || value == '=')
        {
            hasPayload = true;
            continue;
        }
        return false;
    }
    return hasPayload;
}

std::string stripPemHeaders(const std::string& text)
{
    std::istringstream stream(text);
    std::string        line;
    std::string        payload;
    while (std::getline(stream, line))
    {
        const std::string trimmed = trimEdges(line);
        if (trimmed.empty() || trimmed.rfind("-----", 0) == 0)
        {
            continue;
        }
        payload += trimmed;
    }
    return payload;
}

bool decodeBase64(const std::string& text, std::vector<uint8_t>& output)
{
    std::string normalized;
    normalized.reserve(text.size());
    for (const char ch : text)
    {
        if (std::isspace(static_cast<unsigned char>(ch)) != 0)
        {
            continue;
        }
        normalized.push_back(ch);
    }
    if (normalized.empty())
    {
        return false;
    }

    while ((normalized.size() % 4U) != 0U)
    {
        normalized.push_back('=');
    }

    std::vector<uint8_t> decoded(BASE64_DECODE_OUT_SIZE(normalized.size()) + 8U, 0);
    const std::size_t    decodedLength = base64_decode(normalized.c_str(), normalized.size(), decoded.data());
    if (decodedLength == 0U)
    {
        return false;
    }

    decoded.resize(decodedLength);
    output = std::move(decoded);
    return true;
}

std::vector<uint8_t> decodePfxInput(const std::string& text)
{
    if (text.empty())
    {
        return std::vector<uint8_t>();
    }

    // PEM 包裹的 Base64 文本
    if (text.find("-----BEGIN") != std::string::npos)
    {
        std::vector<uint8_t> decoded;
        if (decodeBase64(stripPemHeaders(text), decoded))
        {
            return decoded;
        }
        return std::vector<uint8_t>();
    }

    // 纯 Base64 文本
    if (containsOnlyBase64(text))
    {
        std::vector<uint8_t> decoded;
        if (decodeBase64(text, decoded))
        {
            return decoded;
        }
        return std::vector<uint8_t>();
    }

    // 二进制 DER 内容：不做任何裁剪，避免破坏首尾字节
    return std::vector<uint8_t>(text.begin(), text.end());
}

bool buildCipherSpec(const std::string&        algorithmOid,
                     core::pfx_crypto::CipherSpec& spec,
                     std::string&              error)
{
    using core::pfx_crypto::CipherAlgorithm;
    using core::pfx_crypto::makeCipherSpec;

    if (algorithmOid == oid::kPbeSha1ThreeDes)
    {
        if (!makeCipherSpec(CipherAlgorithm::TripleDes3KeyCbc, spec))
        {
            error = "3DES 参数初始化失败";
            return false;
        }
        return true;
    }
    if (algorithmOid == oid::kPbeSha1TwoDes)
    {
        if (!makeCipherSpec(CipherAlgorithm::TripleDes2KeyCbc, spec))
        {
            error = "2-Key 3DES 参数初始化失败";
            return false;
        }
        return true;
    }
    if (algorithmOid == oid::kPbeSha1Rc2_128)
    {
        if (!makeCipherSpec(CipherAlgorithm::Rc2Cbc, spec))
        {
            error = "RC2 参数初始化失败";
            return false;
        }
        spec.keyLength        = 16U;
        spec.rc2EffectiveBits = 128;
        return true;
    }
    if (algorithmOid == oid::kPbeSha1Rc2_40)
    {
        if (!makeCipherSpec(CipherAlgorithm::Rc2Cbc, spec))
        {
            error = "RC2 参数初始化失败";
            return false;
        }
        spec.keyLength        = 5U;
        spec.rc2EffectiveBits = 40;
        return true;
    }
    if (algorithmOid == oid::kAes128Cbc)
    {
        if (!makeCipherSpec(CipherAlgorithm::Aes128Cbc, spec))
        {
            error = "AES-128 参数初始化失败";
            return false;
        }
        return true;
    }
    if (algorithmOid == oid::kAes192Cbc)
    {
        if (!makeCipherSpec(CipherAlgorithm::Aes192Cbc, spec))
        {
            error = "AES-192 参数初始化失败";
            return false;
        }
        return true;
    }
    if (algorithmOid == oid::kAes256Cbc)
    {
        if (!makeCipherSpec(CipherAlgorithm::Aes256Cbc, spec))
        {
            error = "AES-256 参数初始化失败";
            return false;
        }
        return true;
    }
    if (algorithmOid == oid::kDesEde3Cbc)
    {
        if (!makeCipherSpec(CipherAlgorithm::TripleDes3KeyCbc, spec))
        {
            error = "DES-EDE3 参数初始化失败";
            return false;
        }
        return true;
    }
    if (algorithmOid == oid::kDesCbc)
    {
        if (!makeCipherSpec(CipherAlgorithm::DesCbc, spec))
        {
            error = "DES 参数初始化失败";
            return false;
        }
        return true;
    }

    error = "暂不支持的加密算法：" + pbeAlgorithmName(algorithmOid);
    return false;
}

bool resolveHash(const std::string& algorithmOid, core::pfx_crypto::HashAlgorithm& algorithm, std::string& name)
{
    if (algorithmOid.empty() || algorithmOid == oid::kHmacWithSha1)
    {
        algorithm = core::pfx_crypto::HashAlgorithm::Sha1;
        name      = "SHA-1";
        return true;
    }
    if (algorithmOid == oid::kHmacWithSha256)
    {
        algorithm = core::pfx_crypto::HashAlgorithm::Sha256;
        name      = "SHA-256";
        return true;
    }
    return false;
}

/**
 * @brief 使用 PKCS#12 PBE（PBES1）解密
 */
PbeOutcome decryptPkcs12Pbe(const std::string&          algorithmOid,
                            const easy_asn1_tree_st*    parametersNode,
                            const std::vector<uint8_t>& passwordBytes,
                            const std::vector<uint8_t>& cipherText)
{
    PbeOutcome outcome;
    outcome.algorithmName = pbeAlgorithmName(algorithmOid);

    core::pfx_crypto::CipherSpec spec;
    std::string                  specError;
    if (!buildCipherSpec(algorithmOid, spec, specError))
    {
        outcome.unsupported = true;
        outcome.error       = specError;
        return outcome;
    }

    if (parametersNode == nullptr || parametersNode->value.tag != ESAY_X509_ASN1_SEQUENCE)
    {
        outcome.error = "PBE 参数缺失";
        return outcome;
    }

    const std::vector<uint8_t> salt       = nodeValue(childAt(parametersNode, 0U));
    long                       iterations = 0;
    if (salt.empty() || !readInteger(childAt(parametersNode, 1U), iterations))
    {
        outcome.error = "PBE 参数中的 salt 或迭代次数无效";
        return outcome;
    }

    const std::vector<uint8_t> key = core::pfx_crypto::pkcs12Kdf(passwordBytes,
                                                                 salt,
                                                                 static_cast<int>(iterations),
                                                                 1U,
                                                                 spec.keyLength,
                                                                 core::pfx_crypto::HashAlgorithm::Sha1);
    const std::vector<uint8_t> iv  = core::pfx_crypto::pkcs12Kdf(passwordBytes,
                                                                salt,
                                                                static_cast<int>(iterations),
                                                                2U,
                                                                spec.ivLength,
                                                                core::pfx_crypto::HashAlgorithm::Sha1);
    if (key.empty() || iv.empty())
    {
        outcome.error = "PKCS#12 密钥导出失败";
        return outcome;
    }

    std::string error;
    if (!core::pfx_crypto::cbcDecrypt(spec, key, iv, cipherText, outcome.plainText, error))
    {
        outcome.error = "解密失败，可能是密码错误（" + error + "）";
        return outcome;
    }

    outcome.ok = true;
    return outcome;
}

/**
 * @brief 使用 PBES2（PBKDF2 + CBC）解密
 */
PbeOutcome decryptPbes2(const easy_asn1_tree_st*    parametersNode,
                        const std::vector<uint8_t>& passwordBytes,
                        const std::vector<uint8_t>& bmpPasswordBytes,
                        const std::vector<uint8_t>& cipherText)
{
    PbeOutcome outcome;
    outcome.algorithmName = "PBES2";

    if (parametersNode == nullptr || parametersNode->value.tag != ESAY_X509_ASN1_SEQUENCE)
    {
        outcome.error = "PBES2 参数缺失";
        return outcome;
    }

    const easy_asn1_tree_st* keyDerivationNode = childAt(parametersNode, 0U);
    const easy_asn1_tree_st* encryptionNode    = childAt(parametersNode, 1U);
    if (keyDerivationNode == nullptr || encryptionNode == nullptr)
    {
        outcome.error = "PBES2 参数结构不完整";
        return outcome;
    }

    const std::string keyDerivationOid = nodeOid(childAt(keyDerivationNode, 0U));
    if (keyDerivationOid != oid::kPbkdf2)
    {
        outcome.unsupported = true;
        outcome.error       = "暂不支持的密钥导出函数：" + keyDerivationOid;
        return outcome;
    }

    const easy_asn1_tree_st* kdfParamsNode = childAt(keyDerivationNode, 1U);
    if (kdfParamsNode == nullptr)
    {
        outcome.error = "PBKDF2 参数缺失";
        return outcome;
    }
    const std::vector<uint8_t> salt        = nodeValue(childAt(kdfParamsNode, 0U));
    long                       iterations  = 0;
    if (salt.empty() || !readInteger(childAt(kdfParamsNode, 1U), iterations))
    {
        outcome.error = "PBKDF2 参数中的 salt 或迭代次数无效";
        return outcome;
    }

    std::string prfOid;
    long        explicitKeyLength = 0;
    for (std::size_t index = 2U; index < kdfParamsNode->children_size; ++index)
    {
        const easy_asn1_tree_st* item = childAt(kdfParamsNode, index);
        if (item == nullptr)
        {
            continue;
        }
        if (item->value.tag == EASY_ASN1_INTEGER)
        {
            readInteger(item, explicitKeyLength);
        }
        else if (item->value.tag == ESAY_X509_ASN1_SEQUENCE)
        {
            prfOid = nodeOid(childAt(item, 0U));
        }
    }

    core::pfx_crypto::HashAlgorithm prf      = core::pfx_crypto::HashAlgorithm::Sha1;
    std::string                     prfName;
    if (!resolveHash(prfOid, prf, prfName))
    {
        outcome.unsupported = true;
        outcome.error       = "暂不支持的 PBKDF2 PRF：" + (prfOid.empty() ? std::string("未知") : prfOid);
        return outcome;
    }

    const std::string          encryptionOid = nodeOid(childAt(encryptionNode, 0U));
    core::pfx_crypto::CipherSpec spec;
    std::string                  specError;
    if (!buildCipherSpec(encryptionOid, spec, specError))
    {
        outcome.unsupported = true;
        outcome.error       = specError;
        return outcome;
    }

    // encryptionScheme 的 parameters 本身就是 IV（OCTET STRING）
    const std::vector<uint8_t> iv = nodeValue(childAt(encryptionNode, 1U));
    if (iv.size() != spec.ivLength)
    {
        outcome.error = "PBES2 参数中的 IV 长度不正确";
        return outcome;
    }

    std::size_t keyLength = spec.keyLength;
    if (explicitKeyLength > 0)
    {
        keyLength = static_cast<std::size_t>(explicitKeyLength);
    }

    outcome.algorithmName = "PBES2(" + pbeAlgorithmName(encryptionOid) + "/PBKDF2-" + prfName + ")";

    if (keyLength != spec.keyLength)
    {
        outcome.unsupported = true;
        outcome.error       = "PBES2 显式密钥长度与加密算法不匹配";
        return outcome;
    }

    // PBES2 的 PBKDF2 密码编码在不同实现间存在差异：
    // 主流实现（OpenSSL、Java）直接使用原始 UTF-8 密码，部分实现使用 BMPString。
    // 先按原始密码尝试，填充校验失败后再按 BMPString 重试。
    std::string error;
    for (int attempt = 0; attempt < 2; ++attempt)
    {
        const std::vector<uint8_t>& candidate = (attempt == 0) ? passwordBytes : bmpPasswordBytes;
        const std::vector<uint8_t>  key =
            core::pfx_crypto::pbkdf2(candidate, salt, static_cast<int>(iterations), keyLength, prf);
        if (key.empty())
        {
            outcome.error = "PBKDF2 密钥导出失败";
            return outcome;
        }

        if (core::pfx_crypto::cbcDecrypt(spec, key, iv, cipherText, outcome.plainText, error))
        {
            outcome.ok = true;
            return outcome;
        }
    }

    outcome.error = "解密失败，可能是密码错误（" + error + "）";
    return outcome;
}

PbeOutcome decryptPbe(const easy_asn1_tree_st*    algorithmNode,
                      const std::vector<uint8_t>& passwordBytes,
                      const std::vector<uint8_t>& rawPasswordBytes,
                      const std::vector<uint8_t>& cipherText)
{
    PbeOutcome outcome;
    if (algorithmNode == nullptr)
    {
        outcome.error = "缺少加密算法标识";
        return outcome;
    }

    const std::string algorithmOid = nodeOid(childAt(algorithmNode, 0U));
    const easy_asn1_tree_st* parametersNode = childAt(algorithmNode, 1U);

    if (algorithmOid == oid::kPbes2)
    {
        return decryptPbes2(parametersNode, rawPasswordBytes, passwordBytes, cipherText);
    }

    if (algorithmOid == oid::kPbeSha1ThreeDes || algorithmOid == oid::kPbeSha1TwoDes ||
        algorithmOid == oid::kPbeSha1Rc2_128 || algorithmOid == oid::kPbeSha1Rc2_40)
    {
        return decryptPkcs12Pbe(algorithmOid, parametersNode, passwordBytes, cipherText);
    }

    outcome.unsupported    = true;
    outcome.algorithmName  = pbeAlgorithmName(algorithmOid);
    outcome.error          = "暂不支持的加密算法：" + outcome.algorithmName;
    return outcome;
}

std::string macAlgorithmName(const std::string& digestOid)
{
    if (digestOid == oid::kSha1)
    {
        return "SHA-1";
    }
    if (digestOid == oid::kSha256)
    {
        return "SHA-256";
    }
    return digestOid;
}

bool resolveMacHash(const std::string& digestOid, core::pfx_crypto::HashAlgorithm& algorithm)
{
    if (digestOid == oid::kSha1)
    {
        algorithm = core::pfx_crypto::HashAlgorithm::Sha1;
        return true;
    }
    if (digestOid == oid::kSha256)
    {
        algorithm = core::pfx_crypto::HashAlgorithm::Sha256;
        return true;
    }
    return false;
}

/**
 * @brief 校验 MacData
 * @return 0 通过；1 失败（密码错误）；2 不支持
 */
int verifyMacData(const easy_asn1_tree_st*    macDataNode,
                  const std::vector<uint8_t>& authSafeBytes,
                  const std::vector<uint8_t>& passwordBytes,
                  core::PfxParseResult&       result)
{
    const easy_asn1_tree_st* digestInfoNode = childAt(macDataNode, 0U);
    const std::vector<uint8_t> salt         = nodeValue(childAt(macDataNode, 1U));
    long                       iterations   = 1;

    const easy_asn1_tree_st* algorithmNode = childAt(digestInfoNode, 0U);
    const std::vector<uint8_t> expectedMac = nodeValue(childAt(digestInfoNode, 1U));
    if (algorithmNode == nullptr || expectedMac.empty() || salt.empty())
    {
        result.macDetail = "MacData 结构不完整，未执行校验";
        return 2;
    }

    const easy_asn1_tree_st* iterationNode = childAt(macDataNode, 2U);
    if (iterationNode != nullptr)
    {
        readInteger(iterationNode, iterations);
    }

    const std::string digestOid = nodeOid(childAt(algorithmNode, 0U));
    result.macAlgorithm         = macAlgorithmName(digestOid);
    result.macSalt              = bytesToHex(salt.data(), salt.size());
    result.macIterations        = iterations;

    core::pfx_crypto::HashAlgorithm hashAlgorithm;
    if (!resolveMacHash(digestOid, hashAlgorithm))
    {
        result.macDetail = "暂不支持的 MAC 摘要算法：" + result.macAlgorithm;
        return 2;
    }
    if (iterations <= 0)
    {
        result.macDetail = "MacData 迭代次数无效";
        return 2;
    }

    const std::size_t digestLength = core::pfx_crypto::hashLength(hashAlgorithm);
    const std::vector<uint8_t> macKey = core::pfx_crypto::pkcs12Kdf(passwordBytes,
                                                                    salt,
                                                                    static_cast<int>(iterations),
                                                                    3U,
                                                                    digestLength,
                                                                    hashAlgorithm);
    if (macKey.empty())
    {
        result.macDetail = "MAC 密钥导出失败";
        return 2;
    }

    std::vector<uint8_t> computed(digestLength, 0U);
    core::pfx_crypto::hmac(hashAlgorithm,
                           macKey.data(),
                           macKey.size(),
                           authSafeBytes.data(),
                           authSafeBytes.size(),
                           computed.data());

    bool matched = computed.size() == expectedMac.size();
    if (matched)
    {
        unsigned int difference = 0U;
        for (std::size_t index = 0; index < computed.size(); ++index)
        {
            difference |= static_cast<unsigned int>(computed[index] ^ expectedMac[index]);
        }
        matched = difference == 0U;
    }

    if (!matched)
    {
        result.macDetail = "MAC 校验失败：密码错误或文件被篡改";
        return 1;
    }

    result.macVerified = true;
    std::ostringstream stream;
    stream << "MAC 校验通过（" << result.macAlgorithm << "，迭代 " << iterations << " 次）";
    result.macDetail = stream.str();
    return 0;
}

void parseBagAttributes(const easy_asn1_tree_st* attributesNode, BagAttributes& attributes)
{
    if (attributesNode == nullptr)
    {
        return;
    }

    for (const easy_asn1_tree_st* attributeNode = attributesNode->first_child; attributeNode != nullptr;
         attributeNode                          = attributeNode->next_sibling)
    {
        const std::string attributeOid = nodeOid(childAt(attributeNode, 0U));
        const easy_asn1_tree_st* valuesNode = childAt(attributeNode, 1U);
        const easy_asn1_tree_st* valueNode  = childAt(valuesNode, 0U);
        if (valueNode == nullptr)
        {
            continue;
        }

        if (attributeOid == oid::kFriendlyName)
        {
            attributes.friendlyName = asn1ValueToText(valueNode);
        }
        else if (attributeOid == oid::kLocalKeyId)
        {
            attributes.localKeyId = bytesToHexCompact(valueNode->value.value, valueNode->value.length);
        }
    }
}

bool fillCertificateInfo(const std::vector<uint8_t>& der, core::PfxCertificateInfo& info, std::string& error)
{
    const Asn1TreePtr tree = parseDer(der);
    if (!tree || tree->value.tag != ESAY_X509_ASN1_SEQUENCE)
    {
        error = "证书不是有效的 DER ASN.1 结构";
        return false;
    }

    const easy_asn1_tree_st* tbsNode = childAt(tree.get(), 0U);
    if (tbsNode == nullptr)
    {
        error = "证书结构不完整（缺少 tbsCertificate）";
        return false;
    }

    std::size_t baseIndex = 0U;
    const easy_asn1_tree_st* firstNode = childAt(tbsNode, 0U);
    if (firstNode != nullptr && firstNode->value.tag == ESAY_X509_CONTEXT0)
    {
        baseIndex = 1U;
    }

    const easy_asn1_tree_st* serialNode    = childAt(tbsNode, baseIndex + 0U);
    const easy_asn1_tree_st* signatureNode = childAt(tbsNode, baseIndex + 1U);
    const easy_asn1_tree_st* issuerNode    = childAt(tbsNode, baseIndex + 2U);
    const easy_asn1_tree_st* validityNode  = childAt(tbsNode, baseIndex + 3U);
    const easy_asn1_tree_st* subjectNode   = childAt(tbsNode, baseIndex + 4U);
    const easy_asn1_tree_st* publicKeyNode = childAt(tbsNode, baseIndex + 5U);

    if (serialNode != nullptr && serialNode->value.value != nullptr && serialNode->value.length > 0U)
    {
        std::size_t offset = 0U;
        while (offset + 1U < serialNode->value.length && serialNode->value.value[offset] == 0U)
        {
            ++offset;
        }
        info.serialNumber = bytesToHexCompact(serialNode->value.value + offset, serialNode->value.length - offset);
    }

    if (signatureNode != nullptr)
    {
        info.signatureAlgorithm = signatureAlgorithmName(nodeOid(childAt(signatureNode, 0U)));
    }
    if (publicKeyNode != nullptr)
    {
        info.publicKeyAlgorithm = publicKeyAlgorithmName(nodeOid(childAt(childAt(publicKeyNode, 0U), 0U)));
    }

    info.issuer  = formatName(issuerNode);
    info.subject = formatName(subjectNode);

    if (validityNode != nullptr)
    {
        info.notBefore = formatAsn1Time(childAt(validityNode, 0U));
        info.notAfter  = formatAsn1Time(childAt(validityNode, 1U));
    }

    uint8_t fingerprint[20] = {0};
    SHA1(der.data(), der.size(), fingerprint);
    info.fingerprintSha1 = bytesToHexCompact(fingerprint, sizeof(fingerprint));

    info.derBytes = der;
    info.pem      = derToPem(der, "CERTIFICATE");
    if (info.pem.empty())
    {
        error = "证书 PEM 编码失败";
        return false;
    }

    return true;
}

std::size_t estimateKeyBits(const std::string&          algorithmOid,
                            const easy_asn1_tree_st*    parametersNode,
                            const std::vector<uint8_t>& privateKeyBytes)
{
    if (algorithmOid == oid::kRsaEncryption)
    {
        const Asn1TreePtr rsaTree = parseDer(privateKeyBytes);
        if (rsaTree != nullptr && rsaTree->value.tag == ESAY_X509_ASN1_SEQUENCE)
        {
            const std::vector<uint8_t> modulus = nodeValue(childAt(rsaTree.get(), 1U));
            if (!modulus.empty())
            {
                return bitLengthOfInteger(modulus);
            }
        }
        return privateKeyBytes.size() * 8U;
    }

    if (algorithmOid == oid::kEcPublicKey || algorithmOid == oid::kSm2)
    {
        const std::string curveOid = nodeOid(parametersNode);
        const std::size_t bits     = curveBits(curveOid);
        if (bits != 0U)
        {
            return bits;
        }
        if (algorithmOid == oid::kSm2)
        {
            return 256U;
        }
        return privateKeyBytes.size() * 8U;
    }

    if (algorithmOid == oid::kDsa)
    {
        const std::vector<uint8_t> prime = nodeValue(childAt(parametersNode, 0U));
        if (!prime.empty())
        {
            return bitLengthOfInteger(prime);
        }
        return privateKeyBytes.size() * 8U;
    }

    if (algorithmOid == oid::kEd25519 || algorithmOid == oid::kX25519)
    {
        return 256U;
    }
    if (algorithmOid == oid::kEd448 || algorithmOid == oid::kX448)
    {
        return 448U;
    }

    return 0U;
}

bool fillPrivateKeyInfo(const std::vector<uint8_t>& der, core::PfxPrivateKeyInfo& info, std::string& error)
{
    const Asn1TreePtr tree = parseDer(der);
    if (!tree || tree->value.tag != ESAY_X509_ASN1_SEQUENCE)
    {
        error = "私钥不是有效的 PKCS#8 DER 结构";
        return false;
    }

    const easy_asn1_tree_st* algorithmNode = childAt(tree.get(), 1U);
    const easy_asn1_tree_st* keyNode       = childAt(tree.get(), 2U);
    if (algorithmNode == nullptr)
    {
        error = "私钥结构不完整（缺少算法标识）";
        return false;
    }

    info.algorithmOid = nodeOid(childAt(algorithmNode, 0U));
    info.algorithm    = publicKeyAlgorithmName(info.algorithmOid);

    const easy_asn1_tree_st* parametersNode = childAt(algorithmNode, 1U);
    if (info.algorithm == "EC")
    {
        const std::string curveOid = nodeOid(parametersNode);
        if (!curveOid.empty())
        {
            info.algorithm = "EC (" + curveName(curveOid) + ")";
        }
    }

    const std::vector<uint8_t> privateKeyBytes = nodeValue(keyNode);
    info.keyBits = estimateKeyBits(info.algorithmOid, parametersNode, privateKeyBytes);

    info.derBytes = der;
    info.pem      = derToPem(der, "PRIVATE KEY");
    if (info.pem.empty())
    {
        error = "私钥 PEM 编码失败";
        return false;
    }

    return true;
}

void addCertificate(const std::vector<uint8_t>&          der,
                    const BagAttributes&                 attributes,
                    const std::string&                   protection,
                    ParseContext&                        context,
                    const bool                           encrypted)
{
    core::PfxCertificateInfo info;
    std::string              error;
    if (!fillCertificateInfo(der, info, error))
    {
        context.result.notes.push_back("证书解析失败：" + error);
        return;
    }

    info.index          = context.result.certificates.size();
    info.friendlyName   = attributes.friendlyName;
    info.localKeyId     = attributes.localKeyId;
    context.result.certificates.push_back(info);
    context.result.allCertificatesPem += info.pem;

    if (encrypted)
    {
        // 同一加密方式只记录一次，避免证书链场景下重复提示
        const std::string note = "证书 Bag 使用 " + protection + " 加密，已解密";
        if (std::find(context.result.notes.begin(), context.result.notes.end(), note) == context.result.notes.end())
        {
            context.result.notes.push_back(note);
        }
    }
}

void addPrivateKey(const std::vector<uint8_t>& der,
                   const BagAttributes&        attributes,
                   const std::string&          protection,
                   ParseContext&               context)
{
    core::PfxPrivateKeyInfo info;
    std::string             error;
    if (!fillPrivateKeyInfo(der, info, error))
    {
        context.result.notes.push_back("私钥解析失败：" + error);
        return;
    }

    info.index               = context.result.privateKeys.size();
    info.friendlyName        = attributes.friendlyName;
    info.localKeyId          = attributes.localKeyId;
    info.protectionAlgorithm = protection;
    context.result.privateKeys.push_back(info);
}

void parseSafeContents(const std::vector<uint8_t>& safeContents,
                       const bool                  encrypted,
                       const std::string&          protection,
                       ParseContext&               context,
                       const std::size_t           depth);

void handleSafeBag(const std::vector<uint8_t>& source,
                   const easy_asn1_tree_st*    bagNode,
                   const bool                  encrypted,
                   const std::string&          protection,
                   ParseContext&               context,
                   const std::size_t           depth)
{
    const std::string bagId = nodeOid(childAt(bagNode, 0U));
    const easy_asn1_tree_st* valueWrapper = childAt(bagNode, 1U);
    const easy_asn1_tree_st* bagValue     = childAt(valueWrapper, 0U);
    const easy_asn1_tree_st* attributesNode = childAt(bagNode, 2U);

    BagAttributes attributes;
    parseBagAttributes(attributesNode, attributes);

    if (bagId == oid::kCertBag)
    {
        if (bagValue == nullptr)
        {
            context.result.notes.push_back("证书 Bag 缺少内容");
            return;
        }

        const std::string certId = nodeOid(childAt(bagValue, 0U));
        const std::vector<uint8_t> certificateDer = nodeValue(childAt(childAt(bagValue, 1U), 0U));
        if (certificateDer.empty())
        {
            context.result.notes.push_back("证书 Bag 内容为空");
            return;
        }
        if (certId != oid::kX509Certificate && certId != oid::kSdsiCertificate && !certId.empty())
        {
            context.result.notes.push_back("证书类型 " + certId + " 按 X509 证书解析");
        }

        addCertificate(certificateDer, attributes, protection, context, encrypted);
        return;
    }

    if (bagId == oid::kKeyBag)
    {
        const std::vector<uint8_t> keyDer = nodeDer(source, bagValue);
        if (keyDer.empty())
        {
            context.result.notes.push_back("私钥 Bag 内容为空");
            return;
        }
        addPrivateKey(keyDer, attributes, "未加密（keyBag）", context);
        return;
    }

    if (bagId == oid::kShroudedKeyBag)
    {
        if (bagValue == nullptr)
        {
            context.result.notes.push_back("加密私钥 Bag 缺少内容");
            return;
        }

        const easy_asn1_tree_st* algorithmNode = childAt(bagValue, 0U);
        const std::vector<uint8_t> cipherText  = nodeValue(childAt(bagValue, 1U));
        if (algorithmNode == nullptr || cipherText.empty())
        {
            context.result.notes.push_back("加密私钥 Bag 结构不完整");
            return;
        }

        const PbeOutcome outcome = decryptPbe(algorithmNode, context.passwordBytes, context.rawPasswordBytes, cipherText);
        if (!outcome.ok)
        {
            context.result.notes.push_back("加密私钥解密失败：" + outcome.error);
            return;
        }

        addPrivateKey(outcome.plainText, attributes, outcome.algorithmName, context);
        return;
    }

    if (bagId == oid::kSafeContentsBag)
    {
        if (depth >= kMaxSafeContentsDepth)
        {
            context.result.notes.push_back("嵌套 SafeContents 层数过深，已忽略");
            return;
        }
        const std::vector<uint8_t> nested = nodeDer(source, bagValue);
        if (nested.empty())
        {
            context.result.notes.push_back("嵌套 SafeContents 内容为空");
            return;
        }
        parseSafeContents(nested, encrypted, protection, context, depth + 1U);
        return;
    }

    if (bagId == oid::kCrlBag)
    {
        context.result.notes.push_back("包含 CRL Bag（未展开）");
        return;
    }

    if (bagId == oid::kSecretBag)
    {
        context.result.notes.push_back("包含 Secret Bag（未展开）");
        return;
    }

    context.result.notes.push_back("未识别的 SafeBag 类型：" + (bagId.empty() ? std::string("未知") : bagId));
}

void parseSafeContents(const std::vector<uint8_t>& safeContents,
                       const bool                  encrypted,
                       const std::string&          protection,
                       ParseContext&               context,
                       const std::size_t           depth)
{
    const Asn1TreePtr tree = parseDer(safeContents);
    if (!tree || tree->value.tag != ESAY_X509_ASN1_SEQUENCE)
    {
        context.result.notes.push_back("SafeContents 解析失败：不是有效的 ASN.1 SEQUENCE");
        return;
    }

    for (const easy_asn1_tree_st* bagNode = tree->first_child; bagNode != nullptr; bagNode = bagNode->next_sibling)
    {
        if (bagNode->value.tag != ESAY_X509_ASN1_SEQUENCE)
        {
            continue;
        }
        handleSafeBag(safeContents, bagNode, encrypted, protection, context, depth);
    }
}

void parseSignedDataCertificates(const std::vector<uint8_t>& signedDataBytes,
                                 ParseContext&               context)
{
    const Asn1TreePtr tree = parseDer(signedDataBytes);
    if (!tree || tree->value.tag != ESAY_X509_ASN1_SEQUENCE)
    {
        context.result.notes.push_back("SignedData 内容解析失败");
        return;
    }

    for (const easy_asn1_tree_st* child = tree->first_child; child != nullptr; child = child->next_sibling)
    {
        if (child->value.tag != ESAY_X509_CONTEXT0)
        {
            continue;
        }
        for (const easy_asn1_tree_st* certificateNode = child->first_child; certificateNode != nullptr;
             certificateNode                          = certificateNode->next_sibling)
        {
            if (certificateNode->value.tag != ESAY_X509_ASN1_SEQUENCE)
            {
                continue;
            }
            const std::vector<uint8_t> certificateDer = nodeDer(signedDataBytes, certificateNode);
            if (certificateDer.empty())
            {
                continue;
            }
            BagAttributes attributes;
            addCertificate(certificateDer, attributes, "SignedData", context, false);
        }
    }
}

void processContentInfo(const easy_asn1_tree_st* contentInfoNode, ParseContext& context)
{
    ++context.result.safeContentsCount;

    const std::string contentType = nodeOid(childAt(contentInfoNode, 0U));
    const easy_asn1_tree_st* contentNode = childAt(childAt(contentInfoNode, 1U), 0U);
    if (contentNode == nullptr)
    {
        context.result.notes.push_back("ContentInfo 缺少内容：" + contentType);
        return;
    }

    if (contentType == oid::kData)
    {
        const std::vector<uint8_t> safeContents = nodeValue(contentNode);
        if (safeContents.empty())
        {
            context.result.notes.push_back("未加密的 SafeContents 内容为空");
            return;
        }
        parseSafeContents(safeContents, false, "未加密", context, 0U);
        return;
    }

    if (contentType == oid::kEncryptedData)
    {
        ++context.result.encryptedContentsCount;

        const easy_asn1_tree_st* encryptedContentInfo = childAt(contentNode, 1U);
        const easy_asn1_tree_st* algorithmNode        = childAt(encryptedContentInfo, 1U);
        const std::vector<uint8_t> cipherText         = nodeValue(childAt(encryptedContentInfo, 2U));
        if (algorithmNode == nullptr || cipherText.empty())
        {
            context.result.notes.push_back("EncryptedData 结构不完整");
            return;
        }

        const PbeOutcome outcome = decryptPbe(algorithmNode, context.passwordBytes, context.rawPasswordBytes, cipherText);
        if (!outcome.ok)
        {
            if (outcome.unsupported)
            {
                context.result.notes.push_back("加密内容未解密：" + outcome.error);
                context.result.success = false;
                context.result.error   = core::PfxError::UnsupportedAlgorithm;
                if (context.result.message.empty())
                {
                    context.result.message = outcome.error;
                }
            }
            else
            {
                context.result.success = false;
                context.result.error   = core::PfxError::Password;
                if (context.result.message.empty())
                {
                    context.result.message = context.result.macVerified
                                                 ? ("加密内容解密失败（MAC 已通过，密码正确）：" + outcome.error)
                                                 : outcome.error;
                }
            }
            return;
        }

        parseSafeContents(outcome.plainText, true, outcome.algorithmName, context, 0U);
        return;
    }

    if (contentType == oid::kSignedData)
    {
        const std::vector<uint8_t> signedDataBytes = nodeValue(contentNode);
        if (signedDataBytes.empty())
        {
            context.result.notes.push_back("SignedData 内容为空");
            return;
        }
        parseSignedDataCertificates(signedDataBytes, context);
        return;
    }

    context.result.notes.push_back("未识别的 ContentInfo 类型：" + (contentType.empty() ? std::string("未知") : contentType));
}

core::PfxParseResult makeError(const core::PfxError error, const std::string& message)
{
    core::PfxParseResult result;
    result.error   = error;
    result.message = message;
    return result;
}
}

namespace core
{
PfxParseResult PfxParserService::parse(const PfxParseRequest& request) const
{
    if (trimEdges(request.pfxData).empty())
    {
        return makeError(PfxError::Validation, "PFX 数据不能为空");
    }

    const std::vector<uint8_t> pfxDer = decodePfxInput(request.pfxData);
    if (pfxDer.empty())
    {
        return makeError(PfxError::InputDecode, "PFX 数据解码失败，请检查 Base64/PEM 内容是否完整");
    }
    if (pfxDer[0] != ESAY_X509_ASN1_SEQUENCE)
    {
        return makeError(PfxError::Asn1Parse, "PFX 数据不是以 ASN.1 SEQUENCE 开头，可能不是 pfx/p12 文件");
    }

    ParseContext context;
    context.result.parsedBytes  = pfxDer.size();
    context.passwordBytes       = pfx_crypto::encodePassword(request.password);
    context.rawPasswordBytes.assign(request.password.begin(), request.password.end());

    const Asn1TreePtr pfxTree = parseDer(pfxDer);
    if (!pfxTree || pfxTree->value.tag != ESAY_X509_ASN1_SEQUENCE)
    {
        return makeError(PfxError::Asn1Parse, "PFX 数据不是有效的 DER ASN.1 结构");
    }

    const easy_asn1_tree_st* versionNode  = childAt(pfxTree.get(), 0U);
    const easy_asn1_tree_st* authSafeNode = childAt(pfxTree.get(), 1U);
    const easy_asn1_tree_st* macDataNode  = childAt(pfxTree.get(), 2U);
    if (versionNode == nullptr || authSafeNode == nullptr)
    {
        return makeError(PfxError::Structure, "PFX 结构不完整：缺少 version 或 authSafe");
    }

    long version = 0;
    if (readInteger(versionNode, version))
    {
        context.result.pfxVersion = version;
    }

    const std::string authSafeType = nodeOid(childAt(authSafeNode, 0U));
    if (!authSafeType.empty() && authSafeType != oid::kData)
    {
        return makeError(PfxError::Structure, "authSafe 的 ContentInfo 类型不是 data：" + authSafeType);
    }

    const std::vector<uint8_t> authSafeBytes = nodeValue(childAt(childAt(authSafeNode, 1U), 0U));
    if (authSafeBytes.empty())
    {
        return makeError(PfxError::Structure, "authSafe 内容为空");
    }

    // MAC 校验：存在 MacData 时，密码错误会在此处暴露
    if (macDataNode != nullptr)
    {
        context.result.hasMac = true;
        const int macStatus   = verifyMacData(macDataNode, authSafeBytes, context.passwordBytes, context.result);
        if (macStatus == 1)
        {
            PfxParseResult result = makeError(PfxError::Password, context.result.macDetail);
            result.hasMac         = true;
            result.macAlgorithm   = context.result.macAlgorithm;
            result.macSalt        = context.result.macSalt;
            result.macIterations  = context.result.macIterations;
            result.macDetail      = context.result.macDetail;
            return result;
        }
    }
    else
    {
        context.result.macDetail = "文件未包含 MacData，未做密码校验";
    }

    const Asn1TreePtr authenticatedSafeTree = parseDer(authSafeBytes);
    if (!authenticatedSafeTree || authenticatedSafeTree->value.tag != ESAY_X509_ASN1_SEQUENCE)
    {
        return makeError(PfxError::Asn1Parse, "AuthenticatedSafe 解析失败");
    }

    for (const easy_asn1_tree_st* contentInfoNode = authenticatedSafeTree->first_child; contentInfoNode != nullptr;
         contentInfoNode                          = contentInfoNode->next_sibling)
    {
        if (contentInfoNode->value.tag != ESAY_X509_ASN1_SEQUENCE)
        {
            continue;
        }
        processContentInfo(contentInfoNode, context);
    }

    if (!context.result.success && context.result.error != PfxError::None)
    {
        PfxParseResult result = context.result;
        if (result.message.empty())
        {
            result.message = "PFX 解析失败";
        }
        return result;
    }

    // 关联证书与其对应的私钥（依据 localKeyId）
    for (PfxCertificateInfo& certificate : context.result.certificates)
    {
        if (certificate.localKeyId.empty())
        {
            continue;
        }
        for (const PfxPrivateKeyInfo& privateKey : context.result.privateKeys)
        {
            if (!privateKey.localKeyId.empty() && privateKey.localKeyId == certificate.localKeyId)
            {
                certificate.hasMatchedPrivateKey = true;
                break;
            }
        }
    }

    if (context.result.certificates.empty() && context.result.privateKeys.empty())
    {
        PfxParseResult result = context.result;
        result.success        = false;
        result.error          = PfxError::EmptyContent;
        result.message        = "PFX 中未找到可解析的证书或私钥";
        return result;
    }

    std::ostringstream message;
    message << "PFX 解析成功（ASN.1/endecode）：证书 " << context.result.certificates.size() << " 张，私钥 "
            << context.result.privateKeys.size() << " 个";
    if (context.result.hasMac)
    {
        message << "；" << (context.result.macVerified ? "MAC 校验通过（" + context.result.macAlgorithm + "）"
                                                       : context.result.macDetail);
    }
    else
    {
        message << "；文件未包含 MAC";
    }

    context.result.success  = true;
    context.result.error    = PfxError::None;
    context.result.message  = message.str();
    return context.result;
}
}
