#!/bin/bash
# Instalador de todos los plugins Ware para Mac (.pkg): VST3, AU y apps independientes.
# Compila cada plugin del repo en universal (Apple Silicon + Intel) y arma el .pkg.
# Uso:  Installer/build_mac_pkg.sh [carpeta de JUCE 8.0.4]
# Para armar un instalador con solo algunos plugins:
#   WARE_PROJECTS="WareArmonia WareEspacio" WARE_PKG_TITLE="Ware Armonia y Espacio" Installer/build_mac_pkg.sh [JUCE]
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
REPO="$(dirname "$HERE")"
JUCE_DIR="${1:-$HOME/Plugins/ZeroLimiter/JUCE}"
CMAKE="$(command -v cmake || echo "$HOME/Plugins/ZeroLimiter/.tools/lib/python3.9/site-packages/cmake/data/bin/cmake")"
VERSION="1.1.0"
PKG_ID="${WARE_PKG_ID:-com.benja.wareplugins}"
WORK="$HERE/Output/mac-work"
TITLE="${WARE_PKG_TITLE:-Ware Plugins}"
OUT="$HERE/Output/$TITLE Installer.pkg"

read -r -a PROJECTS <<< "${WARE_PROJECTS:-WareLimiter WareVocalEQ WareMaster WareKey WareDelay WareReverb WareArmonia WareEspacio WareSpacer WarePCOut}"
NAMES=""
for target in "${PROJECTS[@]}"; do NAMES="$NAMES${NAMES:+, }${target#Ware}"; done

rm -rf "$WORK" && mkdir -p "$WORK/root/Library/Audio/Plug-Ins/VST3" "$WORK/root/Library/Audio/Plug-Ins/Components" "$WORK/root/Applications/Ware Plugins"

for target in "${PROJECTS[@]}"; do
    echo "Compilando $target (universal)..."
    [ -e "$REPO/$target/JUCE" ] || ln -s "$JUCE_DIR" "$REPO/$target/JUCE"
    "$CMAKE" -S "$REPO/$target" -B "$REPO/$target/build-mac" -DCMAKE_BUILD_TYPE=Release \
             -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64" -DCMAKE_OSX_DEPLOYMENT_TARGET=11.0 > /dev/null
    targets=("${target}_VST3" "${target}_AU")
    [ "$target" = WarePCOut ] || targets+=("${target}_Standalone")  # WarePCOut no tiene app independiente
    "$CMAKE" --build "$REPO/$target/build-mac" --target "${targets[@]}" -j8 > /dev/null

    rel="$REPO/$target/build-mac/${target}_artefacts/Release"
    archs="$(lipo -archs "$rel/VST3/"*.vst3/Contents/MacOS/*)"
    [[ "$archs" == *arm64* && "$archs" == *x86_64* ]] || { echo "$target no es universal ($archs)"; exit 1; }
    ditto "$rel/VST3/"*.vst3 "$WORK/root/Library/Audio/Plug-Ins/VST3/$(basename "$rel/VST3/"*.vst3)"
    ditto "$rel/AU/"*.component "$WORK/root/Library/Audio/Plug-Ins/Components/$(basename "$rel/AU/"*.component)"
    [ "$target" = WarePCOut ] || ditto "$rel/Standalone/"*.app "$WORK/root/Applications/Ware Plugins/$(basename "$rel/Standalone/"*.app)"
done

# Que el instalador no "persiga" copias viejas de los plugins en otras carpetas: siempre instala en su lugar.
pkgbuild --analyze --root "$WORK/root" "$WORK/components.plist" > /dev/null
python3 -c 'import plistlib, sys
p = sys.argv[1]
items = plistlib.load(open(p, "rb"))
for item in items:
    item["BundleIsRelocatable"] = False
plistlib.dump(items, open(p, "wb"))' "$WORK/components.plist"

pkgbuild --root "$WORK/root" --component-plist "$WORK/components.plist" --install-location / \
         --identifier "$PKG_ID" --version "$VERSION" "$WORK/WarePlugins.pkg" > /dev/null

cat > "$WORK/distribution.xml" <<XML
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>$TITLE</title>
    <welcome mime-type="text/plain"><![CDATA[Instala los plugins Ware ($NAMES) en VST3 y AU, y sus apps independientes en Aplicaciones > Ware Plugins.

Despues abre tu DAW y vuelve a escanear los plugins.]]></welcome>
    <options customize="never" require-scripts="false" hostArchitectures="arm64,x86_64"/>
    <domains enable_localSystem="true"/>
    <choices-outline><line choice="default"/></choices-outline>
    <choice id="default" title="$TITLE"><pkg-ref id="$PKG_ID"/></choice>
    <pkg-ref id="$PKG_ID" version="$VERSION">WarePlugins.pkg</pkg-ref>
</installer-gui-script>
XML

productbuild --distribution "$WORK/distribution.xml" --package-path "$WORK" "$OUT" > /dev/null
rm -rf "$WORK"
echo "Listo: $OUT"
