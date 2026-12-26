# SPDX-License-Identifier: GPL-2.0-or-later
#
# COPR runs this for the build method "make srpm", as root in a throwaway
# Fedora: make -f .copr/Makefile srpm outdir=<directory> spec=<spec file>
# It packs the checked out commit and puts the commit's time (UTC) and id into
# the release, such as 1.20261226155500.git3c96e7e, so that dnf sees every
# build as newer than the one before. The spec file itself stays as it is.

SHELL := /bin/bash
.SHELLFLAGS := -euo pipefail -c
.ONESHELL:

top := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/..)
spec ?= $(top)/deploy/rpm/upsy.spec
outdir ?= $(CURDIR)

.PHONY: srpm
srpm:
	command -v git >/dev/null || dnf -y install git-core
	work=$$(mktemp -d)
	version=$$(sed -n 's/^Version:[[:space:]]*//p' "$(spec)")
	snapshot=$$(TZ=UTC git -C "$(top)" log -1 --date=format-local:%Y%m%d%H%M%S --format=%cd.git%h --abbrev=7)
	git -C "$(top)" archive --prefix="upsy-$$version/" -o "$$work/upsy-$$version.tar.gz" HEAD
	sed "s/^\(Release:[[:space:]]*[0-9]*\)/\1.$$snapshot/" "$(spec)" > "$$work/upsy.spec"
	grep -q "^Release:.*$$snapshot" "$$work/upsy.spec"
	rpmbuild -bs --define "_sourcedir $$work" --define "_srcrpmdir $(abspath $(outdir))" "$$work/upsy.spec"
