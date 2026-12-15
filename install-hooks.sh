#!/bin/sh
#
#
# Install our git hooks. Run once per clone, from the top of the checkout:
#
#     ./install-hooks.sh
#
# The autotools projects in this organization install the same hooks from
# their autogen.sh. This project has no autogen.sh, so this script stands in.

if test ! -d .git; then
  echo "install-hooks.sh: run this from the top of a git checkout" >&2
  exit 1
fi

if test ! -d .git/hooks; then
  mkdir .git/hooks || exit $?
fi

# Falls back to a copy where the filesystem has no symlinks, such as WSL on a
# Windows drive. A copy does not track later edits to commit-msg.sh, so run
# this script again after pulling a change to it.
ln -s -f ../../commit-msg.sh .git/hooks/commit-msg 2>/dev/null ||
  cp commit-msg.sh .git/hooks/commit-msg || exit $?

echo "Installed .git/hooks/commit-msg"
