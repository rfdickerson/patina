#pragma once
#include "finish.hpp"

namespace patina {
Json resources();
Json readResource(const std::string &uri, const Session &session);
Json prompts();
Json prompt(const Json &params);
} // namespace patina
