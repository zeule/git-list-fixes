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

test_picked_fix_is_skipped_after_merging_target_back() {
	fixing "fix" "$base"; local fix=$id
	git checkout -q release
	picking "$fix"
	git checkout -q master
	merging release
	git checkout -q release
	commit "release only"
	expect_suggested ""
}

test_new_fix_is_listed_after_merging_target_back() {
	fixing "fix" "$base"; local fix=$id
	git checkout -q release
	picking "$fix"; local copy=$id
	git checkout -q master
	merging release
	fixing "new fix" "$base"
	fixing "fix of the copy" "$copy"
	expect_suggested "new fix,fix of the copy" release
}

test_picked_and_reverted_fix_is_skipped_after_merging_target_back() {
	fixing "fix" "$base"; local fix=$id
	git checkout -q release
	picking "$fix"
	reverting "$id"
	git checkout -q master
	merging release
	expect_suggested "" release
}

test_picked_fix_from_late_merged_branch_is_skipped() {
	git checkout -q -b topic
	fixing "fix" "$base"; local fix=$id
	git checkout -q release
	picking "$fix"
	git checkout -q master
	merging release
	commit "after merge"
	merging topic
	expect_suggested "" release
}

test_searching_shared_history_can_be_disabled() {
	fixing "fix" "$base"; local fix=$id
	git checkout -q release
	picking "$fix"
	git checkout -q master
	merging release
	expect_suggested "" release
	expect_suggested "fix" release --no-merge-back
	git config list-fixes.mergeBack false
	expect_suggested "fix" release
	expect_suggested "" release --merge-back
}

test_picked_fix_is_skipped_without_searching_shared_history() {
	git checkout -q -b topic
	fixing "fix 1" "$base"; local fix=$id
	git checkout -q master
	fixing "fix 2" "$base"
	merging topic
	git checkout -q release
	picking "$fix"
	expect_suggested "fix 2" --no-merge-back
}

test_matcher_may_match_empty_text() {
	fixing "fix" "$base"
	expect_suggested "fix" release --fixes-matchers '(Fixes:\s)?([a-f0-9]{12})?' '(zzz)?|Fixes:\s([a-f0-9]+)' 'Fixes:\s([a-f0-9]*)'
}

test_reverse_order() {
	fixing "fix 1" "$base"
	fixing "fix 2" "$base"
	expect_equal $'fix 1\nfix 2' "$(log_output release --format %s)"
	expect_equal $'fix 2\nfix 1' "$(log_output release --format %s --reverse)"
}

test_author_filter_does_not_affect_other_fixes() {
	as alice fixing "fix" "$base"; local fix=$id
	as bob fixing "fix of fix" "$fix"
	expect_suggested "fix,fix of fix" release
	expect_suggested "fix" release --author alice@example.com
	expect_suggested "fix of fix" release --author bob@example.com
}

test_fixes_for_my_commits_and_my_fixes() {
	commit "mine"; local mine=$id
	as alice commit "theirs"; local theirs=$id
	git branch -f release
	as alice fixing "their fix for mine" "$mine"
	fixing "my fix for theirs" "$theirs"; local fix=$id
	as alice fixing "their fix for my fix" "$fix"
	as alice fixing "their fix for theirs" "$theirs"
	expect_suggested "their fix for mine,their fix for my fix" release --me
	expect_suggested "my fix for theirs" release --my
	expect_suggested "their fix for mine,their fix for my fix" release --me --author alice@example.com
	expect_suggested "" release --me --my
}

test_missing_user_email_is_reported() {
	fixing "fix" "$base"
	git config --global --unset user.email
	expect_error "user.email is not configured" release --me
	expect_error "user.email is not configured" release --my
}
