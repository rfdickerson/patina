#pragma once

#include "patina.hpp"

namespace patina {
// Collect a single request's files. No filesystem changes occur before commit().
// Publication follows insertion order, so a completion manifest can go last.
class Outputs {
    struct File {
        Path path;
        Bytes data;
    };
    std::vector<File> files;

  public:
    void add(const Path &absolute, Bytes data);
    void addJson(const Path &absolute, const Json &doc);
    void commit();
};
} // namespace patina
