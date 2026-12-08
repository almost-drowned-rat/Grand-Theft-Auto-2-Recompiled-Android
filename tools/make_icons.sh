#!/bin/sh
# All icon files from assets/icon_source.png (448x448: the icon by ThirThee - GitHub issue Android #11, 2026-12-06,
# its Android-style version with a black rounded frame from Android #13, 2026-12-06, the one for every platform since
# 2026-12-08; used with his permission, credited in the README) with ImageMagick: Windows .ico (16..256), Linux PNGs,
# Android mipmaps + the adaptive icon's foreground and background colour. The foreground holds the picture at 280 of
# 432 px in the middle: a launcher shows only the middle 72 of the 108 dp (and masks a circle into the middle 66 dp),
# so the whole picture, RECOMP included, stays inside it (Android #13: edge to edge it was cut off).
set -eu
here=$(cd "$(dirname "$0")/.." && pwd)
src=$here/assets/icon_source.png
out=$here/assets
r() { magick "$src" -filter Lanczos -resize "$1x$1" "$2"; }
for n in 16 32 48 64 128 256 512; do r $n "$out/icon_$n.png"; done
# the Linux launcher's window icon (launcher/CMakeLists.txt GTA2_LAUNCHER_ICON): 64x64, 32-bit with alpha
magick "$out/icon_64.png" -define bmp:format=bmp4 -type TrueColorAlpha "$out/icon_64.bmp"
magick "$out/icon_16.png" "$out/icon_32.png" "$out/icon_48.png" "$out/icon_64.png" "$out/icon_128.png" \
       "$out/icon_256.png" "$out/icon.ico"
a=$out/android
for d in mdpi:48 hdpi:72 xhdpi:96 xxhdpi:144 xxxhdpi:192; do
    mkdir -p "$a/mipmap-${d%%:*}"
    r "${d##*:}" "$a/mipmap-${d%%:*}/ic_launcher.png"
done
# adaptive icon: the framed picture inside the safe zone on a black background (Android #13)
mkdir -p "$a/drawable-nodpi" "$a/mipmap-anydpi-v26" "$a/values"
magick "$src" -filter Lanczos -resize 280x280 -background none -gravity center -extent 432x432 \
       "$a/drawable-nodpi/ic_launcher_fg.png"
cat > "$a/mipmap-anydpi-v26/ic_launcher.xml" <<X
<?xml version="1.0" encoding="utf-8"?>
<adaptive-icon xmlns:android="http://schemas.android.com/apk/res/android">
    <background android:drawable="@color/ic_launcher_bg"/>
    <foreground android:drawable="@drawable/ic_launcher_fg"/>
</adaptive-icon>
X
cat > "$a/values/colors.xml" <<X
<?xml version="1.0" encoding="utf-8"?>
<resources><color name="ic_launcher_bg">#000000</color></resources>
X
echo "icons in $out"
