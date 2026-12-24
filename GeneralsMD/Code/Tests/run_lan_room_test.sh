#!/bin/bash
# Added for Zero Hour Classic +, December 2026, by Criteria with Claude (AI by Anthropic)
# run_lan_room_test.sh [COMMIT]: the network room and its options string, tested with the game's own files on Linux.
#   1. seat_runs_test: the short form of the seats beyond the eight (GameNetwork/SeatRuns.h), alone.
#   2. lan_room_test room: a host and three guests over a wire of its own, the lobby's real files (what lies round them is stood in for).
#   3. with COMMIT, a commit from before the hundred seats (7f776fd): options strings written and read by the files of then and of now have to be
#      the same, letter for letter and seat for seat.  STRINGS, a file with an options string a line (out of replays, say), is read by both, too.
# Needs clang++ and g++, and the header stand-ins of the grammar check in SYN (/tmp/syn).
set -e
HERE=$(cd "$(dirname "$0")" && pwd); ROOT=${ROOT:-$(cd "$HERE/../../.." && pwd)}; # ROOT: another working copy to test
 SYN=${SYN:-/tmp/syn}; UNTRACKED=${UNTRACKED:-$ROOT/GeneralsMD/Code}
OUT=${OUT:-$(mktemp -d)}; mkdir -p "$OUT/new" "$OUT/old"
one() { # one TREE FILE OBJECT FLAGS...
	local C=$1/GeneralsMD/Code F=$2 O=$3; shift 3; local L=$C/Libraries/Source W=$C/Libraries/Source/WWVegas
	nice clang++ -c -O1 -g -std=c++17 -w -fexceptions -ffp-contract=off -fno-delete-null-pointer-checks -fms-extensions -fdelayed-template-parsing -ffunction-sections -fdata-sections \
		-D_snprintf=snprintf '-Dlocaltime_s(a,b)=localtime_r(b,a)' -DIG_DEBUG_STACKTRACE -DZ_PREFIX -D_RELEASE -DCLASSICPLUS_SEATS=100 -DZH_PLATFORM_POSIX=1 -DZH_PLATFORM_LINUX=1 -Dfar= -Dnear= "$@" \
		-I$UNTRACKED/GameEngine/Include -I$UNTRACKED/GameEngineDevice/Include -I$SYN/gen -I$SYN/stub -I$C/Libraries/Include/Platform/PosixD3D9 -I$UNTRACKED/Libraries/Include \
		-I$C/GameEngine/Include -I$C/GameEngine/Include/Precompiled -I$C/Libraries/Include -I$W -I$W/WWLib -I$L/GameSpy/include -I$L/GameSpy/include/gamespy -I$L/Compression \
		-I$W/WW3D2 -I$W/WWMath -I$W/WWDebug -I$W/WWSaveLoad -I$W/Wwutil -I$W/wwshade -I$W/WWAudio -I$C/GameEngineDevice/Include -I$C/Stubs -I$C/Main "$F" -o "$O"
}
g++ -std=c++17 -O1 -g -Wall -Wextra -fsanitize=address,undefined -I "$ROOT/GeneralsMD/Code/GameEngine/Include" "$HERE/seat_runs_test.cpp" -o "$OUT/seat_runs_test"
"$OUT/seat_runs_test"
NET=$ROOT/GeneralsMD/Code/GameEngine/Source/GameNetwork SYS=$ROOT/GeneralsMD/Code/GameEngine/Source/Common/System
for f in $SYS/AsciiString $SYS/UnicodeString $SYS/WideCharFns $NET/GameSpy/Thread/ThreadUtils $NET/GameDataMatch $NET/GameInfo $NET/LANGameInfo $NET/LANAPI $NET/LANAPICallbacks $NET/LANAPIhandlers; do
	one "$ROOT" $f.cpp "$OUT/new/$(basename $f).o"
done
one "$ROOT" "$HERE/lan_room_test.cpp" "$OUT/new/test.o" -Xclang -fno-access-control
clang++ -Wl,--gc-sections "$OUT"/new/*.o -o "$OUT/lan_room_new" -lpthread
"$OUT/lan_room_new" room
if [ -n "$1" ]; then
	T=$OUT/tree; mkdir -p "$T"
	git -C "$ROOT" archive "$1" GeneralsMD/Code/GameEngine/Include GeneralsMD/Code/GameEngine/Source/GameNetwork/GameInfo.cpp | tar x -C "$T"
	for d in Libraries GameEngineDevice Stubs Main; do ln -sfn "$ROOT/GeneralsMD/Code/$d" "$T/GeneralsMD/Code/$d"; done
	one "$T" "$T/GeneralsMD/Code/GameEngine/Source/GameNetwork/GameInfo.cpp" "$OUT/old/GameInfo.o"
	one "$T" "$HERE/lan_room_test.cpp" "$OUT/old/test.o" -Xclang -fno-access-control -DOLD_TREE
	clang++ -Wl,--gc-sections "$OUT"/old/*.o "$OUT"/new/{AsciiString,UnicodeString,WideCharFns,ThreadUtils}.o -o "$OUT/lan_room_old" -lpthread
	for p in old new; do "$OUT/lan_room_$p" write "$OUT/strings-$p.txt"; done
	cmp "$OUT/strings-old.txt" "$OUT/strings-new.txt" && echo "written the same: $(wc -l < "$OUT/strings-new.txt") strings"
	for s in "$OUT/strings-old.txt" $STRINGS; do
		for p in old new; do "$OUT/lan_room_$p" read "$s" > "$OUT/read-$p.txt"; done
		cmp "$OUT/read-old.txt" "$OUT/read-new.txt" && echo "read the same: $(wc -l < "$s") strings of $(basename "$s")"
	done
fi
