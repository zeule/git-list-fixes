#include "commit-list.hxx"

#include "utility.hxx"

#include <git2/commit.h>
#include <git2/oid.h>

#include <format>
#include <stdexcept>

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
