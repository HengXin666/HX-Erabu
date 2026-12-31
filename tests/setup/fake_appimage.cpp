// A stand-in AppImage for test_setup_update.sh. The test copies it, patches in the type 2 magic and appends
// "\nfake:<version>:<ok|fail>:<installer|none>\n"; this reads that trailer from its own file and answers
// --version, --self-test (fails for "fail"), --install-integration (logs the version to $HOME/integrations.log) and
// --appimage-extract (writes squashfs-root/usr/share/hx/hx-appimage-install.sh unless "none")
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>

namespace fs = std::filesystem;

int main(int argc, char **argv)
{
    std::ifstream self("/proc/self/exe", std::ios::binary);
    const std::string bytes((std::istreambuf_iterator<char>(self)), {});
    const auto at = bytes.rfind("\nfake:");
    if (at == std::string::npos)
        return 3;
    std::istringstream trailer(bytes.substr(at + 6));
    std::string version, health, installer;
    std::getline(trailer, version, ':');
    std::getline(trailer, health, ':');
    std::getline(trailer, installer, '\n');
    const std::string arg = argc > 1 ? argv[1] : "";
    if (arg == "--version") {
        std::printf("hx-erabu %s\n", version.c_str());
        return 0;
    }
    if (arg == "--self-test")
        return health == "ok" ? 0 : 1;
    if (arg == "--install-integration") {
        std::ofstream(std::string(std::getenv("HOME")) + "/integrations.log", std::ios::app) << version << "\n";
        return 0;
    }
    if (arg == "--appimage-extract") {
        if (installer == "none")
            return 0;
        const fs::path out = "squashfs-root/usr/share/hx/hx-appimage-install.sh";
        fs::create_directories(out.parent_path());
        fs::copy_file(FAKE_INSTALLER, out, fs::copy_options::overwrite_existing);
        return 0;
    }
    return 2;
}
