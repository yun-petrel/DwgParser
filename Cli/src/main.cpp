#include <cstdio>
#include <iostream>

#include "cli.hpp"

namespace {

struct StdoutFlushGuard {
    StdoutFlushGuard() {
        std::setvbuf(stdout, nullptr, _IONBF, 0);
        std::cout.setf(std::ios::unitbuf);
    }
} g_stdout_flush_guard;
}

int main(int argc, char** argv) { return dwg_cli::RunMain(argc, argv); }

#ifdef _WIN32

int wmain(int argc, wchar_t** argv) { return dwg_cli::RunMainWide(argc, argv); }
#endif
