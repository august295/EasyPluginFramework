#ifndef __PFX_PARSER_SERVICE_H__
#define __PFX_PARSER_SERVICE_H__

#include "pfx_parser_types.h"

namespace core
{
/**
 * @brief PFX/P12 解析服务
 *
 * 使用 endecode 的 ASN.1 解析能力完成 PFX 结构展开，
 * 并在内部实现 PKCS#12 KDF / PBKDF2 / RC2 / 3DES / AES-CBC 完成密码解密。
 */
class PfxParserService
{
public:
    PfxParseResult parse(const PfxParseRequest& request) const;
};
}

#endif
