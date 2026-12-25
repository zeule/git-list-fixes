#pragma once

#include <git2/types.h>

#include <filesystem>
#include <string_view>
#include <vector>

/**
 * @brief Finds a commit by its full or abbreviated id. Throws if there is no such commit
 */
git_oid findCommit(git_repository& repo, std::string_view id);

/**
 * @brief Reads a file with a commit id on each line
 *
 * Empty lines and everything after '#' are ignored. Throws if a commit does not exist.
 */
std::vector<git_oid> loadCommitList(const std::filesystem::path& filePath, git_repository& repo);
