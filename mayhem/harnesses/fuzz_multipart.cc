// multipart/form-data body of an uploaded request: MultiPartParser::parse, then what an upload
// handler does with each file, including HttpFile::save() into the upload directory.
// Input: first line = the Content-Type header value, the rest = the request body.
// A save() that creates anything outside the upload directory aborts (path-traversal oracle).
#include <drogon/drogon.h>
#include <drogon/MultiPart.h>
#include <drogon/HttpRequest.h>
#include <trantor/utils/Logger.h>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <unistd.h>

namespace fs = std::filesystem;
static fs::path g_base, g_upload;

extern "C" int LLVMFuzzerInitialize(int *, char ***)
{
    const char *tmp = getenv("TMPDIR");
    std::string tmpl = std::string(tmp && *tmp ? tmp : "/tmp") + "/drogon_mp_XXXXXX";
    if (!mkdtemp(&tmpl[0]))
        abort();
    g_base = tmpl;
    g_upload = g_base / "a" / "b" / "c" / "uploads";
    drogon::app().setUploadPath(g_upload.string());
    trantor::Logger::setLogLevel(trantor::Logger::kFatal);
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    trantor::Logger::setLogLevel(trantor::Logger::kFatal);
    std::string in(reinterpret_cast<const char *>(data), size);
    auto nl = in.find('\n');
    if (nl == std::string::npos)
        return -1;
    auto req = drogon::HttpRequest::newHttpRequest();
    req->setMethod(drogon::Post);
    req->addHeader("content-type", in.substr(0, nl));
    req->setBody(in.substr(nl + 1));
    drogon::MultiPartParser mp;
    if (mp.parse(req) != 0)
        return 0;
    for (auto &kv : mp.getParameters())
        (void)kv.second.size();
    auto &files = mp.getFiles();
    if (files.empty())
        return 0;
    std::error_code ec;
    fs::create_directories(g_upload, ec);
    for (auto &f : files)
    {
        (void)f.getFileName();
        (void)f.getFileExtension();
        (void)f.getItemName();
        (void)f.getFileType();
        (void)f.getContentType();
        (void)f.getMd5();
        (void)f.getContentTransferEncoding();
        (void)f.save();
    }
    // Anything created under g_base but outside g_upload escaped the upload directory.
    for (auto it = fs::recursive_directory_iterator(g_base, ec);
         it != fs::recursive_directory_iterator();
         it.increment(ec))
    {
        if (ec)
            break;
        auto rel = it->path().lexically_relative(g_upload);
        auto up = fs::path("..");
        bool inside = !rel.empty() && *rel.begin() != up;
        bool ancestor = g_upload.string().rfind(it->path().string(), 0) == 0;
        if (!inside && !ancestor)
        {
            fprintf(stderr, "upload escaped the upload dir: %s\n", it->path().c_str());
            abort();
        }
    }
    fs::remove_all(g_base / "a", ec);  // per-input reset
    return 0;
}
