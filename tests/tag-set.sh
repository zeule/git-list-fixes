tag_options=(release --tag-matchers '(\S+):\s(\S+)' --tag-set-file "$work/tag-set")

# write_tag_set <line>...
write_tag_set() {
	printf '%s\n' "$@" > "$work/tag-set"
}

test_included_tags_are_listed() {
	write_tag_set '# comment' '[MyTag]' 'Include=a;b' 'Exclude=c' '' '[Second]' 'Include=x'
	commit "first" "MyTag: a"
	commit "not included" "MyTag: c"
	commit "second" "Second: x"
	expect_suggested "first,second" "${tag_options[@]}"
}

test_unknown_tags_are_skipped() {
	write_tag_set '[MyTag]' 'Include=a'
	commit "unknown" "Unknown: a"
	commit "unknown and known" $'Unknown: a\nMyTag: a'
	expect_suggested "unknown and known" "${tag_options[@]}"
}

test_author_filter_applies_to_tags() {
	write_tag_set '[MyTag]' 'Include=a'
	commit "tagged" "MyTag: a"
	expect_suggested "tagged" "${tag_options[@]}" --author tester@example.com
	expect_suggested "" "${tag_options[@]}" --author nobody@example.com
}
