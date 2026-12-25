# Helpers for the tests, sourced by run-test.sh. Expects $tool and $work to be set.
#
# Functions that create a commit store its id in $id.

time=1700000000

# Hides the user's and the system's git configuration
isolate_git() {
	unset GIT_DIR GIT_WORK_TREE
	export HOME=$work/home XDG_CONFIG_HOME=$work/home/.config GIT_CONFIG_NOSYSTEM=1
	mkdir -p "$HOME"
	git config --global user.name Tester
	git config --global user.email tester@example.com
	git config --global init.defaultBranch master
}

# new_repo <name>: creates a repository and enters it. The commit $base is the tip of both branches:
# master, which is checked out, and release
new_repo() {
	git init -q "$work/$1"
	cd "$work/$1"
	commit "initial"
	commit "base"
	base=$id
	git branch release
}

# Advances the commit time to make the history reproducible
tick() {
	time=$((time + 10))
	export GIT_AUTHOR_DATE="$time +0000" GIT_COMMITTER_DATE="$time +0000"
}

# commit <subject> [<body>]
commit() {
	tick
	echo "$time" > "file$time"
	git add "file$time"
	git commit -q -m "$1" ${2:+-m "$2"}
	id=$(git rev-parse HEAD)
}

# fixing <subject> <commit>
fixing() {
	commit "$1" "Fixes: ${2:0:12} (\"subject\")"
}

# as <author name> <command>...: runs the command with commits authored by <name>@example.com
as() {
	local GIT_AUTHOR_NAME=$1 GIT_AUTHOR_EMAIL=$1@example.com
	export GIT_AUTHOR_NAME GIT_AUTHOR_EMAIL
	shift
	"$@"
}

# reverting <commit>
reverting() {
	tick
	git revert --no-edit "$1" > /dev/null
	id=$(git rev-parse HEAD)
}

# picking <commit>
picking() {
	tick
	git cherry-pick -x "$1" > /dev/null
	id=$(git rev-parse HEAD)
}

# merging <commit>
merging() {
	tick
	git merge -q --no-edit "$1" > /dev/null
	id=$(git rev-parse HEAD)
}

# log_output <tool option>...: the output without escape sequences and empty lines
log_output() {
	"$tool" --no-grouping "$@" | sed $'s/\033\\[[0-9;]*m//g' | grep .
}

fail() {
	echo "FAILED at ${BASH_SOURCE[2]##*/}:${BASH_LINENO[1]}: $1" >&2
	exit 1
}

# expect_equal <expected> <actual>
expect_equal() {
	[ "$1" = "$2" ] || fail "expected '$1', got '$2'"
}

# expect_error <text> [<tool option>...]: the tool must report an error that contains the text
expect_error() {
	local expected=$1 output code=0
	shift
	output=$("$tool" "$@" --script 2>&1 > /dev/null) || code=$?
	[ "$code" = 2 ] || fail "expected exit code 2, got $code: $output"
	[[ $output == *"$expected"* ]] || fail "expected error '$expected', got '$output'"
}

# expect_suggested <expected> [<tool option>...]: compares comma separated subjects of the suggested commits
expect_suggested() {
	local expected=$1 output actual
	shift
	output=$("$tool" "$@" --script) || fail "git-list-fixes exited with code $?"
	actual=$(sed -n 's/^git cherry-pick -x //p' <<< "$output" | while read -r sha; do
		git log -1 --format=%s "$sha"
	done | paste -s -d, -)
	[ "$expected" = "$actual" ] || fail "expected '$expected', got '$actual'"
}
