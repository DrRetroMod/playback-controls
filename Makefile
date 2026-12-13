# SPDX-License-Identifier: GPL-3.0-only
main_SOURCES := main.c
include $(or $(SDK),$(error Set SDK to the RepriseOS rvx-sdk directory))/rv.mk

.PHONY: release
release: all check
	@mkdir -p dist
	cp "$(OUT)/playback-controls.rvx" dist/
	cd dist && shasum -a 256 playback-controls.rvx > SHA256SUMS
