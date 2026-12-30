#include "finish.hpp"
#include <fstream>
#include <sstream>
#ifdef _WIN32
#include <windows.h>
#else
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <fcntl.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#endif

namespace patina {
namespace fs = std::filesystem;
namespace {
#ifdef _WIN32
// Only the explicitly configured Sculta or an installed copy may run. Never
// resolve an executable relative to an MCP client's asset directory.
Path scultaExe() {
    auto env = [](const wchar_t *name) {
        wchar_t value[32768]{};
        DWORD n = GetEnvironmentVariableW(name, value, 32768);
        return n && n < 32768 ? Path(value) : Path{};
    };
    Path configured = env(L"SCULTA_EXE");
    if (!configured.empty()) {
        if (!configured.is_absolute() || !fs::is_regular_file(configured))
            throw std::runtime_error("SCULTA_EXE must point to an installed executable (absolute path)");
        return configured;
    }
    for (auto dir : {env(L"LOCALAPPDATA"), env(L"USERPROFILE") / L"AppData/Local"}) {
        Path file = dir / L"sculta/bin/sculta.exe";
        if (file.is_absolute() && fs::is_regular_file(file))
            return file;
    }
    std::wistringstream dirs(env(L"PATH").wstring());
    std::wstring dir;
    while (std::getline(dirs, dir, L';')) {
        auto file = Path(dir) / L"sculta.exe";
        if (file.is_absolute() && fs::is_regular_file(file))
            return file;
    }
    throw std::runtime_error("Install Sculta, set SCULTA_EXE or pass an exported .glb");
}

struct Handle {
    HANDLE h;
    ~Handle() {
        if (h && h != INVALID_HANDLE_VALUE)
            CloseHandle(h);
    }
};
struct Scratch {
    Path file;
    ~Scratch() {
        std::error_code ec;
        fs::remove(file, ec);
    }
};

bool runSculta(const Path &src, const Path &out, const Path &log) {
    auto exe = scultaExe();
    SECURITY_ATTRIBUTES attr{sizeof(attr), nullptr, TRUE};
    Handle file{
        CreateFileW(log.c_str(), GENERIC_WRITE, 0, &attr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr)};
    Handle null{CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &attr,
                            OPEN_EXISTING, 0, nullptr)};
    if (file.h == INVALID_HANDLE_VALUE || null.h == INVALID_HANDLE_VALUE)
        throw std::runtime_error("Cannot create Sculta log");
    auto quote = [](const Path &p) {
        if (p.native().find(L'"') != std::wstring::npos)
            throw std::invalid_argument("Invalid file name");
        return L"\"" + p.native() + L"\"";
    };
    std::wstring args =
        quote(exe) + L" eval --json --no-fs --strict --scene --out " + quote(out) + L" " + quote(src);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = null.h;
    si.hStdOutput = si.hStdError = file.h;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), args.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr,
                        nullptr, &si, &pi))
        throw std::runtime_error("Failed to start Sculta");
    Handle thread{pi.hThread}, process{pi.hProcess};
    if (WaitForSingleObject(process.h, 120000) != WAIT_OBJECT_0) {
        TerminateProcess(process.h, 1);
        WaitForSingleObject(process.h, 5000);
        throw std::runtime_error("Sculta timed out after 120 seconds");
    }
    DWORD code = 1;
    GetExitCodeProcess(process.h, &code);
    CloseHandle(file.h);
    file.h = nullptr;
    return code == 0;
}
#else
Path scultaExe() {
    if (const char *configured = std::getenv("SCULTA_EXE"); configured && *configured) {
        Path exe = configured;
        if (!exe.is_absolute() || !fs::is_regular_file(exe) || access(exe.c_str(), X_OK) != 0)
            throw std::runtime_error("SCULTA_EXE must point to an installed executable (absolute path)");
        return exe;
    }
    if (const char *home = std::getenv("HOME"); home && *home) {
        Path exe = Path(home) / ".local/bin/sculta";
        if (exe.is_absolute() && fs::is_regular_file(exe) && access(exe.c_str(), X_OK) == 0)
            return exe;
    }
    const char *search = std::getenv("PATH");
    std::istringstream dirs(search ? search : "");
    std::string dir;
    while (std::getline(dirs, dir, ':')) {
        Path exe = Path(dir) / "sculta";
        if (exe.is_absolute() && fs::is_regular_file(exe) && access(exe.c_str(), X_OK) == 0)
            return exe;
    }
    throw std::runtime_error("Install Sculta, set SCULTA_EXE or pass an exported .glb");
}

struct Scratch {
    Path directory;
    ~Scratch() {
        std::error_code ec;
        fs::remove_all(directory, ec);
    }
};

bool runSculta(const Path &src, const Path &out, const Path &log) {
    auto exe = scultaExe().string();
    std::vector<std::string> args{exe, "eval", "--json", "--no-fs", "--strict",
                                  "--scene", "--out", out.string(), src.string()};
    std::vector<char *> argv;
    for (auto &arg : args)
        argv.push_back(arg.data());
    argv.push_back(nullptr);
    auto *program = exe.c_str();
    auto *arguments = argv.data();
    auto *logName = log.c_str();
    pid_t pid = fork();
    if (pid < 0)
        throw std::runtime_error("Failed to start Sculta");
    if (pid == 0) {
        int input = open("/dev/null", O_RDONLY);
        int output = open(logName, O_WRONLY | O_CREAT | O_EXCL, 0600);
        if (input < 0 || output < 0 || dup2(input, STDIN_FILENO) < 0 ||
            dup2(output, STDOUT_FILENO) < 0 || dup2(output, STDERR_FILENO) < 0)
            _exit(126);
        if (input > STDERR_FILENO)
            close(input);
        if (output > STDERR_FILENO)
            close(output);
        execv(program, arguments);
        _exit(127);
    }

    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(120);
    int status = 0;
    while (std::chrono::steady_clock::now() < deadline) {
        pid_t result = waitpid(pid, &status, WNOHANG);
        if (result == pid)
            return WIFEXITED(status) && WEXITSTATUS(status) == 0;
        if (result < 0 && errno != EINTR)
            throw std::runtime_error("Failed to wait for Sculta");
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    kill(pid, SIGKILL);
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    throw std::runtime_error("Sculta timed out after 120 seconds");
}
#endif

Json evaluate(const Path &src, const Path &out, const Path &log) {
    bool success = runSculta(src, out, log);
    std::ifstream f(log, std::ios::binary);
    auto data = Json::parse(f, nullptr, false);
    if (!success || !data.is_object() || !data.value("ok", false)) {
        f.clear();
        f.seekg(0);
        std::string error(1500, ' ');
        f.read(error.data(), error.size());
        error.resize(static_cast<size_t>(f.gcount()));
        throw std::runtime_error("Sculta evaluation failed: " + error);
    }
    return data.value("warnings", Json::array());
}
} // namespace

Source loadSource(const Path &path) {
    if (!fs::is_regular_file(path))
        throw std::invalid_argument("Source file does not exist");
    auto ext = asciiLower(path.extension().u8string());
    if (ext == u8".glb")
        return {readGlb(path)};
    if (ext != u8".sculta")
        throw std::invalid_argument("Source must be .sculta or .glb");
#ifdef _WIN32
    wchar_t temp[MAX_PATH + 1]{};
    if (!GetTempFileNameW(fs::temp_directory_path().c_str(), L"pat", 0, temp))
        throw std::runtime_error("Cannot reserve temporary file");
    Scratch lock{temp}, glb{Path(temp).concat(L".glb")}, log{Path(temp).concat(L".log")};
    auto warnings = evaluate(fs::absolute(path), glb.file, log.file);
    return {readGlb(glb.file), std::move(warnings)};
#else
    auto pattern = (fs::temp_directory_path() / "patina-XXXXXX").string();
    if (!mkdtemp(pattern.data()))
        throw std::runtime_error("Cannot reserve temporary directory");
    Scratch scratch{Path(pattern)};
    auto glb = scratch.directory / "source.glb";
    auto warnings = evaluate(fs::absolute(path), glb, scratch.directory / "sculta.log");
    return {readGlb(glb), std::move(warnings)};
#endif
}
} // namespace patina
