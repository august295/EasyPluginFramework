#include "pfx_crypto.h"

#include <algorithm>
#include <array>
#include <cstring>

#include <endecode/des/des.h>
#include <endecode/sha1/sha1.h>
#include <endecode/sha2/sha2_256.h>

namespace core
{
namespace pfx_crypto
{
namespace
{
constexpr std::size_t kHashBlockSize = 64U;

// RFC 2268 RC2 置换表
const uint8_t kPitable[256] = {
    0xd9, 0x78, 0xf9, 0xc4, 0x19, 0xdd, 0xb5, 0xed, 0x28, 0xe9, 0xfd, 0x79, 0x4a, 0xa0, 0xd8, 0x9d,
    0xc6, 0x7e, 0x37, 0x83, 0x2b, 0x76, 0x53, 0x8e, 0x62, 0x4c, 0x64, 0x88, 0x44, 0x8b, 0xfb, 0xa2,
    0x17, 0x9a, 0x59, 0xf5, 0x87, 0xb3, 0x4f, 0x13, 0x61, 0x45, 0x6d, 0x8d, 0x09, 0x81, 0x7d, 0x32,
    0xbd, 0x8f, 0x40, 0xeb, 0x86, 0xb7, 0x7b, 0x0b, 0xf0, 0x95, 0x21, 0x22, 0x5c, 0x6b, 0x4e, 0x82,
    0x54, 0xd6, 0x65, 0x93, 0xce, 0x60, 0xb2, 0x1c, 0x73, 0x56, 0xc0, 0x14, 0xa7, 0x8c, 0xf1, 0xdc,
    0x12, 0x75, 0xca, 0x1f, 0x3b, 0xbe, 0xe4, 0xd1, 0x42, 0x3d, 0xd4, 0x30, 0xa3, 0x3c, 0xb6, 0x26,
    0x6f, 0xbf, 0x0e, 0xda, 0x46, 0x69, 0x07, 0x57, 0x27, 0xf2, 0x1d, 0x9b, 0xbc, 0x94, 0x43, 0x03,
    0xf8, 0x11, 0xc7, 0xf6, 0x90, 0xef, 0x3e, 0xe7, 0x06, 0xc3, 0xd5, 0x2f, 0xc8, 0x66, 0x1e, 0xd7,
    0x08, 0xe8, 0xea, 0xde, 0x80, 0x52, 0xee, 0xf7, 0x84, 0xaa, 0x72, 0xac, 0x35, 0x4d, 0x6a, 0x2a,
    0x96, 0x1a, 0xd2, 0x71, 0x5a, 0x15, 0x49, 0x74, 0x4b, 0x9f, 0xd0, 0x5e, 0x04, 0x18, 0xa4, 0xec,
    0xc2, 0xe0, 0x41, 0x6e, 0x0f, 0x51, 0xcb, 0xcc, 0x24, 0x91, 0xaf, 0x50, 0xa1, 0xf4, 0x70, 0x39,
    0x99, 0x7c, 0x3a, 0x85, 0x23, 0xb8, 0xb4, 0x7a, 0xfc, 0x02, 0x36, 0x5b, 0x25, 0x55, 0x97, 0x31,
    0x2d, 0x5d, 0xfa, 0x98, 0xe3, 0x8a, 0x92, 0xae, 0x05, 0xdf, 0x29, 0x10, 0x67, 0x6c, 0xba, 0xc9,
    0xd3, 0x00, 0xe6, 0xcf, 0xe1, 0x9e, 0xa8, 0x2c, 0x63, 0x16, 0x01, 0x3f, 0x58, 0xe2, 0x89, 0xa9,
    0x0d, 0x38, 0x34, 0x1b, 0xab, 0x33, 0xff, 0xb0, 0xbb, 0x48, 0x0c, 0x5f, 0xb9, 0xb1, 0xcd, 0x2e,
    0xc5, 0xf3, 0xdb, 0x47, 0xe5, 0xa5, 0x9c, 0x77, 0x0a, 0xa6, 0x20, 0x68, 0xfe, 0x7f, 0xc1, 0xad,
};

const uint8_t kAesSBox[256] = {
    0x63, 0x7c, 0x77, 0x7b, 0xf2, 0x6b, 0x6f, 0xc5, 0x30, 0x01, 0x67, 0x2b, 0xfe, 0xd7, 0xab, 0x76,
    0xca, 0x82, 0xc9, 0x7d, 0xfa, 0x59, 0x47, 0xf0, 0xad, 0xd4, 0xa2, 0xaf, 0x9c, 0xa4, 0x72, 0xc0,
    0xb7, 0xfd, 0x93, 0x26, 0x36, 0x3f, 0xf7, 0xcc, 0x34, 0xa5, 0xe5, 0xf1, 0x71, 0xd8, 0x31, 0x15,
    0x04, 0xc7, 0x23, 0xc3, 0x18, 0x96, 0x05, 0x9a, 0x07, 0x12, 0x80, 0xe2, 0xeb, 0x27, 0xb2, 0x75,
    0x09, 0x83, 0x2c, 0x1a, 0x1b, 0x6e, 0x5a, 0xa0, 0x52, 0x3b, 0xd6, 0xb3, 0x29, 0xe3, 0x2f, 0x84,
    0x53, 0xd1, 0x00, 0xed, 0x20, 0xfc, 0xb1, 0x5b, 0x6a, 0xcb, 0xbe, 0x39, 0x4a, 0x4c, 0x58, 0xcf,
    0xd0, 0xef, 0xaa, 0xfb, 0x43, 0x4d, 0x33, 0x85, 0x45, 0xf9, 0x02, 0x7f, 0x50, 0x3c, 0x9f, 0xa8,
    0x51, 0xa3, 0x40, 0x8f, 0x92, 0x9d, 0x38, 0xf5, 0xbc, 0xb6, 0xda, 0x21, 0x10, 0xff, 0xf3, 0xd2,
    0xcd, 0x0c, 0x13, 0xec, 0x5f, 0x97, 0x44, 0x17, 0xc4, 0xa7, 0x7e, 0x3d, 0x64, 0x5d, 0x19, 0x73,
    0x60, 0x81, 0x4f, 0xdc, 0x22, 0x2a, 0x90, 0x88, 0x46, 0xee, 0xb8, 0x14, 0xde, 0x5e, 0x0b, 0xdb,
    0xe0, 0x32, 0x3a, 0x0a, 0x49, 0x06, 0x24, 0x5c, 0xc2, 0xd3, 0xac, 0x62, 0x91, 0x95, 0xe4, 0x79,
    0xe7, 0xc8, 0x37, 0x6d, 0x8d, 0xd5, 0x4e, 0xa9, 0x6c, 0x56, 0xf4, 0xea, 0x65, 0x7a, 0xae, 0x08,
    0xba, 0x78, 0x25, 0x2e, 0x1c, 0xa6, 0xb4, 0xc6, 0xe8, 0xdd, 0x74, 0x1f, 0x4b, 0xbd, 0x8b, 0x8a,
    0x70, 0x3e, 0xb5, 0x66, 0x48, 0x03, 0xf6, 0x0e, 0x61, 0x35, 0x57, 0xb9, 0x86, 0xc1, 0x1d, 0x9e,
    0xe1, 0xf8, 0x98, 0x11, 0x69, 0xd9, 0x8e, 0x94, 0x9b, 0x1e, 0x87, 0xe9, 0xce, 0x55, 0x28, 0xdf,
    0x8c, 0xa1, 0x89, 0x0d, 0xbf, 0xe6, 0x42, 0x68, 0x41, 0x99, 0x2d, 0x0f, 0xb0, 0x54, 0xbb, 0x16,
};

const uint8_t kAesInvSBox[256] = {
    0x52, 0x09, 0x6a, 0xd5, 0x30, 0x36, 0xa5, 0x38, 0xbf, 0x40, 0xa3, 0x9e, 0x81, 0xf3, 0xd7, 0xfb,
    0x7c, 0xe3, 0x39, 0x82, 0x9b, 0x2f, 0xff, 0x87, 0x34, 0x8e, 0x43, 0x44, 0xc4, 0xde, 0xe9, 0xcb,
    0x54, 0x7b, 0x94, 0x32, 0xa6, 0xc2, 0x23, 0x3d, 0xee, 0x4c, 0x95, 0x0b, 0x42, 0xfa, 0xc3, 0x4e,
    0x08, 0x2e, 0xa1, 0x66, 0x28, 0xd9, 0x24, 0xb2, 0x76, 0x5b, 0xa2, 0x49, 0x6d, 0x8b, 0xd1, 0x25,
    0x72, 0xf8, 0xf6, 0x64, 0x86, 0x68, 0x98, 0x16, 0xd4, 0xa4, 0x5c, 0xcc, 0x5d, 0x65, 0xb6, 0x92,
    0x6c, 0x70, 0x48, 0x50, 0xfd, 0xed, 0xb9, 0xda, 0x5e, 0x15, 0x46, 0x57, 0xa7, 0x8d, 0x9d, 0x84,
    0x90, 0xd8, 0xab, 0x00, 0x8c, 0xbc, 0xd3, 0x0a, 0xf7, 0xe4, 0x58, 0x05, 0xb8, 0xb3, 0x45, 0x06,
    0xd0, 0x2c, 0x1e, 0x8f, 0xca, 0x3f, 0x0f, 0x02, 0xc1, 0xaf, 0xbd, 0x03, 0x01, 0x13, 0x8a, 0x6b,
    0x3a, 0x91, 0x11, 0x41, 0x4f, 0x67, 0xdc, 0xea, 0x97, 0xf2, 0xcf, 0xce, 0xf0, 0xb4, 0xe6, 0x73,
    0x96, 0xac, 0x74, 0x22, 0xe7, 0xad, 0x35, 0x85, 0xe2, 0xf9, 0x37, 0xe8, 0x1c, 0x75, 0xdf, 0x6e,
    0x47, 0xf1, 0x1a, 0x71, 0x1d, 0x29, 0xc5, 0x89, 0x6f, 0xb7, 0x62, 0x0e, 0xaa, 0x18, 0xbe, 0x1b,
    0xfc, 0x56, 0x3e, 0x4b, 0xc6, 0xd2, 0x79, 0x20, 0x9a, 0xdb, 0xc0, 0xfe, 0x78, 0xcd, 0x5a, 0xf4,
    0x1f, 0xdd, 0xa8, 0x33, 0x88, 0x07, 0xc7, 0x31, 0xb1, 0x12, 0x10, 0x59, 0x27, 0x80, 0xec, 0x5f,
    0x60, 0x51, 0x7f, 0xa9, 0x19, 0xb5, 0x4a, 0x0d, 0x2d, 0xe5, 0x7a, 0x9f, 0x93, 0xc9, 0x9c, 0xef,
    0xa0, 0xe0, 0x3b, 0x4d, 0xae, 0x2a, 0xf5, 0xb0, 0xc8, 0xeb, 0xbb, 0x3c, 0x83, 0x53, 0x99, 0x61,
    0x17, 0x2b, 0x04, 0x7e, 0xba, 0x77, 0xd6, 0x26, 0xe1, 0x69, 0x14, 0x63, 0x55, 0x21, 0x0c, 0x7d,
};

uint64_t bytesToU64Be(const uint8_t* data)
{
    uint64_t value = 0U;
    for (int index = 0; index < 8; ++index)
    {
        value = (value << 8) | static_cast<uint64_t>(data[index]);
    }
    return value;
}

void u64BeToBytes(const uint64_t value, uint8_t* data)
{
    uint64_t temp = value;
    for (int index = 7; index >= 0; --index)
    {
        data[index] = static_cast<uint8_t>(temp & 0xFFU);
        temp >>= 8;
    }
}

uint16_t rotateRight16(const uint16_t value, const int bits)
{
    return static_cast<uint16_t>((value >> bits) | (value << (16 - bits)));
}

// RFC 2268 密钥扩展
void rc2KeySchedule(const uint8_t* key, const std::size_t keyLength, const int effectiveBits, uint16_t* expanded)
{
    uint8_t buffer[128] = {0};
    std::memcpy(buffer, key, std::min<std::size_t>(keyLength, sizeof(buffer)));

    // 按 RFC 2268，T8/TM 由指定的有效密钥位数 T1 计算，不随实际密钥长度裁剪
    const int effective      = (effectiveBits > 0) ? effectiveBits : static_cast<int>(keyLength) * 8;
    const int effectiveBytes = (effective + 7) / 8;
    const int mask           = 255 % (1 << (8 + effective - 8 * effectiveBytes));

    for (std::size_t index = keyLength; index < sizeof(buffer); ++index)
    {
        buffer[index] = kPitable[(buffer[index - 1] + buffer[index - keyLength]) & 0xFFU];
    }

    buffer[128 - effectiveBytes] = kPitable[buffer[128 - effectiveBytes] & static_cast<uint8_t>(mask)];

    for (int index = 127 - effectiveBytes; index >= 0; --index)
    {
        buffer[index] = kPitable[buffer[index + 1] ^ buffer[index + effectiveBytes]];
    }

    for (std::size_t index = 0; index < 64U; ++index)
    {
        expanded[index] = static_cast<uint16_t>(buffer[2U * index] | (buffer[2U * index + 1U] << 8));
    }
}

void rc2DecryptBlockWithSchedule(const uint16_t* expanded, const uint8_t* input, uint8_t* output)
{
    const int rotate[4] = {1, 2, 3, 5};

    uint16_t words[4] = {0};
    for (std::size_t index = 0; index < 4U; ++index)
    {
        words[index] = static_cast<uint16_t>(input[2U * index] | (input[2U * index + 1U] << 8));
    }

    int keyIndex = 63;

    auto reverseMix = [&](const int position) {
        words[position] = rotateRight16(words[position], rotate[position]);
        const uint16_t previous  = words[(position + 3) % 4];
        const uint16_t composite = static_cast<uint16_t>((previous & words[(position + 2) % 4]) |
                                                         (static_cast<uint16_t>(~previous) & words[(position + 1) % 4]));
        words[position] = static_cast<uint16_t>(words[position] - expanded[keyIndex] - composite);
        --keyIndex;
    };

    auto reverseMash = [&](const int position) {
        words[position] = static_cast<uint16_t>(words[position] - expanded[words[(position + 3) % 4] & 63U]);
    };

    auto reverseMixRound = [&]() {
        reverseMix(3);
        reverseMix(2);
        reverseMix(1);
        reverseMix(0);
    };

    auto reverseMashRound = [&]() {
        reverseMash(3);
        reverseMash(2);
        reverseMash(1);
        reverseMash(0);
    };

    for (int round = 0; round < 5; ++round)
    {
        reverseMixRound();
    }
    reverseMashRound();
    for (int round = 0; round < 6; ++round)
    {
        reverseMixRound();
    }
    reverseMashRound();
    for (int round = 0; round < 5; ++round)
    {
        reverseMixRound();
    }

    for (std::size_t index = 0; index < 4U; ++index)
    {
        output[2U * index]      = static_cast<uint8_t>(words[index] & 0xFFU);
        output[2U * index + 1U] = static_cast<uint8_t>((words[index] >> 8) & 0xFFU);
    }
}

uint8_t gmul(uint8_t left, uint8_t right)
{
    uint8_t result = 0U;
    for (int bit = 0; bit < 8; ++bit)
    {
        if ((right & 0x01U) != 0U)
        {
            result ^= left;
        }
        const uint8_t high = static_cast<uint8_t>(left & 0x80U);
        left               = static_cast<uint8_t>(left << 1);
        if (high != 0U)
        {
            left ^= 0x1BU;
        }
        right = static_cast<uint8_t>(right >> 1);
    }
    return result;
}

/**
 * @brief AES 分组解密（支持 128/192/256 位密钥）
 */
class AesDecryptor
{
public:
    bool init(const uint8_t* key, const std::size_t keyLength)
    {
        if (key == nullptr || (keyLength != 16U && keyLength != 24U && keyLength != 32U))
        {
            return false;
        }

        const int keyWords   = static_cast<int>(keyLength / 4U);
        m_rounds             = keyWords + 6;
        const int totalWords = 4 * (m_rounds + 1);

        std::memcpy(m_roundKeys.data(), key, keyLength);

        uint8_t roundConstant = 1U;
        for (int word = keyWords; word < totalWords; ++word)
        {
            const std::size_t previous = static_cast<std::size_t>(word - 1) * 4U;
            uint8_t           temp[4]  = {m_roundKeys[previous], m_roundKeys[previous + 1U], m_roundKeys[previous + 2U], m_roundKeys[previous + 3U]};

            if (word % keyWords == 0)
            {
                const uint8_t first = temp[0];
                temp[0]             = static_cast<uint8_t>(kAesSBox[temp[1]] ^ roundConstant);
                temp[1]             = kAesSBox[temp[2]];
                temp[2]             = kAesSBox[temp[3]];
                temp[3]             = kAesSBox[first];
                roundConstant       = gmul(roundConstant, 0x02U);
            }
            else if (keyWords > 6 && word % keyWords == 4)
            {
                for (std::size_t index = 0; index < 4U; ++index)
                {
                    temp[index] = kAesSBox[temp[index]];
                }
            }

            for (std::size_t index = 0; index < 4U; ++index)
            {
                m_roundKeys[static_cast<std::size_t>(word) * 4U + index] =
                    static_cast<uint8_t>(m_roundKeys[static_cast<std::size_t>(word - keyWords) * 4U + index] ^ temp[index]);
            }
        }

        return true;
    }

    void decryptBlock(const uint8_t* input, uint8_t* output) const
    {
        uint8_t state[16] = {0};
        std::memcpy(state, input, sizeof(state));

        addRoundKey(state, m_rounds);
        for (int round = m_rounds - 1; round >= 1; --round)
        {
            inverseShiftRows(state);
            inverseSubBytes(state);
            addRoundKey(state, round);
            inverseMixColumns(state);
        }
        inverseShiftRows(state);
        inverseSubBytes(state);
        addRoundKey(state, 0);

        std::memcpy(output, state, sizeof(state));
    }

private:
    void addRoundKey(uint8_t* state, const int round) const
    {
        for (std::size_t index = 0; index < 16U; ++index)
        {
            state[index] ^= m_roundKeys[static_cast<std::size_t>(round) * 16U + index];
        }
    }

    static void inverseSubBytes(uint8_t* state)
    {
        for (std::size_t index = 0; index < 16U; ++index)
        {
            state[index] = kAesInvSBox[state[index]];
        }
    }

    // 状态按列优先存放：state[4 * 列 + 行]
    static void inverseShiftRows(uint8_t* state)
    {
        uint8_t temp = state[13];
        state[13]    = state[9];
        state[9]     = state[5];
        state[5]     = state[1];
        state[1]     = temp;

        temp      = state[2];
        state[2]  = state[10];
        state[10] = temp;
        temp      = state[6];
        state[6]  = state[14];
        state[14] = temp;

        temp      = state[3];
        state[3]  = state[7];
        state[7]  = state[11];
        state[11] = state[15];
        state[15] = temp;
    }

    static void inverseMixColumns(uint8_t* state)
    {
        for (std::size_t column = 0; column < 4U; ++column)
        {
            uint8_t*      block = state + column * 4U;
            const uint8_t a0    = block[0];
            const uint8_t a1    = block[1];
            const uint8_t a2    = block[2];
            const uint8_t a3    = block[3];

            block[0] = static_cast<uint8_t>(gmul(a0, 0x0EU) ^ gmul(a1, 0x0BU) ^ gmul(a2, 0x0DU) ^ gmul(a3, 0x09U));
            block[1] = static_cast<uint8_t>(gmul(a0, 0x09U) ^ gmul(a1, 0x0EU) ^ gmul(a2, 0x0BU) ^ gmul(a3, 0x0DU));
            block[2] = static_cast<uint8_t>(gmul(a0, 0x0DU) ^ gmul(a1, 0x09U) ^ gmul(a2, 0x0EU) ^ gmul(a3, 0x0BU));
            block[3] = static_cast<uint8_t>(gmul(a0, 0x0BU) ^ gmul(a1, 0x0DU) ^ gmul(a2, 0x09U) ^ gmul(a3, 0x0EU));
        }
    }

private:
    std::array<uint8_t, 240> m_roundKeys = {};
    int                      m_rounds    = 0;
};

/**
 * @brief 按分组算法执行单个分组的解密
 */
class BlockDecryptor
{
public:
    bool init(const CipherSpec& spec, const std::vector<uint8_t>& key)
    {
        m_spec = spec;
        switch (spec.algorithm)
        {
        case CipherAlgorithm::DesCbc:
            if (key.size() != 8U)
            {
                return false;
            }
            m_desKeys[0] = bytesToU64Be(key.data());
            return true;
        case CipherAlgorithm::TripleDes2KeyCbc:
            if (key.size() != 16U)
            {
                return false;
            }
            m_desKeys[0] = bytesToU64Be(key.data());
            m_desKeys[1] = bytesToU64Be(key.data() + 8);
            m_desKeys[2] = m_desKeys[0];
            return true;
        case CipherAlgorithm::TripleDes3KeyCbc:
            if (key.size() != 24U)
            {
                return false;
            }
            m_desKeys[0] = bytesToU64Be(key.data());
            m_desKeys[1] = bytesToU64Be(key.data() + 8);
            m_desKeys[2] = bytesToU64Be(key.data() + 16);
            return true;
        case CipherAlgorithm::Rc2Cbc:
            rc2KeySchedule(key.data(), key.size(), spec.rc2EffectiveBits, m_rc2Keys);
            return true;
        case CipherAlgorithm::Aes128Cbc:
        case CipherAlgorithm::Aes192Cbc:
        case CipherAlgorithm::Aes256Cbc:
            return m_aes.init(key.data(), key.size());
        default:
            return false;
        }
    }

    void decrypt(const uint8_t* input, uint8_t* output) const
    {
        switch (m_spec.algorithm)
        {
        case CipherAlgorithm::DesCbc:
            u64BeToBytes(des(bytesToU64Be(input), m_desKeys[0], 0), output);
            break;
        case CipherAlgorithm::TripleDes2KeyCbc:
        case CipherAlgorithm::TripleDes3KeyCbc:
        {
            uint64_t value = bytesToU64Be(input);
            value          = des(value, m_desKeys[2], 0); // 解密
            value          = des(value, m_desKeys[1], 1); // 加密
            value          = des(value, m_desKeys[0], 0); // 解密
            u64BeToBytes(value, output);
            break;
        }
        case CipherAlgorithm::Rc2Cbc:
            rc2DecryptBlockWithSchedule(m_rc2Keys, input, output);
            break;
        case CipherAlgorithm::Aes128Cbc:
        case CipherAlgorithm::Aes192Cbc:
        case CipherAlgorithm::Aes256Cbc:
            m_aes.decryptBlock(input, output);
            break;
        default:
            break;
        }
    }

private:
    CipherSpec   m_spec;
    uint64_t     m_desKeys[3]  = {0, 0, 0};
    uint16_t     m_rc2Keys[64] = {0};
    AesDecryptor m_aes;
};

bool isValidIterations(const int iterations)
{
    return iterations > 0 && iterations <= 1000000;
}
}

std::size_t hashLength(const HashAlgorithm algorithm)
{
    return algorithm == HashAlgorithm::Sha256 ? 32U : 20U;
}

void hash(const HashAlgorithm algorithm, const uint8_t* data, const std::size_t length, uint8_t* digest)
{
    if (algorithm == HashAlgorithm::Sha256)
    {
        sha2_256(data, length, digest);
        return;
    }
    SHA1(data, length, digest);
}

void hmac(const HashAlgorithm algorithm,
          const uint8_t*        key,
          const std::size_t     keyLength,
          const uint8_t*        data,
          const std::size_t     dataLength,
          uint8_t*              digest)
{
    const std::size_t digestSize = hashLength(algorithm);

    uint8_t normalizedKey[kHashBlockSize] = {0};
    if (keyLength > kHashBlockSize)
    {
        hash(algorithm, key, keyLength, normalizedKey);
    }
    else if (key != nullptr && keyLength > 0U)
    {
        std::memcpy(normalizedKey, key, keyLength);
    }

    uint8_t innerPad[kHashBlockSize];
    uint8_t outerPad[kHashBlockSize];
    for (std::size_t index = 0; index < kHashBlockSize; ++index)
    {
        innerPad[index] = static_cast<uint8_t>(normalizedKey[index] ^ 0x36U);
        outerPad[index] = static_cast<uint8_t>(normalizedKey[index] ^ 0x5CU);
    }

    std::vector<uint8_t> innerData(kHashBlockSize + dataLength, 0U);
    std::memcpy(innerData.data(), innerPad, kHashBlockSize);
    if (data != nullptr && dataLength > 0U)
    {
        std::memcpy(innerData.data() + kHashBlockSize, data, dataLength);
    }

    std::vector<uint8_t> innerDigest(digestSize, 0U);
    hash(algorithm, innerData.data(), innerData.size(), innerDigest.data());

    std::vector<uint8_t> outerData(kHashBlockSize + digestSize, 0U);
    std::memcpy(outerData.data(), outerPad, kHashBlockSize);
    std::memcpy(outerData.data() + kHashBlockSize, innerDigest.data(), digestSize);

    hash(algorithm, outerData.data(), outerData.size(), digest);
}

std::vector<uint8_t> encodePassword(const std::string& password)
{
    // BMPString：UTF-16BE 编码，并追加结尾的 0x0000
    std::vector<uint8_t> encoded;
    encoded.reserve(password.size() * 2U + 2U);

    std::size_t index = 0U;
    while (index < password.size())
    {
        const unsigned char lead       = static_cast<unsigned char>(password[index]);
        uint32_t            codePoint  = 0U;
        std::size_t         extraBytes = 0U;

        if (lead < 0x80U)
        {
            codePoint  = lead;
            extraBytes = 0U;
        }
        else if ((lead & 0xE0U) == 0xC0U)
        {
            codePoint  = lead & 0x1FU;
            extraBytes = 1U;
        }
        else if ((lead & 0xF0U) == 0xE0U)
        {
            codePoint  = lead & 0x0FU;
            extraBytes = 2U;
        }
        else if ((lead & 0xF8U) == 0xF0U)
        {
            codePoint  = lead & 0x07U;
            extraBytes = 3U;
        }
        else
        {
            // 非法 UTF-8，按单字节处理
            codePoint  = lead;
            extraBytes = 0U;
        }

        if (index + extraBytes >= password.size())
        {
            extraBytes = 0U;
            codePoint  = lead;
        }
        for (std::size_t byteIndex = 1U; byteIndex <= extraBytes; ++byteIndex)
        {
            const unsigned char continuation = static_cast<unsigned char>(password[index + byteIndex]);
            codePoint                        = (codePoint << 6) | (continuation & 0x3FU);
        }
        index += extraBytes + 1U;

        if (codePoint <= 0xFFFFU)
        {
            encoded.push_back(static_cast<uint8_t>((codePoint >> 8) & 0xFFU));
            encoded.push_back(static_cast<uint8_t>(codePoint & 0xFFU));
        }
        else
        {
            // UTF-16 代理对
            const uint32_t adjusted = codePoint - 0x10000U;
            const uint16_t high     = static_cast<uint16_t>(0xD800U + (adjusted >> 10));
            const uint16_t low      = static_cast<uint16_t>(0xDC00U + (adjusted & 0x3FFU));
            encoded.push_back(static_cast<uint8_t>((high >> 8) & 0xFFU));
            encoded.push_back(static_cast<uint8_t>(high & 0xFFU));
            encoded.push_back(static_cast<uint8_t>((low >> 8) & 0xFFU));
            encoded.push_back(static_cast<uint8_t>(low & 0xFFU));
        }
    }

    encoded.push_back(0x00U);
    encoded.push_back(0x00U);
    return encoded;
}

std::vector<uint8_t> pkcs12Kdf(const std::vector<uint8_t>& password,
                               const std::vector<uint8_t>& salt,
                               const int                   iterations,
                               const uint8_t               id,
                               const std::size_t           keyLength,
                               const HashAlgorithm         algorithm)
{
    std::vector<uint8_t> result;
    if (!isValidIterations(iterations) || keyLength == 0U)
    {
        return result;
    }

    const std::size_t digestSize = hashLength(algorithm);
    const std::size_t blockSize  = kHashBlockSize;

    // D：由 id 重复 blockSize 次构成
    std::vector<uint8_t> diversifier(blockSize, id);

    // S：盐值循环填充到 blockSize 的整数倍
    std::vector<uint8_t> expandedSalt;
    if (!salt.empty())
    {
        expandedSalt.resize(((salt.size() + blockSize - 1U) / blockSize) * blockSize);
        for (std::size_t index = 0; index < expandedSalt.size(); ++index)
        {
            expandedSalt[index] = salt[index % salt.size()];
        }
    }

    // P：密码循环填充到 blockSize 的整数倍
    std::vector<uint8_t> expandedPassword;
    if (!password.empty())
    {
        expandedPassword.resize(((password.size() + blockSize - 1U) / blockSize) * blockSize);
        for (std::size_t index = 0; index < expandedPassword.size(); ++index)
        {
            expandedPassword[index] = password[index % password.size()];
        }
    }

    std::vector<uint8_t> combined = expandedSalt;
    combined.insert(combined.end(), expandedPassword.begin(), expandedPassword.end());

    std::vector<uint8_t> block(blockSize + combined.size(), 0U);
    std::copy(diversifier.begin(), diversifier.end(), block.begin());

    while (result.size() < keyLength)
    {
        std::copy(combined.begin(), combined.end(), block.begin() + static_cast<std::ptrdiff_t>(blockSize));

        std::vector<uint8_t> digest(digestSize, 0U);
        hash(algorithm, block.data(), block.size(), digest.data());
        for (int round = 1; round < iterations; ++round)
        {
            hash(algorithm, digest.data(), digest.size(), digest.data());
        }

        result.insert(result.end(), digest.begin(), digest.end());

        if (!combined.empty())
        {
            std::vector<uint8_t> repeated(blockSize, 0U);
            for (std::size_t index = 0; index < blockSize; ++index)
            {
                repeated[index] = digest[index % digestSize];
            }

            for (std::size_t offset = 0; offset + blockSize <= combined.size(); offset += blockSize)
            {
                unsigned int carry = 1U;
                for (std::size_t index = blockSize; index-- > 0U;)
                {
                    const unsigned int sum  = static_cast<unsigned int>(combined[offset + index]) + repeated[index] + carry;
                    combined[offset + index] = static_cast<uint8_t>(sum & 0xFFU);
                    carry                    = sum >> 8;
                }
            }
        }
    }

    result.resize(keyLength);
    return result;
}

std::vector<uint8_t> pbkdf2(const std::vector<uint8_t>& password,
                            const std::vector<uint8_t>& salt,
                            const int                   iterations,
                            const std::size_t           keyLength,
                            const HashAlgorithm         algorithm)
{
    std::vector<uint8_t> result;
    if (!isValidIterations(iterations) || keyLength == 0U)
    {
        return result;
    }

    const std::size_t digestSize = hashLength(algorithm);
    uint32_t          blockIndex = 1U;

    while (result.size() < keyLength)
    {
        std::vector<uint8_t> input = salt;
        input.push_back(static_cast<uint8_t>((blockIndex >> 24) & 0xFFU));
        input.push_back(static_cast<uint8_t>((blockIndex >> 16) & 0xFFU));
        input.push_back(static_cast<uint8_t>((blockIndex >> 8) & 0xFFU));
        input.push_back(static_cast<uint8_t>(blockIndex & 0xFFU));

        std::vector<uint8_t> current(digestSize, 0U);
        hmac(algorithm, password.data(), password.size(), input.data(), input.size(), current.data());

        std::vector<uint8_t> accumulated = current;
        for (int round = 1; round < iterations; ++round)
        {
            hmac(algorithm, password.data(), password.size(), current.data(), current.size(), current.data());
            for (std::size_t index = 0; index < digestSize; ++index)
            {
                accumulated[index] = static_cast<uint8_t>(accumulated[index] ^ current[index]);
            }
        }

        result.insert(result.end(), accumulated.begin(), accumulated.end());
        ++blockIndex;
    }

    result.resize(keyLength);
    return result;
}

bool cbcDecrypt(const CipherSpec&           spec,
                const std::vector<uint8_t>& key,
                const std::vector<uint8_t>& iv,
                const std::vector<uint8_t>& cipherText,
                std::vector<uint8_t>&       plainText,
                std::string&                error)
{
    plainText.clear();

    if (spec.blockLength == 0U)
    {
        error = "未指定的分组长度";
        return false;
    }
    if (key.size() != spec.keyLength)
    {
        error = "密钥长度与算法不匹配";
        return false;
    }
    if (iv.size() != spec.ivLength)
    {
        error = "IV 长度与算法不匹配";
        return false;
    }
    if (cipherText.empty() || (cipherText.size() % spec.blockLength) != 0U)
    {
        error = "密文长度不是分组长度的整数倍";
        return false;
    }

    BlockDecryptor decryptor;
    if (!decryptor.init(spec, key))
    {
        error = "分组算法初始化失败";
        return false;
    }

    const std::size_t blockLength = spec.blockLength;
    plainText.resize(cipherText.size());

    std::vector<uint8_t> previous(iv);
    std::vector<uint8_t> decryptedBlock(blockLength, 0U);

    for (std::size_t offset = 0; offset < cipherText.size(); offset += blockLength)
    {
        decryptor.decrypt(cipherText.data() + offset, decryptedBlock.data());
        for (std::size_t index = 0; index < blockLength; ++index)
        {
            plainText[offset + index] = static_cast<uint8_t>(decryptedBlock[index] ^ previous[index]);
        }
        std::copy(cipherText.begin() + static_cast<std::ptrdiff_t>(offset),
                  cipherText.begin() + static_cast<std::ptrdiff_t>(offset + blockLength),
                  previous.begin());
    }

    // 去除 PKCS#7 填充
    const uint8_t paddingLength = plainText.back();
    if (paddingLength == 0U || paddingLength > blockLength || paddingLength > plainText.size())
    {
        error = "填充校验失败";
        plainText.clear();
        return false;
    }
    for (std::size_t index = 0; index < paddingLength; ++index)
    {
        if (plainText[plainText.size() - 1U - index] != paddingLength)
        {
            error = "填充校验失败";
            plainText.clear();
            return false;
        }
    }
    plainText.resize(plainText.size() - paddingLength);
    return true;
}

bool makeCipherSpec(const CipherAlgorithm algorithm, CipherSpec& spec)
{
    spec           = CipherSpec();
    spec.algorithm = algorithm;
    switch (algorithm)
    {
    case CipherAlgorithm::DesCbc:
        spec.keyLength   = 8U;
        spec.blockLength = 8U;
        spec.ivLength    = 8U;
        return true;
    case CipherAlgorithm::TripleDes2KeyCbc:
        spec.keyLength   = 16U;
        spec.blockLength = 8U;
        spec.ivLength    = 8U;
        return true;
    case CipherAlgorithm::TripleDes3KeyCbc:
        spec.keyLength   = 24U;
        spec.blockLength = 8U;
        spec.ivLength    = 8U;
        return true;
    case CipherAlgorithm::Rc2Cbc:
        spec.keyLength   = 16U;
        spec.blockLength = 8U;
        spec.ivLength    = 8U;
        return true;
    case CipherAlgorithm::Aes128Cbc:
        spec.keyLength   = 16U;
        spec.blockLength = 16U;
        spec.ivLength    = 16U;
        return true;
    case CipherAlgorithm::Aes192Cbc:
        spec.keyLength   = 24U;
        spec.blockLength = 16U;
        spec.ivLength    = 16U;
        return true;
    case CipherAlgorithm::Aes256Cbc:
        spec.keyLength   = 32U;
        spec.blockLength = 16U;
        spec.ivLength    = 16U;
        return true;
    default:
        return false;
    }
}

void rc2DecryptBlock(const uint8_t*    key,
                     const std::size_t keyLength,
                     const int         effectiveBits,
                     const uint8_t*    input,
                     uint8_t*          output)
{
    uint16_t expanded[64] = {0};
    rc2KeySchedule(key, keyLength, effectiveBits, expanded);
    rc2DecryptBlockWithSchedule(expanded, input, output);
}
}
}
