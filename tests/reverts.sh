test_reverted_fix_is_skipped() {
	fixing "fix" "$base"; local fix=$id
	expect_suggested "fix" release
	reverting "$fix"
	expect_suggested "" release
}

test_fix_of_reverted_fix_is_skipped() {
	fixing "fix" "$base"; local fix=$id
	fixing "fix of fix" "$fix"
	expect_suggested "fix,fix of fix" release
	reverting "$fix"
	expect_suggested "" release
}

test_reapplied_fix_is_listed() {
	fixing "fix" "$base"; local fix=$id
	reverting "$fix"
	reverting "$id"
	expect_suggested "fix" release
}

test_revert_of_picked_fix_is_listed_until_picked() {
	fixing "fix" "$base"; local fix=$id
	reverting "$fix"; local revert=$id
	git checkout -q release
	picking "$fix"
	expect_suggested 'Revert "fix"'
	picking "$revert"
	expect_suggested ""
}

test_fix_for_commit_reverted_in_target_is_skipped() {
	fixing "fix" "$base"
	git checkout -q release
	reverting "$base"
	expect_suggested ""
	reverting "$id"
	expect_suggested "fix"
}

test_fix_for_picked_commit_reverted_in_target_is_skipped() {
	commit "feature"; local feature=$id
	fixing "fix" "$feature"
	git checkout -q release
	picking "$feature"
	reverting "$id"
	expect_suggested ""
	picking "$feature"
	expect_suggested "fix"
}
