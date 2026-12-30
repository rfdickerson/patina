#include "outputs.hpp"

#include <cerrno>
#include <fcntl.h>
#include <map>
#include <system_error>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace patina {
namespace {
namespace fs = std::filesystem;

[[noreturn]] void failure(const char *operation) {
    throw std::system_error(errno, std::generic_category(), operation);
}

struct Descriptor {
    int value = -1;
    explicit Descriptor(int fd) : value(fd) {}
    Descriptor(Descriptor &&other) noexcept : value(std::exchange(other.value, -1)) {}
    ~Descriptor() {
        if (value >= 0)
            close(value);
    }
};

void removeOwned(int parent, const Path &name, int fd, int flags) noexcept {
    struct stat owned{}, current{};
    if (fstat(fd, &owned) == 0 && fstatat(parent, name.c_str(), &current, AT_SYMLINK_NOFOLLOW) == 0 &&
        owned.st_dev == current.st_dev && owned.st_ino == current.st_ino)
        unlinkat(parent, name.c_str(), flags);
}

struct Staging {
    struct Directory {
        int parent;
        Path name;
        int fd;
    };
    struct File {
        int parent;
        Path target;
        Descriptor fd;
        bool published = false;
    };

    std::map<Path, Descriptor> directories;
    std::vector<Directory> created;
    std::vector<File> files;
    bool committed = false;

    ~Staging() {
        if (committed)
            return;
        for (const auto &file : files)
            if (file.published)
                removeOwned(file.parent, file.target, file.fd.value, 0);
        for (auto it = created.rbegin(); it != created.rend(); ++it)
            removeOwned(it->parent, it->name, it->fd, AT_REMOVEDIR);
    }

    int directory(const Path &path) {
        if (auto found = directories.find(path); found != directories.end())
            return found->second.value;
        constexpr int flags = O_PATH | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW;
        if (path == path.root_path()) {
            Descriptor fd(open(path.c_str(), flags));
            if (fd.value < 0)
                failure("Cannot open output root");
            return directories.emplace(path, std::move(fd)).first->second.value;
        }

        int parent = directory(path.parent_path());
        auto name = path.filename();
        bool made = false;
        int fd = openat(parent, name.c_str(), flags);
        if (fd < 0 && errno == ENOENT) {
            if (mkdirat(parent, name.c_str(), 0777) == 0)
                made = true;
            else if (errno != EEXIST)
                failure("Cannot create output directory");
            fd = openat(parent, name.c_str(), flags);
        }
        if (fd < 0)
            failure("Cannot open output directory");
        Descriptor handle(fd);
        try {
            if (made)
                created.push_back({parent, name, fd});
            return directories.emplace(path, std::move(handle)).first->second.value;
        } catch (...) {
            if (made) {
                removeOwned(parent, name, fd, AT_REMOVEDIR);
                if (!created.empty() && created.back().fd == fd)
                    created.pop_back();
            }
            throw;
        }
    }

    void stage(const Path &path, const Bytes &bytes) {
        auto target = path.filename();
        int parent = directory(path.parent_path());
        // Keep the staged inode unnamed until it is ready to publish.
        Descriptor fd(openat(parent, ".", O_WRONLY | O_TMPFILE | O_CLOEXEC, 0666));
        if (fd.value < 0)
            failure("Cannot stage output");
        for (size_t i = 0; i < bytes.size();) {
            auto count = write(fd.value, bytes.data() + i, std::min<size_t>(bytes.size() - i, 1 << 20));
            if (count < 0 && errno == EINTR)
                continue;
            if (count < 0)
                failure("Cannot write output");
            if (count == 0)
                throw std::runtime_error("Short output write");
            i += static_cast<size_t>(count);
        }
        if (fsync(fd.value) < 0)
            failure("Cannot flush output");
        files.emplace_back(parent, std::move(target), std::move(fd));
    }

    void publish() {
        for (auto &file : files) {
            auto staged = "/proc/self/fd/" + std::to_string(file.fd.value);
            if (linkat(AT_FDCWD, staged.c_str(), file.parent, file.target.c_str(), AT_SYMLINK_FOLLOW) <
                0)
                failure("Cannot publish output without overwriting");
            file.published = true;
        }
        committed = true;
    }
};

bool conflicts(std::u8string_view first, std::u8string_view second) {
    if (first.size() > second.size())
        std::swap(first, second);
    return second.starts_with(first) &&
           (first.size() == second.size() || second[first.size()] == u8'/');
}
} // namespace

void Outputs::add(const Path &absolute, Bytes data) {
    auto p = absolute.lexically_normal();
    auto ext = asciiLower(p.extension().u8string());
    if (!p.is_absolute() || p.native().find('\0') != std::string::npos ||
        (ext != u8".png" && ext != u8".json" && ext != u8".glb" && ext != u8".dds" &&
         p.filename() != "patina_import.gd"))
        throw std::invalid_argument("Expected an absolute .png, .json, .dds or .glb output path");

    // Keep output batches portable to case-insensitive filesystems.
    auto key = asciiLower(p.generic_u8string());
    for (const auto &entry : files)
        if (conflicts(key, asciiLower(entry.path.generic_u8string())))
            throw std::invalid_argument("Duplicate output or output used as a parent directory");
    files.push_back({std::move(p), std::move(data)});
}

void Outputs::addJson(const Path &absolute, const Json &doc) {
    auto text = doc.dump(2) + "\n";
    add(absolute, Bytes(text.begin(), text.end()));
}

void Outputs::commit() {
    for (const auto &file : files)
        if (fs::exists(fs::symlink_status(file.path)))
            throw std::invalid_argument("Output exists. Choose a new path");
    Staging batch;
    batch.files.reserve(files.size());
    for (const auto &file : files)
        batch.stage(file.path, file.data);
    batch.publish();
    files.clear();
}
} // namespace patina
