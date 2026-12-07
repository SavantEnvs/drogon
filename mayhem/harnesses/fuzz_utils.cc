// drogon::utils codecs applied to untrusted request data: base64, URL/path decoding,
// gzip/brotli decompression (Content-Encoding), hex, HTTP dates, UTF-8 checks, splitting.
// Byte 0 selects the function, the rest is its argument. Round-trips assert the codec.
#include <drogon/utils/Utilities.h>
#include <trantor/utils/Logger.h>
#include <cstdint>
#include <cstdlib>
#include <string>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size < 1)
        return -1;
    trantor::Logger::setLogLevel(trantor::Logger::kFatal);
    using namespace drogon::utils;
    const char *p = reinterpret_cast<const char *>(data + 1);
    size_t n = size - 1;
    std::string s(p, n);
    switch (data[0] % 10)
    {
        case 0:
        {
            (void)isBase64(s);
            auto d = base64Decode(s);
            auto e = base64Encode(s);
            if (base64Decode(e) != s)
                abort();
            (void)d;
            break;
        }
        case 1:
        {
            (void)urlDecode(p, p + n);
            auto e = urlEncodeComponent(s);
            if (urlDecode(e) != s)
                abort();
            break;
        }
        case 2:
            (void)urlDecodePath(p, p + n);
            (void)needUrlDecoding(p, p + n);
            break;
        case 3:
            (void)gzipDecompress(p, n);
            break;
        case 4:
            (void)brotliDecompress(p, n);
            break;
        case 5:
            // Both assert(length % 2 == 0) (Utilities.cc): an even length is the caller's contract.
            (void)hexToBinaryString(p, n & ~size_t(1));
            (void)hexToBinaryVector(p, n & ~size_t(1));
            break;
        case 6:
            (void)getHttpDate(s);
            break;
        case 7:
            (void)isValidUTF8(s);
            (void)isInteger(s);
            break;
        case 8:
            (void)splitString(s, ",");
            (void)splitStringToSet(s, ";");
            break;
        case 9:
            (void)base64DecodeToVector(s);
            (void)base64Decode(std::string_view(s));
            break;
    }
    return 0;
}
