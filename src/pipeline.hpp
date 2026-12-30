#pragma once
#include "outputs.hpp"
#include <stdexcept>

namespace patina {
Json readDocument(const Path &path, const std::string &kind);
Json bakeFields();
Json pipelineSchema();

// A build owns one output batch. Each isolated Session stages one normal bake into it.
struct BuildTarget {
    Path base, package;
    Outputs &outputs;
    Json checks;
    void verify(const Json &report) const;
};

struct BuildFailure : std::invalid_argument {
    Json details;
    BuildFailure(const std::string &message, Json fields)
        : std::invalid_argument(message), details(std::move(fields)) {}
};
} // namespace patina
