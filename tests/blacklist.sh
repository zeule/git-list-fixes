test_blacklisted_commits_are_skipped() {
	fixing "fix 1" "$base"; local fix1=$id
	fixing "fix 2" "$base"; local fix2=$id
	fixing "fix 3" "$base"
	expect_suggested "fix 2,fix 3" -B "$fix1" release
	expect_suggested "fix 3" -B "${fix1:0:12}" -B "${fix2:0:8}" release
}

test_unknown_blacklisted_commits_are_reported() {
	expect_error "Commit 'deadbeef' not found" release -B deadbeef
	expect_error "Invalid commit id 'fix'" release -B fix
}

test_blacklist_file() {
	fixing "fix 1" "$base"; local fix1=$id
	fixing "fix 2" "$base"; local fix2=$id
	fixing "fix 3" "$base"; local fix3=$id
	fixing "fix 4" "$base"
	printf '# comment\n\n%s\n  %s # reason\n' "$fix1" "${fix2:0:12}" > "$work/list"
	expect_suggested "fix 3,fix 4" release --blacklist "$work/list"
	expect_suggested "fix 4" release --blacklist "$work/list" -B "$fix3"
}

test_errors_in_blacklist_file_are_reported() {
	printf '%s\ndeadbeef\n' "$base" > "$work/list"
	expect_error "list:2: Commit 'deadbeef' not found" release --blacklist "$work/list"
}

test_blacklist_can_be_disabled() {
	fixing "fix 1" "$base"; echo "$id" > "$work/list"
	fixing "fix 2" "$base"
	expect_suggested "" release --blacklist "$work/list" -B "$id"
	expect_suggested "fix 1,fix 2" release --blacklist "$work/list" -B "$id" --no-blacklist
}

test_fixes_for_ignored_but_not_for_blacklisted_commits_are_listed() {
	fixing "fix" "$base"; local fix=$id
	fixing "fix of fix" "$fix"
	echo "$fix" > "$work/list"
	expect_suggested "fix,fix of fix" release
	expect_suggested "" release --blacklist "$work/list"
	expect_suggested "fix of fix" release --ignore-file "$work/list"
}
