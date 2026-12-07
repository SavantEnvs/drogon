// The drogon HTTP server over loopback: each input is the raw byte stream a client sends on one
// TCP connection. It reaches HttpServer::onMessage, HttpRequestParser (request line, headers,
// content-length, chunked bodies, Expect: 100-continue, pipelining), the routers, the static file
// router (Range), request parameter/cookie/JSON parsing, MultiPartParser, the RealIpResolver
// plugin (x-forwarded-for), WebSocket upgrade + frames, and response serialization.
//
// State kept across inputs on purpose: one drogon app, started once on 127.0.0.1:<pid-derived
// port> with one IO thread, and a read-only document root. Every input uses a fresh connection
// that ends with the client's half-close; the harness reads until the server closes it.
#include <drogon/drogon.h>
#include <drogon/MultiPart.h>
#include <drogon/WebSocketController.h>
#include <drogon/plugins/RealIpResolver.h>
#include <trantor/utils/Logger.h>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <future>
#include <string>
#include <thread>

using namespace drogon;

class FuzzWs : public WebSocketController<FuzzWs>
{
  public:
    void handleNewMessage(const WebSocketConnectionPtr &conn,
                          std::string &&msg,
                          const WebSocketMessageType &type) override
    {
        if (type == WebSocketMessageType::Text || type == WebSocketMessageType::Binary)
            conn->send(msg);
    }
    void handleNewConnection(const HttpRequestPtr &, const WebSocketConnectionPtr &) override
    {
    }
    void handleConnectionClosed(const WebSocketConnectionPtr &) override
    {
    }
    WS_PATH_LIST_BEGIN
    WS_PATH_ADD("/ws");
    WS_PATH_LIST_END
};

static uint16_t g_port;
static std::thread g_server;

static void stopServer()
{
    app().quit();
    if (g_server.joinable())
        g_server.join();
}

extern "C" int LLVMFuzzerInitialize(int *, char ***)
{
    const char *tmp = getenv("TMPDIR");
    std::string tmpl = std::string(tmp && *tmp ? tmp : "/tmp") + "/drogon_srv_XXXXXX";
    if (!mkdtemp(&tmpl[0]))
        abort();
    std::string root = tmpl + "/www", up = tmpl + "/uploads";
    utils::createPath(root);
    utils::createPath(up);
    std::ofstream(root + "/index.html") << "<html><body>drogon fuzz</body></html>\n";
    std::ofstream(root + "/data.txt") << std::string(4096, 'x');

    g_port = static_cast<uint16_t>(20000 + getpid() % 30000);
    Json::Value rip;
    rip["trust_ips"].append("127.0.0.1");
    rip["trust_ips"].append("::1/128");
    rip["trust_ips"].append("10.0.0.0/8");
    rip["from_header"] = "x-forwarded-for";
    app().addPlugin("drogon::plugin::RealIpResolver", {}, rip);

    app()
        .setLogLevel(trantor::Logger::kFatal)
        .addListener("127.0.0.1", g_port)
        .setThreadNum(1)
        .setDocumentRoot(root)
        .setUploadPath(up)
        .setClientMaxBodySize(1 << 20)
        .setIdleConnectionTimeout(0)
        .registerHandler(
            "/x/{1}",
            [](const HttpRequestPtr &req,
               std::function<void(const HttpResponsePtr &)> &&cb,
               const std::string &p1) {
                std::string out = p1;
                for (auto &kv : req->getParameters())
                    out += kv.first + "=" + kv.second + ";";
                for (auto &kv : req->getCookies())
                    out += kv.first + ":" + kv.second + ";";
                if (auto json = req->getJsonObject())
                    out += json->toStyledString();
                MultiPartParser mp;
                if (mp.parse(req) == 0)
                    for (auto &f : mp.getFiles())
                        out += f.getFileName() + std::string(f.getFileExtension()) +
                               f.getMd5();
                out += plugin::RealIpResolver::GetRealAddr(req).toIpPort();
                auto resp = HttpResponse::newHttpResponse();
                resp->setBody(out);
                cb(resp);
            },
            {Get, Post, Put, Delete, Patch, Options, Head});

    std::promise<void> ready;
    auto fut = ready.get_future();
    app().registerBeginningAdvice([&ready]() { ready.set_value(); });
    g_server = std::thread([]() { app().run(); });
    fut.wait();
    trantor::Logger::setLogLevel(trantor::Logger::kFatal);
    std::atexit(stopServer);
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0)
        abort();
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(g_port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0)
    {
        perror("connect");
        abort();
    }
    size_t off = 0;
    while (off < size)
    {
        ssize_t n = send(fd, data + off, size - off, MSG_NOSIGNAL);
        if (n <= 0)
            break;  // the server closed the connection (e.g. a bad request)
        off += static_cast<size_t>(n);
    }
    shutdown(fd, SHUT_WR);
    char buf[16384];
    while (recv(fd, buf, sizeof(buf), 0) > 0)
    {
    }
    close(fd);
    return 0;
}
