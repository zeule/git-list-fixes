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
