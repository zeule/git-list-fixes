#include "git-fixes.hxx"

#include "commit.hxx"
#include "config.hxx"
#include "filters.hxx"
#include "utility.hxx"

#include <git2/commit.h>
#include <git2/merge.h>
#include <git2/object.h>
#include <git2/repository.h>
#include <git2/revparse.h>
#include <git2/revwalk.h>

#include <algorithm>
#include <cassert>
#include <iostream>
#include <memory>
#include <optional>
#include <ranges>
#include <set>

#include "tag-set.hxx"

template <typename T>
struct branch_merge_info: std::pair<std::vector<T>, std::vector<T>> {
	T merge_base;
	T second_tip;
};

using branch_merge_info_oid = branch_merge_info<git_oid>;

struct git_object_deleter {
	void operator()(git_object* object)
	{
		if (object) {
			git_object_free(object);
		}
	}
};

/**
 * @brief Finds the commit for a revision, which might also be an annotated tag
 */
git_object* gitRevparseCommit(git_repository& repo, const char* spec)
{
	git_object* object;
	LibgitError::check(git_revparse_single(&object, &repo, spec));
	std::unique_ptr<git_object, git_object_deleter> guard{object};
	git_object* result;
	LibgitError::check(git_object_peel(&result, object, GIT_OBJECT_COMMIT));
	return result;
}

/**
 * @brief Finds a commit such that neither it nor its ancestors can be cherry-picked copies of the given commits
 *
 * A copy is never an ancestor of its original. Thus it is enough to find a common ancestor of the oldest commits.
 *
 * @param commits Commits of the source branch that are missing in the target
 * @return Nothing if there is no such commit
 */
static std::optional<git_oid> findCopiesBoundary(git_repository& repo, const std::vector<git_oid>& commits)
{
	const std::set<git_oid> missing{commits.begin(), commits.end()};
	std::set<git_oid> forkPoints;
	for (const git_oid& id: commits) {
		const Commit c{repo, id};
		const std::vector<git_oid> parents{c.parents()};
		if (std::ranges::any_of(parents, [&missing](const git_oid& parent) { return missing.contains(parent); })) {
			continue;
		}
		if (parents.empty()) {
			return std::nullopt;
		}
		forkPoints.insert(parents.begin(), parents.end());
	}
	if (forkPoints.empty()) {
		return std::nullopt;
	}

	const std::vector<git_oid> ids{forkPoints.begin(), forkPoints.end()};
	if (ids.size() == 1) {
		return ids.front();
	}
	git_oid result;
	const int error = git_merge_base_octopus(&result, &repo, ids.size(), ids.data());
	if (error == GIT_ENOTFOUND) {
		return std::nullopt;
	}
	LibgitError::check(error);
	return result;
}

static branch_merge_info_oid load_commits(git_repository& repo, const std::string& first, const std::string& second, bool mergeBack)
{
	std::unique_ptr<git_object, git_object_deleter> firstObject{gitRevparseCommit(repo, first.c_str())};
	std::unique_ptr<git_object, git_object_deleter> secondObject{gitRevparseCommit(repo, second.c_str())};

	branch_merge_info_oid result;
	result.second_tip = *git_object_id(secondObject.get());
	int r =
		git_merge_base(&result.merge_base, &repo, git_object_id(firstObject.get()), git_object_id(secondObject.get()));
	if (r) {
		throw std::runtime_error("Could not find merge base");
	}

	git_revwalk* walk;
	LibgitError::check(git_revwalk_new(&walk, &repo));

	// children always come before their parents
	LibgitError::check(git_revwalk_sorting(walk, GIT_SORT_TOPOLOGICAL | GIT_SORT_TIME));
	LibgitError::check(git_revwalk_push(walk, git_object_id(firstObject.get())));
	// there might be several merge bases, hiding only one of them is not enough
	LibgitError::check(git_revwalk_hide(walk, git_object_id(secondObject.get())));

	git_oid oid;
	while (!git_revwalk_next(&oid, walk)) {
		result.first.push_back(oid);
	}

	if (result.first.empty()) {
		// nothing to suggest, no need to load the target
		git_revwalk_free(walk);
		return result;
	}

	LibgitError::check(git_revwalk_reset(walk));
	LibgitError::check(git_revwalk_sorting(walk, GIT_SORT_TOPOLOGICAL | GIT_SORT_TIME));
	LibgitError::check(git_revwalk_push(walk, git_object_id(secondObject.get())));
	// When the target was merged back into the source, copies of the source commits might be older than the merge base
	const std::optional<git_oid> boundary{mergeBack ? findCopiesBoundary(repo, result.first) : result.merge_base};
	if (boundary) {
		LibgitError::check(git_revwalk_hide(walk, &*boundary));
	}
	while (!git_revwalk_next(&oid, walk)) {
		result.second.push_back(oid);
	}

	git_revwalk_free(walk);
	return result;
}

std::vector<Reference> toReferencesArray(const std::vector<git_oid>& ids, Reference::Kind kind)
{
	std::vector<Reference> result;
	result.reserve(ids.size());
	std::ranges::transform(
		ids, std::back_inserter(result), [kind](const git_oid& id) { return Reference{.id = id, .kind = kind}; });
	return result;
}

bool containsAll(const std::vector<git_oid>& ids, const std::vector<git_oid>& references)
{
	return std::ranges::all_of(references, [&ids](const git_oid& ref) { return std::ranges::contains(ids, ref); });
}

bool containsAny(const std::vector<git_oid>& ids, const std::vector<git_oid>& references)
{
	return std::ranges::any_of(references, [&ids](const git_oid& ref) { return std::ranges::contains(ids, ref); });
}

void collectReferences(
	std::vector<git_oid>& destination, git_repository& repo, const std::vector<git_oid>& commits,
	const ReferenceExtractingFilter& filter)
{
	auto inserter{std::back_inserter(destination)};
	for (const git_oid& id: commits) {
		Commit c{repo, id};
		std::ranges::copy(filter.extract(c), inserter);
	}
}

std::vector<git_oid> removeReferencedCommits(
	git_repository& repo, const std::vector<git_oid>& commits, const ReferenceExtractingFilter& filter)
{
	std::vector<git_oid> referenses;
	auto inserter{std::back_inserter(referenses)};
	for (const git_oid& id: commits) {
		Commit c{repo, id};
		std::ranges::copy(filter.extract(c), inserter);
	}
	std::vector<git_oid> result;
	std::ranges::remove_copy_if(commits, std::back_inserter(result), [&referenses](const git_oid& id) {
		return std::ranges::contains(referenses, id);
	});
	return result;
}

namespace {
	struct TargetState {
		std::set<git_oid> reverted; ///< commits whose changes were reverted in the target
		std::set<git_oid> picked; ///< commits cherry-picked into the target and not reverted there later
	};

	/**
	 * @param commits Commits of the target branch, newest first
	 */
	TargetState analyzeTarget(
		git_repository& repo, const std::vector<git_oid>& commits, const ReferenceExtractingFilter& revertFilter,
		const ReferenceExtractingFilter& cherryPickedFilter)
	{
		TargetState state;
		auto isReverted = [&state](const git_oid& id) {
			return state.reverted.contains(id);
		};

		for (const git_oid& id: commits) {
			Commit c{repo, id};
			const std::vector<git_oid> origins{cherryPickedFilter.extract(c)};
			// a cherry-picked revert refers to the original commit rather than to its copy in the target
			if (isReverted(id) || (!origins.empty() && std::ranges::all_of(origins, isReverted))) {
				continue;
			}
			std::ranges::remove_copy_if(origins, std::inserter(state.picked, state.picked.end()), isReverted);
			state.reverted.insert_range(revertFilter.extract(c));
		}
		return state;
	}

	/**
	 * @brief Answers whether a commit, or its cherry-picked copy, is in the history of the target branch
	 *
	 * The history is loaded only as far as needed to find the requested commits.
	 */
	class TargetHistory {
	public:
		TargetHistory(git_repository& repo, const git_oid& tip, const ReferenceExtractingFilter& cherryPickedFilter)
			: repo_{repo}
			, cherryPickedFilter_{cherryPickedFilter}
		{
			git_revwalk* walk;
			LibgitError::check(git_revwalk_new(&walk, &repo));
			walk_.reset(walk);
			LibgitError::check(git_revwalk_push(walk, &tip));
		}

		bool contains(const git_oid& id)
		{
			if (commits_.contains(id)) {
				return true;
			}
			while (walk_) {
				git_oid next;
				const int error = git_revwalk_next(&next, walk_.get());
				if (error == GIT_ITEROVER) {
					walk_.reset();
					loadPicked();
					break;
				}
				LibgitError::check(error);
				commits_.insert(next);
				if (next == id) {
					return true;
				}
			}
			return picked_.contains(id);
		}

	private:
		void loadPicked()
		{
			for (const git_oid& id: commits_) {
				picked_.insert_range(cherryPickedFilter_.extract(Commit{repo_, id}));
			}
		}

		struct RevwalkDeleter {
			void operator()(git_revwalk* walk) { git_revwalk_free(walk); }
		};

		git_repository& repo_;
		const ReferenceExtractingFilter& cherryPickedFilter_;
		std::unique_ptr<git_revwalk, RevwalkDeleter> walk_; ///< null when the whole history is loaded
		std::set<git_oid> commits_;
		std::set<git_oid> picked_;
	};

	/**
	 * @brief Finds reverts in the source branch that cancel out with the commits they revert
	 *
	 * @param commits Commits of the source branch, newest first
	 * @param skipped Commits that are not going to be picked, and thus can't cancel out
	 */
	std::set<git_oid> findCancelledCommits(
		git_repository& repo, const std::vector<git_oid>& commits, const std::set<git_oid>& skipped, const ReferenceExtractingFilter& revertFilter)
	{
		std::set<git_oid> pending{commits.begin(), commits.end()};
		for (const git_oid& id: skipped) {
			pending.erase(id);
		}

		std::set<git_oid> cancelled;
		for (const git_oid& id: commits) {
			// a revert that was itself reverted has no effect
			if (!pending.contains(id) || cancelled.contains(id)) {
				continue;
			}
			const std::vector<git_oid> reverts{revertFilter.extract(Commit{repo, id})};
			if (!reverts.empty() && std::ranges::all_of(reverts, [&pending](const git_oid& revertee) { return pending.contains(revertee); })) {
				cancelled.insert(id);
				cancelled.insert_range(reverts);
			}
		}
		return cancelled;
	}
} // namespace

void loadOptions(Options& options, git_repository& repo)
{
	Config config{repo};

	if (std::vector<std::string> fixes = config.readMultiString("list-fixes.fixesMatcher"); !fixes.empty()) {
		options.fixes_matchers = std::move(fixes);
	}

	if (std::vector<std::string> tags = config.readMultiString("list-fixes.tagMatcher"); !tags.empty()) {
		options.tagMatchers = std::move(tags);
	}

	options.mergeBack = config.readBool("list-fixes.mergeBack").value_or(options.mergeBack);
}

std::vector<Commit> fixes(const Options& opts, git_repository& repo, const std::vector<git_oid>& blacklist, const std::vector<git_oid>& ignored)
{
	branch_merge_info_oid commits{load_commits(repo, opts.source, opts.revision, opts.mergeBack)};

	RevertFilter revertFilter{repo};
	// for the source branch we need only fixup commits, maybe filtered by other rules
	// CompoundFilter sourceFilters{filterForSources(opts, repo)};

	FixesFilter fixesFilter{opts.fixes_matchers, repo};
	std::map<std::string, std::vector<std::string>> tagSet =
		opts.tagSet.empty() ? std::map<std::string, std::vector<std::string>>{} : load_tag_set(opts.tagSet);
	TagMatcher tagsMatcher{tagSet.empty() ? std::vector<std::string>{} : opts.tagMatchers, std::move(tagSet)};

	const CherryPickedFilter cherryPickedFilter{repo};
	const TargetState target{analyzeTarget(repo, commits.second, revertFilter, cherryPickedFilter)};

	TargetHistory targetHistory{repo, commits.second_tip, cherryPickedFilter};

	// Some of the fixes might be already cherry-picked. Those that were reverted in the target afterwards are not
	// suggested again.
	std::vector<git_oid> cherryPickedToTarget;
	collectReferences(cherryPickedToTarget, repo, commits.second, cherryPickedFilter);

	std::set<git_oid> skipped{blacklist.begin(), blacklist.end()};
	skipped.insert_range(cherryPickedToTarget);
	skipped.insert_range(ignored);
	const std::set<git_oid> cancelled{findCancelledCommits(repo, commits.first, skipped, revertFilter)};

	std::set<git_oid> suggested; ///< without taking output filters into account
	std::vector<Commit> commitsToCherryPick;

	auto existsInTarget = [&](const git_oid& id) {
		if (target.picked.contains(id) || std::ranges::contains(ignored, id)) {
			return true;
		}

		if (target.reverted.contains(id)) {
			return false;
		}

		if (suggested.contains(id)) {
			return true;
		}

		if (std::ranges::contains(commits.first, id)) {
			return false;
		}

		return targetHistory.contains(id);
	};

	const std::string myEmail{opts.me ? userEmail(repo) : std::string{}};
	auto isMyCommit = [&](const git_oid& id) {
		git_commit* commit;
		// a revert might refer to a commit that is not in the repository
		const int error = git_commit_lookup(&commit, &repo, &id);
		if (error == GIT_ENOTFOUND) {
			return false;
		}
		LibgitError::check(error);
		const bool result = myEmail == git_commit_author(commit)->email;
		git_commit_free(commit);
		return result;
	};

	CompoundFilter outputFilter{filterForSources(opts, repo)};

	for (const git_oid& id: std::ranges::reverse_view{commits.first}) {
		if (skipped.contains(id) || cancelled.contains(id)) {
			continue;
		}
		Commit c{repo, id};
		// std::clog << "Analyzing " << c.logFormat() << std::endl;
		std::vector<Reference> references{toReferencesArray(fixesFilter.extract(c), Reference::Kind::Fixes)};
		std::ranges::copy(toReferencesArray(revertFilter.extract(c), Reference::Kind::Revert), std::back_inserter(references));

		if (!tagsMatcher(c) && std::ranges::none_of(references, [&](const Reference& ref) { return existsInTarget(ref.id); })) {
			continue;
		}
		suggested.insert(id);

		if (opts.me && std::ranges::none_of(references, [&](const Reference& ref) { return isMyCommit(ref.id) && existsInTarget(ref.id); })) {
			continue;
		}
		if (outputFilter(c)) {
			commitsToCherryPick.push_back(std::move(c));
		}
	}

	return commitsToCherryPick;
}
