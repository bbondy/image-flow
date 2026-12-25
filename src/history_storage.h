#pragma once
#include <filesystem>
#include <nlohmann/json_fwd.hpp>

void storeRevision(const std::filesystem::path &dir, const std::filesystem::path &parent,
                   nlohmann::json &log);
std::filesystem::path restoreRevision(const std::filesystem::path &dir, const nlohmann::json &log,
                                      int revision);
