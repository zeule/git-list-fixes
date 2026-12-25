#include "utility.hxx"

#include <CLI/App.hpp>
#include <CLI/Config.hpp>
#include <CLI/Formatter.hpp>
#include <CLI/Validators.hpp>
#include <git2/global.h>
#include <git2/repository.h>

#include <iostream>
#include <map>

#include "git-fixes.hxx"
#include "git-list-fixes-config.hxx"

struct CommitSHAValidator: CLI::Validator {
	CommitSHAValidator()
		: CLI::Validator("SHA")
	{
		func_ = [](std::string& value) {
			if (!ishex(toLowerCopy(value))) {
				return std::string("Invalid SHA");
			}
			return std::string{};
		};
	}
};

std::vector<git_oid> blacklist;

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

	app.add_option("revspec", opts.revision);
	app.add_option("path", opts.path);

	app.add_option("--repo,-r", opts.repo_path, "Path to git repo")->capture_default_str()->check(CLI::ExistingPath);
	app.add_option("--source", opts.source, "Source revspec")->capture_default_str();
	CLI::Option* mergeBack = app.add_flag(
		"--merge-back,!--no-merge-back", opts.mergeBack,
		"Also search for picked fixes in the history shared by both branches. Disable to save time if the target is "
		"never merged back into the source");
	app.add_flag("--reverse", opts.reverse, "Sort fixes in reverse order");
	app.add_flag("--stable,!--no-stable", opts.stable, "Show only commits with a stable-tag")->capture_default_str();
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
	CLI::Option* output_stats = output_options->add_flag("--stats,-s", opts.stats, "Print some statistics at the end");
	CLI::Option* output_grouping = output_options->add_flag("--grouping,!--no-grouping", opts.group, "Group fixes by committer")->capture_default_str();
#ifdef Git_FOUND
	CLI::Option* output_format = output_options->add_option("--format", opts.log_format, "`git log` format")->capture_default_str();
#endif
	CLI::Option* output_script =
		output_options->add_flag("--script", opts.output_script, "Print out a sequence of `git cherry-pick` commands")->capture_default_str();

	app.add_option(
		   "--ignore-file", opts.ignore_file,
		   "Specify a file with commits to be added to the commit-list, but not checked for pending fixes. Use this "
		   "to ignore fixes already in the tree")
		->check(CLI::ExistingFile);

	// app.add_option("--data-base,-d", opts.db, "Select specific data-base (set file with fixes.<db>.file)");
	app.add_option(
		"--domains", opts.domains,
		"If the author of the fix has an email address with one of the domains specified here, it gets the fix "
		"assigned directly.");
	app.add_option("-b,--blacklist", opts.bl_file, "Read blacklist from file")->check(CLI::ExistingFile);
	app.add_flag("--no-blacklist", opts.no_blacklist, "Also show blacklisted commits");
	app.add_option_function(
		   "--Blacklist,-B", std::function{[&opts](const std::string& value) {
			   opts.write_bl = true;
			   git_oid id;
			   git_oid_fromstr(&id, value.c_str());
			   blacklist.push_back(id);
		   }},
		   "Add commit to blacklist")
		->check(CommitSHAValidator());
	app.add_option("--path-blacklist", opts.bl_path_file, "Filename containing the path-blacklist");
	app.add_flag("--match-all,-m", opts.match_all, "Match against everything that looks like a git commit-id");

	CLI::Option* optCommitter = app.add_option_function(
		"--author", std::function{[&opts](const std::string& value) {
			opts.author = value;
			opts.all = false;
			opts.all_cmdline = true;
		}},
		"Show only fixes by given author email");
	CLI::Option* optMe = app.add_flag("--me", opts.my, "Show only fixes for my commits");
	CLI::Option* optAll = app.add_flag_function(
		"--all,-a", std::function{[&opts](std::int64_t) {
			opts.all = true;
			opts.all_cmdline = true;
		}},
		"Show all potential fixes");
	app.add_flag("--my", opts.my, "Show only the fixes I committed");

	optCommitter->excludes(optMe)->excludes(optAll);
	optMe->excludes(optCommitter)->excludes(optAll);
	optAll->excludes(optCommitter)->excludes(optMe);

	output_script->excludes(output_grouping, output_stats);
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
		std::vector<Commit> fixupCommits{fixes(opts, *repo, blacklist)};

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
