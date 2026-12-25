#include "commit-list.hxx"

#include "utility.hxx"

#include <git2/commit.h>
#include <git2/oid.h>

#include <format>
#include <fstream>
#include <stdexcept>
#include <string>

git_oid findCommit(git_repository& repo, std::string_view id)
{
	if (id.size() < GIT_OID_MINPREFIXLEN || id.size() > GIT_OID_SHA1_HEXSIZE || !ishex(id)) {
		throw std::runtime_error(std::format("Invalid commit id '{}'", id));
	}

	git_oid prefix;
	LibgitError::check(git_oid_fromstrn(&prefix, id.data(), id.size()));
	git_commit* commit;
	const int error = git_commit_lookup_prefix(&commit, &repo, &prefix, id.size());
	if (error == GIT_ENOTFOUND) {
		throw std::runtime_error(std::format("Commit '{}' not found", id));
	}
	if (error == GIT_EAMBIGUOUS) {
		throw std::runtime_error(std::format("Commit id '{}' is ambiguous", id));
	}
	LibgitError::check(error);
	const git_oid result = *git_commit_id(commit);
	git_commit_free(commit);
	return result;
}

std::vector<git_oid> loadCommitList(const std::filesystem::path& filePath, git_repository& repo)
{
	std::ifstream file{filePath};
	if (!file) {
		throw std::runtime_error(std::format("Could not read '{}'", filePath.string()));
	}

	std::vector<git_oid> result;
	std::size_t lineNumber{};
	for (std::string line; std::getline(file, line);) {
		++lineNumber;
		const std::string_view id{trimWhitespace(std::string_view{line}.substr(0, line.find('#')))};
		if (id.empty()) {
			continue;
		}
		try {
			result.push_back(findCommit(repo, id));
		} catch (const std::runtime_error& ex) {
			throw std::runtime_error(std::format("{}:{}: {}", filePath.string(), lineNumber, ex.what()));
		}
	}
	return result;
}
