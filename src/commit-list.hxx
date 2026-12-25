#pragma once

#include <git2/types.h>

#include <string_view>

/**
 * @brief Finds a commit by its full or abbreviated id. Throws if there is no such commit
 */
git_oid findCommit(git_repository& repo, std::string_view id);
