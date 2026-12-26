#include "config.hxx"

#include "utility.hxx"

#include <git2/config.h>
#include <git2/repository.h>

#include <format>
#include <stdexcept>
#include <utility>

namespace {
	[[noreturn]] void throwMissingValue(const char* key)
	{
		throw std::runtime_error(std::format("Missing value for configuration key '{}'", key));
	}
}

Config::Config(git_repository& repo)
{
	LibgitError::check(git_repository_config(&config_, &repo));
}

Config::Config(Config&& other) noexcept
	: config_{std::exchange(other.config_, nullptr)}
{
}

Config& Config::operator=(Config&& other) noexcept
{
	if (config_) {
		git_config_free(config_);
	}
	config_ = other.config_;
	other.config_ = nullptr;
	return *this;
}

Config::~Config()
{
	if (config_) {
		git_config_free(config_);
	}
}

std::optional<std::string> Config::readString(const char* key) const
{
	std::optional<std::string> res;
	git_config_entry* entry;

	if (git_config_get_entry(&entry, config_, key)) {
		return res;
	}

	// "key" without "= value"
	const bool hasValue = entry->value != nullptr;
	if (hasValue) {
		res = entry->value;
	}
	git_config_entry_free(entry);
	if (!hasValue) {
		throwMissingValue(key);
	}
	return res;
}

std::optional<bool> Config::readBool(const char* key) const
{
	int value;
	const int error = git_config_get_bool(&value, config_, key);
	if (error == GIT_ENOTFOUND) {
		return std::nullopt;
	}
	LibgitError::check(error);
	return value != 0;
}

namespace {
	constexpr int missingValue = 1;

	int readMultiStringCallback(const git_config_entry* entry, void* payload)
	{
		if (!entry->value) {
			return missingValue; // exceptions must not pass through libgit2
		}
		static_cast<std::vector<std::string>*>(payload)->emplace_back(entry->value);
		return 0;
	}
}

std::vector<std::string> Config::readMultiString(const char* key) const
{
	std::vector<std::string> res;
	const int error = git_config_get_multivar_foreach(config_, key, nullptr, &readMultiStringCallback, &res);
	if (error == missingValue) {
		throwMissingValue(key);
	}
	if (error != GIT_ENOTFOUND) {
		LibgitError::check(error);
	}
	return res;
}
