// Application config parsing: YAML (yaml-cpp -> Json::Value conversion) and JSON config adapters,
// the code app().loadConfigFile() runs. Byte 0 selects YAML or JSON.
#include "YamlConfigAdapter.h"
#include "JsonConfigAdapter.h"
#include <trantor/utils/Logger.h>
#include <cstdint>
#include <exception>
#include <string>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size < 1)
        return -1;
    trantor::Logger::setLogLevel(trantor::Logger::kFatal);
    std::string s(reinterpret_cast<const char *>(data + 1), size - 1);
    try
    {
        Json::Value v;
        if (data[0] & 1)
            v = drogon::YamlConfigAdapter().getJson(s);
        else
            v = drogon::JsonConfigAdapter().getJson(s);
        (void)v.toStyledString();
    }
    catch (const std::exception &)
    {
    }
    return 0;
}
