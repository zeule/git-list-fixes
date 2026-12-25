#include "commit.hxx"

#include "note.hxx"
#include "utility.hxx"

#include <git2/commit.h>
#include <git2/repository.h>

#include <cassert>
#include <format>
#include <utility>

#include "git-list-fixes-config.hxx"
#ifndef Git_FOUND
#	include <chrono>
#	include <format>
#endif

namespace {
	constexpr std::string_view clearMessageCommand{"{clear}\n"};

#ifndef Git_FOUND
	std::string indentLines(const char* text, unsigned width)
	{
		std::string result;
		std::string indent(width, ' ');
		for (const char* p = text; *p; ++p) {
			result += *p;
			if (*p == '\n') {
				[[unlikely]] result += indent;
			}
		}
		return result;
	}
#endif
}

Commit::Commit(git_repository& repo, const git_oid& id)
{
	LibgitError::check(git_commit_lookup(&commit_, &repo, &id));
	assert(commit_);

	Note note{*this, repo};
	std::string_view noteText{trimWhitespace(note.text())};
	if (noteText.empty()) {
		message_ = std::string{git_commit_message(commit_)};
	} else {
		// the note was trimmed, but the command might be on its last line
		const std::string noteLines{std::string{noteText} + '\n'};
		const std::string::size_type lastClear = noteLines.rfind(clearMessageCommand);
		if (lastClear == std::string::npos) {
			message_ = std::string{git_commit_message(commit_)} + std::string{noteText};
		} else {
			message_ = noteLines.substr(lastClear + clearMessageCommand.size());
		}
	}
}

Commit::Commit(Commit&& other) noexcept
	: commit_{std::exchange(other.commit_, nullptr)}
	, message_{std::move(other.message_)}
{
}

Commit::~Commit()
{
	if (commit_) {
		git_commit_free(commit_);
	}
}

Commit& Commit::operator=(Commit&& other) noexcept
{
	std::swap(commit_, other.commit_);
	std::swap(message_, other.message_);
	return *this;
}

const git_oid& Commit::id() const
{
	return *git_commit_id(commit_);
}

std::vector<git_oid> Commit::parents() const
{
	std::vector<git_oid> result;
	for (unsigned i = 0; i < git_commit_parentcount(commit_); ++i) {
		result.push_back(*git_commit_parent_id(commit_, i));
	}
	return result;
}

std::string Commit::logFormat(std::string_view format) const
{
#ifdef Git_FOUND
	git_repository* repo = git_commit_owner(commit_);
	const char* workDir = git_repository_workdir(repo); // null for bare repositories
	std::string command = "git -C " + shellQuote(workDir ? workDir : git_repository_path(repo));
	command += " log --color=always -1 ";
	if (!format.empty()) {
		command += shellQuote("--format=" + std::string{format});
		command += ' ';
	}
	std::size_t id_pos = command.size();
	command.resize(command.size() + 40);
	git_oid_fmt(&command[id_pos], git_commit_id(commit_));
	std::string result{launch(command.c_str())};
	std::size_t firstNewLinePos = result.find('\n');
	bool needsTrailingNewline = firstNewLinePos != result.size() - 1;
	return needsTrailingNewline ? result + '\n' : result;
#else
	// commit b178cd50e13f4dbe50fa4a8759f46eeec58585a2
	// Author: Eugene Shalygin <eugene.shalygin@gmail.com>
	// Date: Mon Apr 21 10:01:12 2025 +0200

	// Fourth

	std::string result;
	result += "commit ";
	result.resize(result.size() + 40);
	git_oid_fmt(&result[7], git_commit_id(commit_));
	result += "\nAuthor: ";

	const git_signature* signature = git_commit_author(commit_);
	result += signature->name;
	result += " <";
	result += signature->email;
	result += ">\n";

	std::chrono::sys_seconds commitTime{std::chrono::seconds{git_commit_time(commit_)}};
	int timeZoneOffset = git_commit_time_offset(commit_);

	result +=
		std::format("Date:   {:%a %b %d %T %Y} {:+03}{:02}\n\n", commitTime, timeZoneOffset / 60, timeZoneOffset % 60);

	result += std::format("{:{}}{}", "", 4, indentLines(git_commit_message(commit_), 4));

	return result;
#endif
}

std::string_view Commit::authorEmail() const
{
	return {git_commit_author(commit_)->email};
}

std::string Commit::authorWithEmail() const
{
	const git_signature* signature = git_commit_author(commit_);
	return std::format("{} <{}>", signature->name, signature->email);
}

CommitWithReferences::CommitWithReferences(git_repository& repo, const git_oid& id, std::vector<Reference> references)
	: Commit(repo, id)
	, references_{std::move(references)}
{
}

CommitWithReferences::CommitWithReferences(Commit&& commit, std::vector<Reference> references)
	: Commit(std::move(commit))
	, references_{std::move(references)}
{
}
