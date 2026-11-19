#ifndef __PFX_CRYPTO_H__
#define __PFX_CRYPTO_H__

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace core
{
/**
 * @brief PKCS#12 所需的基础密码学算法封装
 *
 * 说明：
 *  - 摘要/HMAC 使用 endecode 提供的 SHA1、SHA2-256 实现；
 *  - DES/3DES 使用 endecode 提供的 des 实现；
 *  - RC2（RFC 2268）与 AES（128/192/256 解密）在插件内部实现，
 *    因为 endecode 仅提供 AES-128 单分组加密接口。
 */
namespace pfx_crypto
{
enum class HashAlgorithm
{
    Sha1,
    Sha256,
};

enum class CipherAlgorithm
{
    DesCbc,
    TripleDes2KeyCbc,
    TripleDes3KeyCbc,
    Rc2Cbc,
    Aes128Cbc,
    Aes192Cbc,
    Aes256Cbc,
};

/**
 * @brief 分组加密算法参数
 */
struct CipherSpec
{
    CipherAlgorithm algorithm        = CipherAlgorithm::TripleDes3KeyCbc;
    std::size_t     keyLength        = 0U;
    std::size_t     blockLength      = 0U;
    std::size_t     ivLength         = 0U;
    int             rc2EffectiveBits = 0;
};

/**
 * @brief 摘要输出长度
 */
std::size_t hashLength(HashAlgorithm algorithm);

/**
 * @brief 单次摘要计算
 */
void hash(HashAlgorithm algorithm, const uint8_t* data, std::size_t length, uint8_t* digest);

/**
 * @brief HMAC 计算
 */
void hmac(HashAlgorithm algorithm,
          const uint8_t* key,
          std::size_t    keyLength,
          const uint8_t* data,
          std::size_t    dataLength,
          uint8_t*       digest);

/**
 * @brief 将密码编码为 BMPString（UTF-16BE）并追加结尾 0x0000
 */
std::vector<uint8_t> encodePassword(const std::string& password);

/**
 * @brief PKCS#12 密钥导出函数（RFC 7292 Appendix B）
 * @param password      已编码的密码（BMPString）
 * @param salt          盐值
 * @param iterations    迭代次数
 * @param id            1=密钥，2=IV，3=MAC 密钥
 * @param keyLength     导出长度
 */
std::vector<uint8_t> pkcs12Kdf(const std::vector<uint8_t>& password,
                               const std::vector<uint8_t>& salt,
                               int                         iterations,
                               uint8_t                     id,
                               std::size_t                 keyLength,
                               HashAlgorithm               algorithm);

/**
 * @brief PBKDF2（RFC 8018）
 */
std::vector<uint8_t> pbkdf2(const std::vector<uint8_t>& password,
                            const std::vector<uint8_t>& salt,
                            int                         iterations,
                            std::size_t                 keyLength,
                            HashAlgorithm               algorithm);

/**
 * @brief CBC 解密并去除 PKCS#7 填充
 */
bool cbcDecrypt(const CipherSpec&           spec,
                const std::vector<uint8_t>& key,
                const std::vector<uint8_t>& iv,
                const std::vector<uint8_t>& cipherText,
                std::vector<uint8_t>&       plainText,
                std::string&                error);

/**
 * @brief 根据算法获取分组参数
 */
bool makeCipherSpec(CipherAlgorithm algorithm, CipherSpec& spec);

/**
 * @brief RC2 单分组解密（供自检使用）
 */
void rc2DecryptBlock(const uint8_t* key,
                     std::size_t    keyLength,
                     int            effectiveBits,
                     const uint8_t* input,
                     uint8_t*       output);
}

}

#endif
