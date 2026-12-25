# log_output <tool option>...: the output without escape sequences and empty lines
log_output() {
	"$tool" --no-grouping "$@" | sed $'s/\033\\[[0-9;]*m//g' | grep .
}

test_format_is_not_interpreted_by_shell() {
	fixing "fix" "$base"
	expect_equal "fix; echo 'x' \$HOME" "$(log_output release --format "%s; echo 'x' \$HOME")"
}
