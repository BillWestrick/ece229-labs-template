#!/usr/bin/env bash
# Runs each time you attach to this Codespace. Installs the Donna panel.
#
# This is separate from setup.sh because the `code` CLI only works once the
# editor has attached -- during postCreateCommand it silently fails, which is
# why the panel used to be missing. Best-effort either way: the `donna`
# terminal command is installed by setup.sh and works regardless.

set -u

# sort -V puts 0.1.10 after 0.1.9; plain ls order would not.
vsix=$(ls /workspaces/*/tools/donna-ece229-*.vsix tools/donna-ece229-*.vsix 2>/dev/null | sort -V | tail -1)
[ -z "${vsix:-}" ] && exit 0
command -v code >/dev/null 2>&1 || exit 0

# The marker records WHICH version was installed, so bumping the .vsix
# reinstalls instead of being skipped forever. But the marker only records what
# we MEANT to happen: if the extension is gone (a rebuilt container, a student
# who uninstalled it), the marker would skip the reinstall forever. So ask the
# editor what is actually installed and believe that instead.
marker="$HOME/.donna-extension-installed"
want=$(basename "$vsix")
installed=$(code --list-extensions 2>/dev/null | grep -ic '^pfw-ece229\.donna-ece229$' || true)
if [ -f "$marker" ] && [ "$(cat "$marker" 2>/dev/null)" = "$want" ] \
   && [ "${installed:-0}" != "0" ]; then
  exit 0
fi

if code --install-extension "$vsix" --force >/dev/null 2>&1; then
  printf '%s' "$want" > "$marker"
  echo "Donna is installed. Her icon is in the left sidebar; if you ever close her,"
  echo "click 'Donna' in the status bar at the bottom, or press Ctrl+Alt+D."
else
  echo "The Donna panel didn't install; the 'donna' terminal command still works."
fi
