#!/bin/bash
set -e

# always build from the repo root, wherever you run the script from
cd "$(dirname "${BASH_SOURCE[0]}")"

OUT="learnboy"
FLAGS="-std=c++17 -Wall -Wextra"
MODE="${1:-release}"

case "$MODE" in
  debug)
    FLAGS="$FLAGS -g -O1 -fsanitize=address,undefined"
    ;;
  release)
    FLAGS="$FLAGS -O2 -DLOG_DISABLE_DEBUG"
    ;;
  clean)
    rm -f "$OUT"
    echo "removed ./$OUT"
    exit 0
    ;;
  *)
    echo "usage: ./build.sh [debug|release|clean]"
    exit 1
    ;;
esac

if command -v pkg-config >/dev/null 2>&1 && pkg-config --exists sdl3; then
  SDL_FLAGS=$(pkg-config --cflags --libs sdl3)
else
  echo "warning: pkg-config could not find sdl3, falling back to -lSDL3"
  echo "         (Fedora: sudo dnf install SDL3-devel)"
  SDL_FLAGS="-lSDL3"
fi

mkdir -p assets/fonts
for font in Roboto-Medium DroidSans Cousine-Regular Karla-Regular; do
  if [ -f "GUI/imgui/misc/fonts/$font.ttf" ]; then
    cp "GUI/imgui/misc/fonts/$font.ttf" assets/fonts/
  fi
done

mapfile -t SOURCES < <(find src PLATFORM/Linux -name '*.cpp')

if [ ${#SOURCES[@]} -eq 0 ]; then
  echo "no .cpp files found in src/"
  exit 1
fi

# Dear ImGui
IMGUI="GUI/imgui"
FLAGS="$FLAGS -I$IMGUI -I$IMGUI/backends"
SOURCES+=(
  "$IMGUI"/imgui.cpp
  "$IMGUI"/imgui_draw.cpp
  "$IMGUI"/imgui_tables.cpp
  "$IMGUI"/imgui_widgets.cpp
  "$IMGUI"/backends/imgui_impl_sdl3.cpp
  "$IMGUI"/backends/imgui_impl_opengl3.cpp
)

CDIR=$(mktemp -d)
trap 'rm -rf "$CDIR"' EXIT
for c in third_party/lzma/*.c; do
  obj="$CDIR/$(basename "${c%.c}").o"
  gcc -O2 -w -c "$c" -o "$obj"
  SOURCES+=("$obj")
done

echo "building ($MODE): ${#SOURCES[@]} source files"
g++ $FLAGS "${SOURCES[@]}" $SDL_FLAGS -o "$OUT"
echo "built ./$OUT"
