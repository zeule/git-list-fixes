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

test_fix_merged_into_target_is_skipped() {
	fixing "merged fix" "$base"; local fix=$id
	git checkout -q release
	commit "release only"; local release_only=$id
	# merge in both directions, so that there are two merge bases
	merging "$fix"
	git checkout -q master
	merging "$release_only"
	fixing "new fix" "$base"
	expect_equal 2 "$(git merge-base --all master release | grep -c .)"
	expect_suggested "new fix" release
}

test_fix_for_commit_on_unrelated_branch_is_skipped() {
	git checkout -q -b topic
	commit "topic"; local topic=$id
	git checkout -q master
	fixing "fix" "$topic"
	expect_suggested "" release
}

test_fix_for_original_of_commit_picked_before_branching_is_listed() {
	git checkout -q -b topic
	commit "topic"; local topic=$id
	git checkout -q master
	picking "$topic"
	git branch -f release
	fixing "fix" "$topic"
	expect_suggested "fix" release
}
