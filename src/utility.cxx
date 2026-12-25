#include "utility.hxx"

#include <git2/commit.h>
#include <git2/config.h>
#include <git2/oid.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <format>
#include <memory>

namespace {
	constexpr std::string_view ws{" \t\n\r\f\v"};

	inline std::string& rtrim(std::string& s, std::string_view t = ws)
	{
		s.erase(s.find_last_not_of(t) + 1);
		return s;
	}

	inline std::string& ltrim(std::string& s, std::string_view t = ws)
	{
		s.erase(0, s.find_first_not_of(t));
		return s;
	}

	inline std::string& trim(std::string& s, std::string_view t = ws)
	{ return ltrim(rtrim(s, t), t); }
#ifdef _MSC_VER
	FILE* popen(const char* command, const char* modes)
	{ return ::_popen(command, modes); }

	int pclose(FILE* stream)
	{ return ::_pclose(stream); }
#endif
} // namespace

void toLower(std::string& s)
{
	std::ranges::transform(s, s.begin(), ::tolower);
}

std::string toLowerCopy(std::string_view s)
{
	std::string result{s};
	toLower(result);
	return result;
}

bool ishex(std::string_view s)
{
	return std::ranges::all_of(s, ::isxdigit);
}

LibgitError::LibgitError(int errorCode, const git_error* error)
	: std::runtime_error(std::format("libgit2 error {}/{}: {}", errorCode, error->klass, error->message))
{
}

LibgitError::LibgitError(int error)
	: LibgitError(error, git_error_last())
{
}

void LibgitError::check(int error)
{
	if (error < 0) {
		throw LibgitError(error);
	}
}

std::strong_ordering operator<=>(const git_oid& left, const git_oid& right)
{
	int r = git_oid_cmp(&left, &right);
	return r > 0 ? std::strong_ordering::greater : (r < 0 ? std::strong_ordering::less : std::strong_ordering::equal);
}

std::string& trimWhitespace(std::string& s)
{
	return trim(s);
}

std::string_view trimWhitespace(std::string_view s)
{
	const std::string_view::size_type first = s.find_first_not_of(ws);
	if (first == std::string_view::npos) {
		return {};
	}
	const std::string_view::size_type last = s.find_last_not_of(ws);
	return s.substr(first, last - first + 1);
}

namespace {
	struct PClose {
		void operator()(FILE* stream) { ::pclose(stream); }
	};
} // namespace

std::string shellQuote(std::string_view s)
{
#ifdef _WIN32
	constexpr char quote = '"';
	constexpr std::string_view escapedQuote{"\\\""};
#else
	constexpr char quote = '\'';
	constexpr std::string_view escapedQuote{"'\\''"};
#endif
	std::string result{quote};
	for (char c: s) {
		if (c == quote) {
			result += escapedQuote;
		} else {
			result += c;
		}
	}
	result += quote;
	return result;
}

std::string launch(const char* command)
{
	std::unique_ptr<FILE, PClose> pipe(::popen(command, "r"));
	if (!pipe) {
		return "ERROR";
	}
	std::string result;
	std::array<char, 128> buffer{};
	while (!::feof(pipe.get())) {
		if (::fgets(buffer.data(), static_cast<int>(buffer.size()), pipe.get()) != nullptr) {
			result += buffer.data();
		}
	}
	return result;
}

std::string oid_to_string(const git_oid& oid)
{
	std::string result(40, 0);
	git_oid_fmt(result.data(), &oid);
	return result;
}
