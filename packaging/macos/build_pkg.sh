#!/bin/bash
# Builds the Mac installer (.pkg) from the folder the Mac download is made of: every VST3, AU and app in it becomes a
# choice in the installer.
#   packaging/macos/build_pkg.sh <folder with the bundles> <output .pkg> [version]
# Without a version given it comes from VERSION (if there) or the project() line in CMakeLists.txt.
#
# Where it installs: "for all users" puts the plugins in /Library/Audio/Plug-Ins/{VST3,Components} and the app in
# /Applications; "only for me" puts them in the same folders in the home folder (~/Library/..., ~/Applications).
# Files that the Installer puts in place carry no quarantine flag, so no xattr in the Terminal is needed.
#
# Signing (optional): CODESIGN_IDENTITY signs the bundles (default "-", ad hoc, as the zip has them);
# INSTALLER_IDENTITY ("Developer ID Installer: ...") signs the .pkg. Without it the .pkg is unsigned.
#
# Based on the installer Adrian Dantas (github.com/adriandantas) wrote for HYDRATE.
set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"
src="$1"
out="$2"
version="${3:-}"
[ -n "$version" ] || [ ! -f "$root/VERSION" ] || version=$(tr -d ' \r\n' < "$root/VERSION")
[ -n "$version" ] || [ ! -f "$root/CMakeLists.txt" ] || version=$(sed -n 's/^project([A-Za-z0-9_]* VERSION \([0-9.]*\).*/\1/p' "$root/CMakeLists.txt" | head -1)
[ -n "$version" ] || { echo "no version found" >&2; exit 1; }

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/pkgs" "$work/resources"

product=""
choices=""
refs=""
# one component package per bundle: <kind> <bundle> <install location> <choice title> <description>
component() {
    local id="$1" bundle="$2" dest="$3" title="$4" desc="$5" name base pid
    name="$(basename "$bundle")"
    base="${name%.*}"
    [ -n "$product" ] || product="$base"
    pid="com.alanmarcero.$(echo "$base" | tr -cd 'A-Za-z0-9' | tr 'A-Z' 'a-z').pkg.$id"

    mkdir -p "$work/root-$id" "$work/scripts-$id"
    ditto "$bundle" "$work/root-$id/$name"
    # no extended attributes in the payload: the Installer would put them back, a quarantine flag too
    xattr -cr "$work/root-$id/$name"
    codesign --force --deep -s "${CODESIGN_IDENTITY:--}" "$work/root-$id/$name"

    # an older copy is taken away first, so no file of it stays inside the new bundle
    cat > "$work/scripts-$id/preinstall" <<EOF
#!/bin/sh
[ -n "\$2" ] && [ -d "\$2/$name" ] && rm -rf "\$2/$name"
exit 0
EOF
    # a new AU shows up in the hosts without a restart of the Mac
    if [ "$id" = au ]; then
        printf '#!/bin/sh\nkillall -9 AudioComponentRegistrar 2>/dev/null\nexit 0\n' > "$work/scripts-$id/postinstall"
    fi
    chmod +x "$work/scripts-$id"/*

    # not relocatable: the Installer must not "upgrade" a copy of the bundle it finds somewhere else on the disk
    pkgbuild --analyze --root "$work/root-$id" "$work/$id.plist" >/dev/null
    plutil -replace 0.BundleIsRelocatable -bool NO "$work/$id.plist"

    pkgbuild --quiet --root "$work/root-$id" --component-plist "$work/$id.plist" \
        --identifier "$pid" --version "$version" \
        --install-location "$dest" --scripts "$work/scripts-$id" "$work/pkgs/$id.pkg"

    choices="$choices    <line choice=\"$id\"/>
"
    refs="$refs    <choice id=\"$id\" title=\"$title\" description=\"$desc\">
        <pkg-ref id=\"$pid\"/>
    </choice>
    <pkg-ref id=\"$pid\" version=\"$version\" onConclusion=\"none\">$id.pkg</pkg-ref>
"
}

shopt -s nullglob
n=0
for b in "$src"/*.vst3; do
    component vst3 "$b" /Library/Audio/Plug-Ins/VST3 "VST3 plugin" \
        "$(basename "$b"), for Ableton Live, Cubase, Bitwig, Reaper, FL Studio and other VST3 hosts."
    n=$((n + 1))
done
for b in "$src"/*.component; do
    component au "$b" /Library/Audio/Plug-Ins/Components "Audio Unit" \
        "$(basename "$b"), for Logic Pro, GarageBand, MainStage and other AU hosts."
    n=$((n + 1))
done
for b in "$src"/*.clap; do
    component clap "$b" /Library/Audio/Plug-Ins/CLAP "CLAP plugin" \
        "$(basename "$b"), for Bitwig Studio, Reaper and other CLAP hosts."
    n=$((n + 1))
done
for b in "$src"/*.app; do
    component app "$b" /Applications "App" "$(basename "$b"), runs on its own, without a DAW."
    n=$((n + 1))
done
[ "$n" -gt 0 ] || { echo "no .vst3, .component, .clap or .app in $src" >&2; exit 1; }
next="Start your DAW, or let it scan its plugins again."
compgen -G "$src/*.vst3" >/dev/null || compgen -G "$src/*.component" >/dev/null || compgen -G "$src/*.clap" >/dev/null || next="You find it in Applications."

cat > "$work/resources/welcome.html" <<EOF
<!DOCTYPE html>
<html><head><meta charset="utf-8"></head>
<body style="font-family: -apple-system, Helvetica, sans-serif; font-size: 13px;">
<h2>$product $version</h2>
<p>This installs $product by Alan Marcero (built on FAKE5 by swtdr34mz). Under <b>Customize</b> you can choose which parts to install.</p>
<p>No Terminal step is needed: macOS loads what this installer puts in place as it is.</p>
<p>An older version is replaced. Your own patches and settings are kept.</p>
</body></html>
EOF
cat > "$work/resources/conclusion.html" <<EOF
<!DOCTYPE html>
<html><head><meta charset="utf-8"></head>
<body style="font-family: -apple-system, Helvetica, sans-serif; font-size: 13px;">
<h2>$product is installed</h2>
<p>$next</p>
</body></html>
EOF
license=""
if [ -f "$root/LICENSE" ]; then
    cp "$root/LICENSE" "$work/resources/LICENSE.txt"
    license='    <license file="LICENSE.txt" mime-type="text/plain"/>'
fi

cat > "$work/distribution.xml" <<EOF
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>$product $version</title>
    <organization>com.alanmarcero</organization>
    <welcome file="welcome.html" mime-type="text/html"/>
$license
    <conclusion file="conclusion.html" mime-type="text/html"/>
    <options customize="allow" require-scripts="false" hostArchitectures="arm64,x86_64"/>
    <domains enable_anywhere="false" enable_currentUserHome="true" enable_localSystem="true"/>
    <volume-check>
        <allowed-os-versions>
            <os-version min="10.13"/>
        </allowed-os-versions>
    </volume-check>
    <choices-outline>
$choices    </choices-outline>
$refs</installer-gui-script>
EOF

sign=()
[ -n "${INSTALLER_IDENTITY:-}" ] && sign=(--sign "$INSTALLER_IDENTITY")
productbuild --distribution "$work/distribution.xml" --package-path "$work/pkgs" \
    --resources "$work/resources" --version "$version" ${sign[@]+"${sign[@]}"} "$out"
pkgutil --payload-files "$out" | grep -E '\.(vst3|component|app)$' || true
echo "$out ($product $version)"
