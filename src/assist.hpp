#pragma once
#include "finish.hpp"

namespace patina {
const Json &helpTopics();
Json topicHelp(const std::string &topic);
std::string suggest(const Model &model, const Json &selector);
Json features(const Model &model, const Json &selector, const Recipe &recipe, size_t offset,
              size_t limit);
} // namespace patina
