#include "config.h"
#include "CryptoAlgorithmRegistry.h"
#include "CryptoAlgorithmSHA1.h"
#include "CryptoAlgorithmSHA256.h"
#include "CryptoAlgorithmSHA384.h"
#include "CryptoAlgorithmSHA512.h"
#include <pal/crypto/CryptoDigest.h>
#include <mbedtls/md.h>

namespace WebCore {
void CryptoAlgorithmRegistry::platformRegisterAlgorithms()
{
    registerAlgorithm<CryptoAlgorithmSHA1>();
    registerAlgorithm<CryptoAlgorithmSHA256>();
    registerAlgorithm<CryptoAlgorithmSHA384>();
    registerAlgorithm<CryptoAlgorithmSHA512>();
}
}

namespace PAL::Crypto {
struct CryptoDigestContext {
    mbedtls_md_context_t state;
    size_t length { 0 };
    CryptoDigestContext() { mbedtls_md_init(&state); }
    ~CryptoDigestContext() { mbedtls_md_free(&state); }
};

CryptoDigest::CryptoDigest() = default;
CryptoDigest::~CryptoDigest() = default;

std::unique_ptr<CryptoDigest> CryptoDigest::create(Algorithm algorithm)
{
    mbedtls_md_type_t type;
    switch (algorithm) {
    case Algorithm::SHA_1: type = MBEDTLS_MD_SHA1; break;
    case Algorithm::SHA_256: type = MBEDTLS_MD_SHA256; break;
    case Algorithm::SHA_384: type = MBEDTLS_MD_SHA384; break;
    case Algorithm::SHA_512: type = MBEDTLS_MD_SHA512; break;
    default: return nullptr;
    }
    auto* info = mbedtls_md_info_from_type(type);
    if (!info)
        return nullptr;
    auto context = std::make_unique<CryptoDigestContext>();
    if (mbedtls_md_setup(&context->state, info, 0) || mbedtls_md_starts(&context->state))
        return nullptr;
    context->length = mbedtls_md_get_size(info);
    auto digest = makeUnique<CryptoDigest>();
    digest->m_context = WTF::move(context);
    return digest;
}

void CryptoDigest::addBytes(std::span<const uint8_t> bytes)
{
    if (m_context && !bytes.empty() && mbedtls_md_update(&m_context->state, bytes.data(), bytes.size()))
        m_context = nullptr;
}

Vector<uint8_t> CryptoDigest::computeHash()
{
    auto context = WTF::move(m_context);
    if (!context)
        return { };
    Vector<uint8_t> result(context->length);
    if (mbedtls_md_finish(&context->state, result.mutableSpan().data()))
        return { };
    return result;
}
}
