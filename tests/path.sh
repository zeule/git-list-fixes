# fixing_in <directory>: creates a fix that changes a file in the directory
fixing_in() {
	mkdir -p "$1"
	echo "$time" >> "$1/file"
	git add "$1/file"
	fixing "fix $1" "$base"
}

test_paths() {
	fixing_in "net"
	fixing_in "network"
	fixing_in "doc"
	expect_suggested "fix net,fix network,fix doc" release
	expect_suggested "fix net" release net
	expect_suggested "fix net" release net/
	expect_suggested "fix net" release net/file
	expect_suggested "fix net,fix doc" release doc net
	expect_suggested "fix net,fix network,fix doc" release .
	expect_suggested "" release 'net*'
	expect_suggested "" release missing
}

test_paths_are_relative_to_current_directory() {
	fixing_in "a/net"
	fixing_in "net"
	cd a
	expect_suggested "fix a/net" release net
	expect_suggested "fix a/net" release .
	expect_suggested "fix net" release ../net
	expect_suggested "fix net" release "$work/repo/net"
	expect_suggested "fix a/net,fix net" release ..
	expect_error "Path '../../x' is outside of the repository" release ../../x
}

test_paths_are_relative_to_root_of_another_repository() {
	fixing_in "net"
	fixing_in "doc"
	new_repo other
	expect_equal "fix net" "$(log_output --repo "$work/repo" --format %s release net)"
	git clone -q --bare "$work/repo" "$work/bare"
	expect_equal "fix net" "$(log_output --repo "$work/bare" --format %s release net)"
}
