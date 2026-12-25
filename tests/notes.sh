test_fix_reference_in_note() {
	commit "fix"
	git notes add -m "Fixes: $base (\"subject\")" "$id"
	expect_suggested "fix" release
}

test_whitespace_only_note_is_ignored() {
	fixing "fix" "$base"
	# git strips whitespace from notes unless they are created from a blob
	git notes add -C "$(printf ' \n' | git hash-object -w --stdin)" "$id"
	expect_suggested "fix" release
}

test_clear_command_removes_preceding_text() {
	fixing "cleared" "$base"
	git notes add -m "{clear}" "$id"
	fixing "replaced" "$base"
	git notes add -m "Fixes: $base (\"subject\")" -m "{clear}" "$id"
	commit "added"
	git notes add -m $'{clear}\n'"Fixes: $base (\"subject\")" "$id"
	expect_suggested "added" release
}
