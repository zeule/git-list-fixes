#include "filters.hxx"

#include "config.hxx"
#include "utility.hxx"

#include <git2/commit.h>
#include <git2/config.h>
#include <git2/diff.h>
#include <git2/repository.h>
#include <git2/revparse.h>
#include <git2/tree.h>

#include <algorithm>
#include <filesystem>
#include <format>
#include <ranges>
#include <regex>
#include <stdexcept>
#include <vector>

namespace {
	constexpr std::string_view revertMessage{"This reverts commit "};

	// (cherry picked from commit b178cd50e13f4dbe50fa4a8759f46eeec58585a2)
	constexpr std::string_view cherryPickedMessage{"(cherry picked from commit "};

	std::vector<std::regex> makeMatchers(const std::vector<std::string>& expressions)
	{
		std::vector<std::regex> res;
		res.reserve(expressions.size());
		for (const std::string& exp: expressions) {
			res.emplace_back(exp, std::regex::ECMAScript);
		}
		return res;
	}
} // namespace

class AuthorFilter: public CommitFilter {
public:
	AuthorFilter(std::string email)
		: email_{std::move(email)}
	{
	}

	bool operator()(const Commit& commit) const override { return email_ == commit.authorEmail(); }

	std::string email_;
};

FixesFilter::FixesFilter(const std::vector<std::string>& matchExpressions, git_repository& repo)
	: matchers_{makeMatchers(matchExpressions)}
	, repo_{repo}
{
	for (const std::tuple<const std::regex&, const std::string&> rs: std::views::zip(matchers_, matchExpressions)) {
		if (std::get<0>(rs).mark_count() < 1) {
			throw WrongMatcherRegex{
				std::format("Expected at least one capture group in fixes matching expression '{}'", std::get<1>(rs))};
		}
	}
}

bool FixesFilter::operator()(const Commit& commit) const
{
	auto end{std::cregex_iterator()};
	std::string_view message{commit.message()};
	for (const std::regex& matcher: matchers_) {
		for (auto iter = std::cregex_iterator(message.data(), message.data() + message.size(), matcher); iter != end;
		     ++iter) {
			return true;
		}
	}
	return false;
	/*
	        std::cout << "Found " << std::distance(words_begin, words_end) << " words:\n";

	        for (std::sregex_iterator i = words_begin; i != words_end; ++i) {
	            std::smatch match = *i;
	            std::string match_str = match.str();
	            std::cout << match_str << '\n';
	        }
	*/
}

std::vector<git_oid> FixesFilter::extract(const Commit& commit) const
{
	std::vector<git_oid> result;

	std::string_view message{commit.message()};

	const std::cregex_iterator end;
	for (const std::regex& matcher: matchers_) {
		for (std::cregex_iterator iter{message.data(), message.data() + message.size(), matcher}; iter != end; ++iter) {
			const std::cmatch& match = *iter;
			if (match.length(1) == 0) {
				continue;
			}
			git_object* obj;
			int error = git_revparse_single(&obj, &repo_, match[1].str().c_str());
			if (!error) {
				result.push_back(*git_object_id(obj));
				git_object_free(obj);
			}
		}
	}
	return result;
}

bool StdGitMessageExtractor::operator()(const Commit& commit) const
{
	std::string_view message{commit.message()};
	return message.find(messageStart_) != std::string_view::npos;
}

std::vector<git_oid> StdGitMessageExtractor::extract(const Commit& commit) const
{
	std::vector<git_oid> result;
	std::string_view message{commit.message()};

	// a message might reference several commits, e.g. a cherry-pick of a cherry-pick, a squashed commit, or a note
	// appended to the message
	for (auto pos = message.find(messageStart_); pos != std::string_view::npos; pos = message.find(messageStart_, pos + messageStart_.size())) {
		const std::string_view::size_type idStart = pos + messageStart_.size();
		if (message.size() < idStart + 40) {
			break;
		}
		std::string_view id = message.substr(idStart, 40);
		if (ishex(id)) {
			git_oid oid{0};
			LibgitError::check(git_oid_fromstr(&oid, id.data()));
			result.push_back(oid);
		}
	}
	return result;
}

StdGitMessageExtractor::StdGitMessageExtractor(git_repository& repo, std::string_view messageStart)
	: repo_{repo}
	, messageStart_{messageStart}
{
}

RevertFilter::RevertFilter(git_repository& repo)
	: StdGitMessageExtractor{repo, revertMessage}
{
}

CherryPickedFilter::CherryPickedFilter(git_repository& repo)
	: StdGitMessageExtractor{repo, cherryPickedMessage}
{
}

TagMatcher::TagMatcher(
	const std::vector<std::string>& matchExpressions, std::map<std::string, std::vector<std::string>> targetTags)
	: matchers_{makeMatchers(matchExpressions)}
	, targetTags_{std::move(targetTags)}
{
	for (const std::tuple<const std::regex&, const std::string&> rs: std::views::zip(matchers_, matchExpressions)) {
		if (std::get<0>(rs).mark_count() < 2) {
			throw WrongMatcherRegex{
				std::format("Expected at least two capture group in tag matching expression '{}'", std::get<1>(rs))};
		}
	}
}

bool TagMatcher::operator()(const Commit& commit) const
{
	std::string_view message{commit.message()};

	const std::cregex_iterator end;
	for (const std::regex& matcher: matchers_) {
		for (std::cregex_iterator iter{message.data(), message.data() + message.size(), matcher}; iter != end; ++iter) {
			const std::cmatch& match = *iter;
			auto targetTagsIt = targetTags_.find(match[1].str());
			if (targetTagsIt != targetTags_.end() && std::ranges::contains(targetTagsIt->second, match[2].str())) {
				return true;
			}
		}
	}
	return false;
}

bool CompoundFilter::operator()(const Commit& commit) const
{
	return std::ranges::all_of(filters_, [&commit](const auto& filter) { return (*filter)(commit); });
}

namespace {
	/**
	 * @brief Converts paths to be relative to the repository root
	 *
	 * Like for git commands, relative paths start from the current directory if it is inside of the repository.
	 */
	std::vector<std::string> toRepositoryPaths(git_repository& repo, const std::vector<std::string>& paths)
	{
		namespace fs = std::filesystem;
		auto isInside = [](const fs::path& relative) {
			return !relative.empty() && *relative.begin() != "..";
		};

		const char* workDir = git_repository_workdir(&repo); // null for bare repositories
		const fs::path root{workDir ? fs::canonical(workDir) : fs::path{}};
		fs::path current{workDir ? fs::current_path().lexically_relative(root) : fs::path{}};
		if (!isInside(current)) {
			current.clear();
		}

		std::vector<std::string> result;
		for (const std::string& path: paths) {
			const fs::path p{path};
			const fs::path relative{p.is_absolute() ? fs::weakly_canonical(p).lexically_relative(root) : (current / p).lexically_normal()};
			if (!isInside(relative)) {
				throw std::runtime_error(std::format("Path '{}' is outside of the repository", path));
			}
			std::string repositoryPath{relative.generic_string()};
			if (repositoryPath.ends_with('/')) {
				repositoryPath.pop_back();
			}
			result.push_back(std::move(repositoryPath));
		}
		return result;
	}

	template <auto free>
	struct Deleter {
		void operator()(auto* object) { free(object); }
	};

	using TreePtr = std::unique_ptr<git_tree, Deleter<&git_tree_free>>;

	TreePtr treeOf(const git_commit& commit)
	{
		git_tree* tree;
		LibgitError::check(git_commit_tree(&tree, &commit));
		return TreePtr{tree};
	}

	/**
	 * @brief Matches commits that change at least one of the given files or directories
	 */
	class PathFilter: public CommitFilter {
	public:
		PathFilter(git_repository& repo, std::vector<std::string> paths)
			: repo_{repo}
			, paths_{std::move(paths)}
		{
		}

		bool operator()(const Commit& commit) const override
		{
			const git_commit& gitCommit = commit;
			const TreePtr tree{treeOf(gitCommit)};
			const unsigned parentCount = git_commit_parentcount(&gitCommit);
			if (parentCount == 0) {
				return differ(nullptr, tree.get());
			}
			// like in `git log`, a merge has to differ from all its parents
			for (unsigned i = 0; i < parentCount; ++i) {
				git_commit* parent;
				LibgitError::check(git_commit_parent(&parent, &gitCommit, i));
				const std::unique_ptr<git_commit, Deleter<&git_commit_free>> parentGuard{parent};
				if (!differ(treeOf(*parent).get(), tree.get())) {
					return false;
				}
			}
			return true;
		}

	private:
		bool differ(git_tree* before, git_tree* after) const
		{
			std::vector<char*> paths;
			paths.reserve(paths_.size());
			for (const std::string& path: paths_) {
				paths.push_back(const_cast<char*>(path.c_str()));
			}
			git_diff_options options;
			LibgitError::check(git_diff_options_init(&options, GIT_DIFF_OPTIONS_VERSION));
			options.flags = GIT_DIFF_DISABLE_PATHSPEC_MATCH; // no wildcards
			options.pathspec = {.strings = paths.data(), .count = paths.size()};
			git_diff* diff;
			LibgitError::check(git_diff_tree_to_tree(&diff, &repo_, before, after, &options));
			const std::unique_ptr<git_diff, Deleter<&git_diff_free>> diffGuard{diff};
			return git_diff_num_deltas(diff) > 0;
		}

		git_repository& repo_;
		std::vector<std::string> paths_;
	};
} // namespace

std::unique_ptr<ReferenceExtractingFilter> fixesFilter(const Options& opts, git_repository& repo)
{
	if (opts.fixes_matchers.empty()) {
		throw std::runtime_error("Fixes matchers are not defined");
	}
	return std::make_unique<FixesFilter>(opts.fixes_matchers, repo);
}

std::string userEmail(git_repository& repo)
{
	const std::optional<std::string> email{Config{repo}.readString("user.email")};
	if (!email || email->empty()) {
		throw std::runtime_error("user.email is not configured");
	}
	return *email;
}

CompoundFilter filterForSources(const Options& opts, git_repository& repo)
{
	std::string author = opts.author;
	if (opts.my) {
		author = userEmail(repo);
	}
	CompoundFilter result;
	if (!author.empty()) {
		result.push_back(std::make_unique<AuthorFilter>(std::move(author)));
	}
	if (std::vector<std::string> paths{toRepositoryPaths(repo, opts.path)}; !paths.empty() && !std::ranges::contains(paths, ".")) {
		result.push_back(std::make_unique<PathFilter>(repo, std::move(paths)));
	}

	return result;
}
