#include "cli.h"
#include <filesystem>
#include <iostream>
#include <unistd.h>
#include <vector>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

namespace {
std::filesystem::path executable() {
#ifdef __APPLE__
    uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::vector<char> buffer(size);
    if (_NSGetExecutablePath(buffer.data(), &size)) throw std::runtime_error("Cannot locate executable");
    return std::filesystem::canonical(buffer.data());
#else
    return std::filesystem::canonical("/proc/self/exe");
#endif
}
} // namespace

int main(int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "serve") {
        try {
            auto script = (executable().parent_path() / "viewer.py").string();
            std::string python = "python3";
            std::vector<char*> args{python.data(), script.data()};
            args.insert(args.end(), argv + 2, argv + argc + 1);
            execvp(python.c_str(), args.data());
            throw std::runtime_error("serve requires Python 3");
        } catch (const std::exception& e) {
            std::cerr << e.what() << '\n';
            return 1;
        }
    }
    return runCLI(argc, argv);
}
