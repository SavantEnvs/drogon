// `drogon_ctl create view <file.csp>` as a standalone CLI: compiles a CSP view template into
// C++ (<%inc %>, <%c++ %>, [[ ]], {% %}, <%view %>, <%layout %>). Built with afl-clang-fast++
// from drogon_ctl/create_view.cc. Usage: csp_view <input>. The fuzzer's input file has no .csp
// suffix, which create view requires, so the bytes are copied to fuzz_view.csp inside a private
// mkdtemp() directory under $TMPDIR (or /tmp) that this process chdir()s into: the runner's cwd
// may be read-only or shared by parallel instances. That relative path is handed to the command
// exactly as drogon_ctl's `create view fuzz_view.csp` would (drogon_ctl/main.cc -> exeCommand ->
// handleCommand); the generated fuzz_view.h/.cc land in the same directory, which an atexit
// handler removes (create_view's own exit(1) on invalid templates runs it too). Because of that
// exit(1) this is a file-input (AFL) target rather than a libFuzzer harness. A failure to set
// up the directory or copy the input aborts loudly instead of silently skipping the parser.
#include "create_view.h"
#include <unistd.h>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

static std::string g_dir;

static void cleanup()
{
    if (g_dir.empty())
        return;
    for (const char *f : {"fuzz_view.csp", "fuzz_view.h", "fuzz_view.cc"})
        unlink((g_dir + "/" + f).c_str());
    if (chdir("/") == 0)
        rmdir(g_dir.c_str());
}

[[noreturn]] static void die(const std::string &what)
{
    std::cerr << "csp_view: harness setup failed: " << what << ": "
              << std::strerror(errno) << "\n";
    std::abort();
}

int main(int argc, char *argv[])
{
    if (argc != 2)
    {
        std::cerr << "usage: " << argv[0] << " <template>\n";
        return 2;
    }
    // Resolve the input before leaving the cwd, so a relative path still works.
    char *input = realpath(argv[1], nullptr);
    if (!input)
        die(std::string("realpath ") + argv[1]);

    const char *tmp = std::getenv("TMPDIR");
    std::string tmpl = std::string(tmp && *tmp ? tmp : "/tmp") + "/csp_view.XXXXXX";
    std::vector<char> buf(tmpl.begin(), tmpl.end());
    buf.push_back('\0');
    if (!mkdtemp(buf.data()))
        die("mkdtemp " + tmpl);
    g_dir = buf.data();
    std::atexit(cleanup);
    if (chdir(g_dir.c_str()) != 0)
        die("chdir " + g_dir);
    {
        std::ifstream in(input, std::ios::binary);
        std::ofstream out("fuzz_view.csp", std::ios::binary | std::ios::trunc);
        if (!in)
            die(std::string("open ") + input);
        if (!out)
            die("create " + g_dir + "/fuzz_view.csp");
        // operator<< on an empty streambuf sets failbit; that is an empty template, not an error.
        if (in.peek() != std::ifstream::traits_type::eof())
            out << in.rdbuf();
        out.flush();
        if (!out)
            die("write " + g_dir + "/fuzz_view.csp");
    }
    std::free(input);
    std::vector<std::string> params{"fuzz_view.csp"};
    drogon_ctl::create_view cmd;
    cmd.handleCommand(params);
    return 0;
}
