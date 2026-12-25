# Adds a commit that is recognised as a fix only with the configuration of its repository
configure_custom_matcher() {
	commit "custom" "Amends $base"
	git config list-fixes.fixesMatcher 'Amends\s([a-f0-9]+)'
	git checkout -q release
}

# log_output <tool option>...: the output without escape sequences and empty lines
log_output() {
	"$tool" --no-grouping "$@" | sed $'s/\033\\[[0-9;]*m//g' | grep .
}

test_configuration_is_used() {
	configure_custom_matcher
	expect_suggested "custom"
}

test_command_line_overrides_configuration() {
	fixing "other" "$base"
	configure_custom_matcher
	expect_suggested "custom"
	expect_suggested "other" --fixes-matchers 'Fixes:\s([a-f0-9]+)'
}

test_subdirectory() {
	configure_custom_matcher
	mkdir subdir
	cd subdir
	expect_suggested "custom"
}

test_repo_option_within_another_repository() {
	new_repo "it's another repo"
	configure_custom_matcher
	cd "$work/repo"
	expect_equal "custom" "$(log_output --repo "$work/it's another repo" --format %s)"
}

test_format_is_not_interpreted_by_shell() {
	fixing "fix" "$base"
	expect_equal "fix; echo 'x' \$HOME" "$(log_output release --format "%s; echo 'x' \$HOME")"
}

test_annotated_tags() {
	fixing "fix" "$base"
	git tag -a -m "source" source-tag
	commit "later"
	git tag -a -m "target" target-tag release
	expect_suggested "fix" target-tag --source source-tag
}

test_configuration_keys_without_value_are_reported() {
	printf '[list-fixes]\n\tfixesMatcher\n' >> .git/config
	expect_error "Missing value for configuration key 'list-fixes.fixesMatcher'"
	git config --unset list-fixes.fixesMatcher
	fixing "fix" "$base"
	printf '[user]\n\temail\n' >> .git/config
	expect_error "Missing value for configuration key 'user.email'" release --me
}
