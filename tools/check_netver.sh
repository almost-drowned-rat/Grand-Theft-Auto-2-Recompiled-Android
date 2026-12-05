#!/bin/sh
# Network version check before a release (maintainer 2026-12-05: "network version instead of the build id").
#
# Builds play together when their GTA2_MP_PROTO (src/gta2_mp.h) is equal. It has to be raised whenever the world
# can differ between two builds. This script compares the last release tag with HEAD: if files that can change the
# world changed but GTA2_MP_PROTO did not, it stops (exit 1) and lists them.
#
#   sh tools/check_netver.sh                        last v* tag .. HEAD
#   sh tools/check_netver.sh --since v1.2.1         a given base
#   sh tools/check_netver.sh --winrecomp-base <c>   also the toolkit (../winrecomp) since its commit <c>
#   sh tools/check_netver.sh --ok "<why>"           pass anyway (the changes checked: nothing reaches the world)
set -eu
here=$(cd "$(dirname "$0")/.." && pwd)
since="" wbase="" ok=""
while [ $# -gt 0 ]; do
    case "$1" in
    --since) since="$2"; shift 2 ;;
    --winrecomp-base) wbase="$2"; shift 2 ;;
    --ok) ok="$2"; shift 2 ;;
    *) echo "unknown argument $1" >&2; exit 2 ;;
    esac
done
cd "$here"
[ -n "$since" ] || since=$(git describe --tags --abbrev=0 --match 'v*' 2>/dev/null || true)
if [ -z "$since" ]; then
    echo "netver: no release tag to compare with - nothing to check"
    exit 0
fi

proto_at() { git show "$1:src/gta2_mp.h" 2>/dev/null | sed -n 's/^#define GTA2_MP_PROTO \([0-9]*\).*/\1/p'; }
old=$(proto_at "$since"); new=$(sed -n 's/^#define GTA2_MP_PROTO \([0-9]*\).*/\1/p' src/gta2_mp.h)
if [ -z "$old" ]; then
    echo "netver: $since has no GTA2_MP_PROTO (before the network version) - nothing to compare, now $new"
    exit 0
fi
if [ "$new" != "$old" ]; then
    echo "netver: GTA2_MP_PROTO $old -> $new since $since - OK"
    exit 0
fi

# what can change the world (keep in step with the comment at GTA2_MP_PROTO in src/gta2_mp.h)
world="config src/gta2_manual.c src/gta2_gameplay.c src/gta2_state.c src/gta2_mp.c src/gta2_feel.c
       src/gta2_carfire.c src/gta2_options.c"
changed=$(git diff --name-only "$since" HEAD -- $world; git diff --name-only HEAD -- $world)
wchanged=""
if [ -n "$wbase" ]; then
    wchanged=$(cd ../winrecomp && git diff --name-only "$wbase" HEAD -- runtime/src/win32/dplay.c \
        runtime/src/platform/wr_net.c runtime/src/platform/wr_net.h tools/recomp tools/disasm tools/abi_analysis \
        | sed 's#^#winrecomp/#')
fi
all=$(printf '%s\n%s\n' "$changed" "$wchanged" | sed '/^$/d' | sort -u)
if [ -z "$all" ]; then
    echo "netver: GTA2_MP_PROTO $new, nothing world-relevant changed since $since - OK"
    exit 0
fi
echo "netver: GTA2_MP_PROTO is still $new as in $since, but these can change the world:"
echo "$all" | sed 's/^/  /'
if [ -n "$ok" ]; then
    echo "netver: passed by hand: $ok"
    exit 0
fi
echo "netver: raise GTA2_MP_PROTO in src/gta2_mp.h, or run again with --ok \"<why nothing reaches the world>\""
exit 1
