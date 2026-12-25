test_fixes_are_listed_oldest_first() {
	fixing "fix 1" "$base"
	commit "unrelated"
	fixing "fix 2" "$base"
	expect_suggested "fix 1,fix 2" release
}

test_picked_fix_is_skipped() {
	fixing "fix 1" "$base"; local fix=$id
	fixing "fix 2" "$base"
	git checkout -q release
	picking "$fix"
	expect_suggested "fix 2"
}

test_fix_for_commit_missing_in_target_is_skipped() {
	commit "feature"; local feature=$id
	fixing "fix" "$feature"
	git checkout -q release
	expect_suggested ""
	picking "$feature"
	expect_suggested "fix"
}
