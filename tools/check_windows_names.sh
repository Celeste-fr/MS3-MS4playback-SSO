#!/bin/sh
# check_windows_names.sh [base]: names that windows.h defines as macros, in C++ lines added since <base>
# (default origin/main). MSVC fails on them where GCC and Clang compile (CI runs 37149575132: VelMode::ABSOLUTE,
# 37155794211: a function near()). Run before pushing anything meant for a Windows build. Exit 1 when one is found,
# 2 when <base> cannot be compared with (nothing was checked then).
BASE=${1:-origin/main}
git rev-parse --verify --quiet "$BASE^{commit}" > /dev/null \
      || { echo "check_windows_names: base '$BASE' is not a commit here: nothing checked (give one: $0 <base>)" >&2; exit 2; }
NAMES='near|far|NEAR|FAR|ABSOLUTE|RELATIVE|ERROR|IN|OUT|OPTIONAL|DELETE|CONST|VOID|interface|small|pascal|cdecl|CALLBACK|TRANSPARENT|OPAQUE|DIFFERENCE|ALTERNATE|WINDING|PASSTHROUGH|NO_ERROR|MOUSE_MOVED|DOUBLE_CLICK|LoadImage|GetObject|CreateFont|DrawText|SendMessage|PostMessage|GetMessage|CreateWindow|RGB|IGNORE|INFINITE|MAX_PATH|STRICT|BLACKNESS|WHITENESS'
# (tools/soundlibraries/amphost, kheap and ktload are Windows programs that include windows.h on purpose, and so is
# audio/vst3/processallocator.cpp's _WIN32 part; thirdparty/mimalloc, minhook and lua are vendored as they are: left out)
git diff -U0 "$BASE" -- '*.cpp' '*.h' '*.hpp' '*.cc' ':(exclude)tools/soundlibraries/amphost/*' ':(exclude)tools/soundlibraries/kheap/*' ':(exclude)tools/soundlibraries/ktload/*' \
      ':(exclude)audio/vst3/processallocator.cpp' ':(exclude)thirdparty/mimalloc/*' ':(exclude)thirdparty/minhook/*' ':(exclude)thirdparty/lua/*' \
      | grep -E '^\+[^+]' \
      | sed -E 's#//.*$##; s#"([^"\\]|\\.)*"#""#g' \
      | grep -n -E "(^|[^A-Za-z0-9_])($NAMES)([^A-Za-z0-9_]|$)" \
      && { echo "check_windows_names: windows.h macro names above (rename them)"; exit 1; }
# Names that windows.h defines as functions or types (wingdi.h: Chord(), Pie(), Arc() ...): ambiguous with Ms::Chord in a
# file that says `using namespace Ms` (mtest/, audio/, anything outside namespace Ms) when written bare. Write Ms::Chord.
# (Inside namespace Ms the Ms name wins, so libmscore/ isn't checked.)
FOUND=0
git diff -U0 "$BASE" -- 'mtest/*.cpp' 'mtest/*.h' 'audio/*.cpp' 'audio/*.h' \
      | grep -E '^\+[^+]' \
      | sed -E 's#//.*$##; s#"([^"\\]|\\.)*"#""#g' \
      | grep -n -E '(^|[^A-Za-z0-9_:])Chord([^A-Za-z0-9_]|$)' \
      && { echo "check_windows_names: bare Chord above (wingdi.h Chord(): write Ms::Chord)"; FOUND=1; }
[ $FOUND = 0 ] || exit 1
echo "check_windows_names: none"
