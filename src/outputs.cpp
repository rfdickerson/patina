#include "outputs.hpp"

#include <atomic>
#include <cstring>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <windows.h>

namespace patina {
namespace {
[[noreturn]] void failure(const char *operation, DWORD error = GetLastError()) {
    throw std::system_error(int(error), std::system_category(), operation);
}

bool same(std::wstring_view a, std::wstring_view b) {
    return a.size() == b.size() &&
           CompareStringOrdinal(a.data(), int(a.size()), b.data(), int(b.size()), TRUE) == CSTR_EQUAL;
}

bool conflicts(std::wstring_view a, std::wstring_view b) {
    if (a.size() > b.size())
        std::swap(a, b);
    return (a.size() == b.size() || b[a.size()] == L'\\') && same(a, b.substr(0, a.size()));
}

DWORD attributes(const Path &p) {
    DWORD value = GetFileAttributesW(p.c_str());
    if (value == INVALID_FILE_ATTRIBUTES) {
        DWORD error = GetLastError();
        if (error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND)
            failure("Cannot inspect output path", error);
    }
    return value;
}

// Keep exclusive handles even after each rename. A failure while publishing the
// next file can then remove precisely our file, without reopening a path by name.
struct Staging {
    // Paths live in commit's preflight list, which outlives this guard.
    std::vector<std::pair<const Path *, HANDLE>> directories;
    std::vector<HANDLE> files;
    bool published = false;

    static constexpr DWORD share = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
    static constexpr DWORD folderFlags = FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT;

    ~Staging() {
        FILE_DISPOSITION_INFO remove{TRUE};
        for (HANDLE h : files) {
            if (!published)
                SetFileInformationByHandle(h, FileDispositionInfo, &remove, sizeof(remove));
            CloseHandle(h);
        }
        for (auto dir = directories.rbegin(); dir != directories.rend(); ++dir) {
            if (!published) {
                // Holding DELETE access on a parent interferes with child renames.
                // Reopen only during rollback. Verify identity against the pinned handle.
                HANDLE h = CreateFileW(dir->first->c_str(), DELETE | FILE_READ_ATTRIBUTES, share,
                                       nullptr, OPEN_EXISTING, folderFlags, nullptr);
                if (h != INVALID_HANDLE_VALUE) {
                    BY_HANDLE_FILE_INFORMATION original{}, found{};
                    if (GetFileInformationByHandle(dir->second, &original) &&
                        GetFileInformationByHandle(h, &found) &&
                        original.dwVolumeSerialNumber == found.dwVolumeSerialNumber &&
                        original.nFileIndexHigh == found.nFileIndexHigh &&
                        original.nFileIndexLow == found.nFileIndexLow &&
                        (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
                        SetFileInformationByHandle(h, FileDispositionInfo, &remove, sizeof(remove));
                    CloseHandle(h);
                }
            }
            CloseHandle(dir->second);
        }
    }

    void directory(const Path &p) {
        if (!CreateDirectoryW(p.c_str(), nullptr)) {
            DWORD error = GetLastError();
            if (error == ERROR_ALREADY_EXISTS && std::filesystem::is_directory(p))
                return;
            failure("Cannot create output directory", error);
        }
        HANDLE h = CreateFileW(p.c_str(), FILE_READ_ATTRIBUTES, share, nullptr, OPEN_EXISTING,
                               folderFlags, nullptr);
        if (h == INVALID_HANDLE_VALUE) {
            DWORD error = GetLastError();
            RemoveDirectoryW(p.c_str()); // Just created above. Only succeeds if empty.
            failure("Cannot open new output directory", error);
        }
        directories.emplace_back(&p, h);
    }

    void stage(const Path &parent, const Bytes &data) {
        static std::atomic<uint64_t> serial{0};
        for (int attempt = 0; attempt < 64; ++attempt) {
            Path tmp = parent / (L".patina-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                                 std::to_wstring(++serial) + L".tmp");
            HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW,
                                   FILE_ATTRIBUTE_NORMAL, nullptr);
            if (h == INVALID_HANDLE_VALUE) {
                DWORD error = GetLastError();
                if (error == ERROR_FILE_EXISTS || error == ERROR_ALREADY_EXISTS)
                    continue;
                failure("Cannot stage output", error);
            }
            files.push_back(h);
            for (size_t i = 0; i < data.size();) {
                DWORD written = 0, n = DWORD(std::min<size_t>(data.size() - i, 1 << 20));
                if (!WriteFile(h, data.data() + i, n, &written, nullptr))
                    failure("Cannot write output");
                if (!written)
                    throw std::runtime_error("Short output write");
                i += written;
            }
            if (!FlushFileBuffers(h))
                failure("Cannot flush output");
            return;
        }
        throw std::runtime_error("Cannot reserve a fresh staging file");
    }
};

void publish(HANDLE handle, const Path &target) {
    size_t bytes = target.native().size() * sizeof(wchar_t);
    Bytes storage(sizeof(FILE_RENAME_INFO) + bytes);
    auto info = reinterpret_cast<FILE_RENAME_INFO *>(storage.data());
    info->ReplaceIfExists = FALSE;
    info->RootDirectory = nullptr;
    info->FileNameLength = DWORD(bytes);
    std::memcpy(info->FileName, target.c_str(), bytes);
    // Rename within the same directory. A name created after preflight still wins.
    if (!SetFileInformationByHandle(handle, FileRenameInfo, info, DWORD(storage.size())))
        failure("Cannot publish output without overwriting");
}
} // namespace

void Outputs::add(const Path &absolute, Bytes data) {
    auto p = absolute.lexically_normal().make_preferred();
    auto ext = p.extension().native();
    if (!p.is_absolute() || p.native().size() >= 32768 ||
        !(same(ext, L".png") || same(ext, L".json") || same(ext, L".glb") || same(ext, L".dds") ||
          p.filename() == L"patina_import.gd"))
        throw std::invalid_argument("Expected an absolute .png, .json, .dds or .glb output path");
    for (const auto &part : p.relative_path()) {
        const auto &s = part.native();
        if (s.empty() || s.back() == L'.' || s.back() == L' ' ||
            s.find_first_of(L":*?\"<>|") != s.npos || s.find(L'\0') != s.npos)
            throw std::invalid_argument("Invalid Windows output path");
    }
    for (const auto &entry : files)
        if (conflicts(p.native(), entry.path.native()))
            throw std::invalid_argument("Duplicate output or output used as a parent directory");
    files.push_back({std::move(p), std::move(data)});
}

void Outputs::addJson(const Path &absolute, const Json &doc) {
    auto text = doc.dump(2) + "\n";
    add(absolute, Bytes(text.begin(), text.end()));
}

void Outputs::commit() {
    std::vector<Path> missing;
    for (const auto &file : files) {
        if (attributes(file.path) != INVALID_FILE_ATTRIBUTES)
            throw std::invalid_argument("Output exists. Choose a new path");
        for (auto p = file.path.parent_path();; p = p.parent_path()) {
            DWORD flags = attributes(p);
            if (flags != INVALID_FILE_ATTRIBUTES) {
                if (!(flags & FILE_ATTRIBUTE_DIRECTORY))
                    throw std::invalid_argument("Output parent is not a directory");
                break;
            }
            if (p == p.root_path())
                throw std::invalid_argument("Output drive does not exist");
            missing.push_back(p);
        }
    }

    Staging batch;
    // Reserve before creating anything so recording ownership cannot throw.
    batch.directories.reserve(missing.size());
    batch.files.reserve(files.size());
    for (auto i = missing.rbegin(); i != missing.rend(); ++i)
        batch.directory(*i);
    for (const auto &entry : files)
        batch.stage(entry.path.parent_path(), entry.data);
    for (size_t i = 0; i < files.size(); ++i)
        publish(batch.files[i], files[i].path);
    batch.published = true;
    files.clear();
}
} // namespace patina
