// HttpClient side: parse a server's HTTP response (status line, headers, content-length,
// chunked and close-delimited bodies), then read what a client would (body, cookies, JSON).
// Same entry the upstream unit test uses (lib/tests/unittests/HttpResponseParserTest.cc).
#include "HttpResponseParser.h"
#include "HttpResponseImpl.h"
#include <trantor/utils/Logger.h>
#include <cstdint>
#include <cstddef>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    trantor::Logger::setLogLevel(trantor::Logger::kFatal);
    drogon::HttpResponseParser parser{trantor::TcpConnectionPtr{}};
    trantor::MsgBuffer buf;
    buf.append(reinterpret_cast<const char *>(data), size);
    bool ok = parser.parseResponse(&buf);
    if (ok && !parser.gotAll())
        ok = parser.parseResponseOnClose();  // the peer closed: close-delimited body ends here
    if (ok && parser.gotAll())
    {
        auto &resp = parser.responseImpl();
        (void)resp->getBody();
        (void)resp->getCookies();
        (void)resp->getJsonObject();
        (void)resp->contentType();
        (void)resp->getHeaders().size();
    }
    return 0;
}
