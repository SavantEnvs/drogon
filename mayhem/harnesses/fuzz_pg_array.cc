// PostgreSQL array text representation scanner (quotes, escapes, nesting): orm::ArrayParser.
#include <drogon/orm/ArrayParser.h>
#include <cstdint>
#include <exception>
#include <string>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    std::string s(reinterpret_cast<const char *>(data), size);  // NUL-terminated copy (API takes a C string)
    try
    {
        drogon::orm::ArrayParser parser(s.c_str());
        for (size_t i = 0; i <= s.size() + 1; ++i)
        {
            auto r = parser.getNext();
            if (r.first == drogon::orm::ArrayParser::done)
                break;
        }
    }
    catch (const std::exception &)
    {
    }
    return 0;
}
