#include "utility.hxx"

#include <CLI/App.hpp>
#include <CLI/Config.hpp>
#include <CLI/Formatter.hpp>
#include <CLI/Validators.hpp>
#include <git2/global.h>
#include <git2/repository.h>

#include <algorithm>
#include <iostream>
#include <map>

#include "commit-list.hxx"
#include "git-fixes.hxx"
#include "git-list-fixes-config.hxx"

struct libgit2 {
	libgit2() { git_libgit2_init(); }

	~libgit2() { git_libgit2_shutdown(); }
};

struct git_repo_deleter {
	void operator()(git_repository* repo)
	{
		if (repo) {
			git_repository_free(repo);
		}
	}
};

git_repository* repository_open(const std::filesystem::path& repo)
{
	git_repository* result;
	LibgitError::check(git_repository_open_ext(&result, repo.generic_string().c_str(), 0, nullptr));
	return result;
}

int main(int argc, char** argv)
{
	Options opts;
	libgit2 libgit;
	std::unique_ptr<git_repository, git_repo_deleter> repo;

	CLI::App app;
	CLI::Option_group* output_options = app.add_option_group("output", "Output controls");

	app.add_option("revspec", opts.revision, "Target revspec")->capture_default_str();
	app.add_option("path", opts.path, "Show only fixes that change these files or directories");

	app.add_option("--repo,-r", opts.repo_path, "Path to git repo")->capture_default_str()->check(CLI::ExistingPath);
	app.add_option("--source", opts.source, "Source revspec")->capture_default_str();
	CLI::Option* mergeBack = app.add_flag(
		"--merge-back,!--no-merge-back", opts.mergeBack,
		"Also search for picked fixes in the history shared by both branches. Disable to save time if the target is "
		"never merged back into the source");
	CLI::Option* reverse = app.add_flag("--reverse", opts.reverse, "List the newest fixes first");
	CLI::Option* fixesMatchers =
		app.add_option("--fixes-matchers", opts.fixes_matchers, "Regular expressions to extract fixup commits. The first capture group must capture commit-id")
			->capture_default_str();
	CLI::Option* tagMatchers = app.add_option(
									  "--tag-matchers", opts.tagMatchers,
									  "Regular expressions to find tags in commits. The first capture group must capture the tag, "
									  "the second one its value")
	                               ->capture_default_str();
	app.add_option("--tag-set-file", opts.tagSet, "Path to a file that defines tag set to use");
	// app.add_option("--file,-f", opts.fixes_file, "Read commit-list from file")->check(CLI::ExistingFile);
	CLI::Option* output_grouping = output_options->add_flag("--grouping,!--no-grouping", opts.group, "Group fixes by committer")->capture_default_str();
#ifdef Git_FOUND
	CLI::Option* output_format = output_options->add_option("--format", opts.log_format, "`git log` format")->capture_default_str();
#endif
	CLI::Option* output_script =
		output_options->add_flag("--script", opts.output_script, "Print out a sequence of `git cherry-pick` commands")->capture_default_str();

	app.add_option(
		   "--ignore-file", opts.ignore_file,
		   "Read fixes that are already in the target from file. They are not suggested, but fixes for them are. "
		   "The format is the same as for --blacklist")
		->check(CLI::ExistingFile);

	// app.add_option("--data-base,-d", opts.db, "Select specific data-base (set file with fixes.<db>.file)");
	app.add_option("-b,--blacklist", opts.bl_file, "Read blacklist from file: a commit id on each line, comments start with '#'")->check(CLI::ExistingFile);
	app.add_flag("--no-blacklist", opts.no_blacklist, "Also show blacklisted commits");
	app.add_option("--Blacklist,-B", opts.blacklist, "Add commit to blacklist. Can be used several times")->allow_extra_args(false);

	CLI::Option* optCommitter = app.add_option("--author", opts.author, "Show only fixes by given author email");
	app.add_flag("--me", opts.me, "Show only fixes for commits I authored");
	CLI::Option* optMy = app.add_flag("--my", opts.my, "Show only fixes I authored");

	optCommitter->excludes(optMy);

	output_script->excludes(output_grouping);
	// commits have to be picked starting from the oldest one
	output_script->excludes(reverse);
#ifdef Git_FOUND
	output_script->excludes(output_format);
#endif

	CLI11_PARSE(app, argc, argv);
	try {
		repo.reset(repository_open(opts.repo_path));
		// the command line takes precedence over the configuration
		Options configured{opts};
		loadOptions(configured, *repo);
		if (fixesMatchers->empty()) {
			opts.fixes_matchers = std::move(configured.fixes_matchers);
		}
		if (tagMatchers->empty()) {
			opts.tagMatchers = std::move(configured.tagMatchers);
		}
		if (mergeBack->empty()) {
			opts.mergeBack = configured.mergeBack;
		}
		std::vector<git_oid> blacklist;
		if (!opts.no_blacklist) {
			if (!opts.bl_file.empty()) {
				blacklist = loadCommitList(opts.bl_file, *repo);
			}
			for (const std::string& id: opts.blacklist) {
				blacklist.push_back(findCommit(*repo, id));
			}
		}

		std::vector<git_oid> ignored;
		if (!opts.ignore_file.empty()) {
			ignored = loadCommitList(opts.ignore_file, *repo);
		}

		std::vector<Commit> fixupCommits{fixes(opts, *repo, blacklist, ignored)};

		if (opts.reverse) {
			std::ranges::reverse(fixupCommits);
		}

		auto printGroup = [&opts](const std::vector<Commit>& commits) {
			for (const Commit& c: commits) {
				std::cout << c.logFormat(opts.log_format);
			}
		};

		auto printGroupWithIndent = [&opts](const std::vector<Commit>& commits, unsigned indent = 0) {
			std::string indentedNewLine = "\n";
			for (unsigned i = 0; i < indent; ++i) {
				indentedNewLine += '\t';
			}
			for (const Commit& commit: commits) {
				std::string cLog = commit.logFormat(opts.log_format);
				if (cLog.empty()) {
					continue;
				}
				for (unsigned i = 0; i < indent; ++i) {
					std::cout << '\t';
				}
				for (std::size_t i = 0; i < cLog.size() - 1; ++i) {
					char c = cLog[i];
					if (c == '\n') {
						std::cout << indentedNewLine;
					} else {
						std::cout << c;
					}
				}
				std::cout << cLog.back();
			}
		};

		if (opts.output_script) {
			for (const Commit& commit: fixupCommits) {
				std::cout << "git cherry-pick -x " << oid_to_string(commit.id()) << '\n';
			}
		} else {
			if (opts.group) {
				std::map<std::string, std::vector<Commit>> groups;
				for (Commit& c: fixupCommits) {
					groups[c.authorWithEmail()].push_back(std::move(c));
				}
				for (const auto& [group, commits]: groups) {
					std::cout << group << ":\n";
					printGroupWithIndent(commits, 1);
				}
			} else {
				printGroup(fixupCommits);
			}
		}
	} catch (std::exception& ex) {
		std::cerr << "Error: " << ex.what() << std::endl;
		return 2;
	}

	return 0;
}
