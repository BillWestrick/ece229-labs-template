#!/usr/bin/env bash
# Runs once, when your Codespace is first created. Installs Donna.
#
# Nothing here is required for writing C -- if a step fails, your compiler and
# your labs still work exactly as normal.

set -u

echo ""
echo "Setting up your ECE 229 workspace..."

# ---- the `donna` command -------------------------------------------------
if [ -f tools/donna ]; then
  if install -m 0755 tools/donna /usr/local/bin/donna 2>/dev/null \
     || sudo install -m 0755 tools/donna /usr/local/bin/donna 2>/dev/null; then
    echo "  [ok] 'donna' command installed - try:  donna \"what is a pointer?\""
  else
    # Fall back to the user's own bin directory rather than giving up.
    mkdir -p "$HOME/.local/bin"
    cp tools/donna "$HOME/.local/bin/donna" && chmod +x "$HOME/.local/bin/donna"
    case ":$PATH:" in
      *":$HOME/.local/bin:"*) ;;
      *) echo 'export PATH="$HOME/.local/bin:$PATH"' >> "$HOME/.bashrc" ;;
    esac
    echo "  [ok] 'donna' installed to ~/.local/bin (open a new terminal to use it)"
  fi
fi

# ---- SDL2 and SDL2_image, for graphics with the canvas kit in canvas/ -------
# (SDL2_image reads and saves PNG and JPG pictures.)
if command -v sdl2-config >/dev/null 2>&1 && [ -f /usr/include/SDL2/SDL_image.h ]; then
  echo "  [ok] SDL2 is already installed"
elif sudo apt-get update -qq >/dev/null 2>&1 \
     && sudo DEBIAN_FRONTEND=noninteractive apt-get install -y -qq libsdl2-dev libsdl2-image-dev >/dev/null 2>&1; then
  echo "  [ok] SDL2 installed - graphics programs (canvas/) will build"
else
  echo "  [!!] SDL2 didn't install. Only graphics programs need it. To retry:"
  echo "       sudo apt-get update && sudo apt-get install -y libsdl2-dev libsdl2-image-dev"
fi

# ---- canvas-gcc: builds a canvas program from any folder ------------------
# A link, not a copy, so it always uses this workspace's canvas/ folder.
chmod +x tools/canvas-gcc tools/build 2>/dev/null
if [ -f tools/canvas-gcc ]; then
  if ln -sf "$PWD/tools/canvas-gcc" /usr/local/bin/canvas-gcc 2>/dev/null \
     || sudo ln -sf "$PWD/tools/canvas-gcc" /usr/local/bin/canvas-gcc 2>/dev/null; then
    echo "  [ok] 'canvas-gcc' installed - try:  canvas-gcc -Wall mygame.c -o mygame.exe"
  else
    mkdir -p "$HOME/.local/bin"
    ln -sf "$PWD/tools/canvas-gcc" "$HOME/.local/bin/canvas-gcc"
    echo "  [ok] 'canvas-gcc' installed to ~/.local/bin (open a new terminal to use it)"
  fi
fi

echo ""
echo "Ready. Labs are submitted on Brightspace - see README.md."
echo ""
