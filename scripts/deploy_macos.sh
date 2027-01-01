#!/usr/bin/env bash
set -euo pipefail

deploy_tool="$1"
bundle_dir="$(cd "$2" && pwd)"
qml_dir="${3:-$(cd "$(dirname "$0")/../src/app/UI" && pwd)}"
gui_qml_dir="$(cd "$(dirname "$0")/../src/libs/GUI/Utils" && pwd)"

# Only private FFmpeg libraries should be staged in Frameworks on a clean build.
# A previous attempt may have left Qt or runtime resources behind.
contents="$bundle_dir/Contents"
frameworks=("$contents"/Frameworks/*)
arguments=("$bundle_dir" -verbose=1)
deploy_path="$PATH"
if [[ "${4:-}" == --clean-ci && ${#frameworks[@]} == 1 &&
      "${frameworks[0]}" == "$contents/Frameworks/ffmpeg-builds" &&
      ! -e "$contents/Resources/runtime" && ! -e "$contents/Resources/qt.conf" &&
      ! -e "$contents/Resources/qml" && ! -e "$contents/_CodeSignature" ]]; then
    # Resolve Xcode's tool directory once for macdeployqt's many subprocesses.
    if otool="$(xcrun --find otool)" && [[ -x "$otool" ]]; then
        echo "Using Xcode tools from ${otool%/*} for the fresh CI bundle"
        deploy_path="${otool%/*}:$PATH"
    fi
else
    arguments+=(-always-overwrite)
fi

# Plugin manifests and models must be sealed as resources, not nested code.
# Relative links preserve the layout expected by third-party plugin loaders.
while IFS= read -r -d '' resource; do
    if [[ "$(file -b "$resource")" == *Mach-O* ]]; then
        continue
    fi
    relative_path="${resource#"$contents/"}"
    destination="$contents/Resources/runtime/$relative_path"
    mkdir -p "$(dirname "$destination")"
    mv "$resource" "$destination"
    link_target="Resources/runtime/$relative_path"
    remaining="$relative_path"
    while [[ "$remaining" == */* ]]; do
        link_target="../$link_target"
        remaining="${remaining#*/}"
    done
    ln -s "$link_target" "$resource"
done < <(find "$contents/MacOS" "$contents/PlugIns" -type f -print0)

arguments+=("-qmldir=$qml_dir" "-qmldir=$gui_qml_dir")
# Explicit plugin binaries make Qt use loader-relative dependency paths.
while IFS= read -r -d '' library; do
    arguments+=("-executable=$library")
done < <(find "$contents/PlugIns" -type f \( -name '*.dylib' -o -name '*.so' \) -print0)

started=$SECONDS
PATH="$deploy_path" "$deploy_tool" "${arguments[@]}"
echo "macdeployqt completed in $((SECONDS - started)) seconds"
codesign --verify --deep --strict "$bundle_dir"
