// WebSocket frame parser (opcodes, 16/64-bit lengths, masking, fragmentation, control frames).
// First byte selects the side: server parses masked client frames, client parses server frames.
#include "WebSocketConnectionImpl.h"
#include <trantor/utils/Logger.h>
#include <cstdint>
#include <cstddef>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size < 1)
        return -1;
    trantor::Logger::setLogLevel(trantor::Logger::kFatal);
    bool isServer = data[0] & 1;
    drogon::WebSocketMessageParser parser;
    trantor::MsgBuffer buf;
    buf.append(reinterpret_cast<const char *>(data + 1), size - 1);
    while (buf.readableBytes() > 0)
    {
        size_t before = buf.readableBytes();
        if (!parser.parse(&buf, isServer))
            break;
        std::string msg;
        drogon::WebSocketMessageType type;
        if (parser.gotAll(msg, type))
            (void)msg.size();
        if (buf.readableBytes() == before)
            break;
    }
    return 0;
}
