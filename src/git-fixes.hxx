#pragma once

#include "commit.hxx"

#include <git2/types.h>

#include <filesystem>
#include <string>
#include <vector>

struct Options {
	std::filesystem::path repo_path{"."};
	std::string revision{"HEAD"};
	std::string source{"master"};
	std::string author;
	std::filesystem::path ignore_file;
	std::filesystem::path bl_file;
	std::vector<std::string> blacklist;
	bool me{false};
	bool my{false};
	bool group{true};
	bool reverse{false};
	bool no_blacklist{false};
	bool output_script{false};
	bool mergeBack{true}; ///< the target might have been merged back into the source
	std::string log_format;
	std::vector<std::string> path;
	std::vector<std::string> fixes_matchers{{R"(Fixes:\s([A-Fa-f0-9]+)\s\(".+"\))"}};
	std::vector<std::string> tagMatchers;
	std::filesystem::path tagSet;
};

void loadOptions(Options& options, git_repository& repo);

/**
 * @param blacklist Commits that must not be suggested
 * @param ignored Commits that must not be suggested, because their changes are already in the target
 */
std::vector<Commit> fixes(const Options& opts, git_repository& repo, const std::vector<git_oid>& blacklist, const std::vector<git_oid>& ignored);
