// Streaming multipart parser (RequestStreamReader's upload path), fed in fuzz-chosen chunks.
// Input: byte 0 = chunk size seed, then first line = Content-Type value, the rest = the body.
#include "MultipartStreamParser.h"
#include <trantor/utils/Logger.h>
#include <cstdint>
#include <string>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size < 1)
        return -1;
    trantor::Logger::setLogLevel(trantor::Logger::kFatal);
    size_t chunk = (data[0] % 64) + 1;
    std::string in(reinterpret_cast<const char *>(data + 1), size - 1);
    auto nl = in.find('\n');
    if (nl == std::string::npos)
        return -1;
    drogon::MultipartStreamParser parser(in.substr(0, nl));
    size_t pos = nl + 1;
    size_t total = 0;
    auto headerCb = [](drogon::MultipartHeader h) {
        (void)h.name.size();
        (void)h.filename.size();
        (void)h.contentType.size();
    };
    auto dataCb = [&total](const char *p, size_t n) {
        if (n)
            total += (unsigned char)p[0] + (unsigned char)p[n - 1];
    };
    while (pos < in.size() && parser.isValid() && !parser.isFinished())
    {
        size_t n = std::min(chunk, in.size() - pos);
        parser.parse(in.data() + pos, n, headerCb, dataCb);
        pos += n;
    }
    return total == 0xFFFFFFFFu ? 1 : 0;
}
