#!/bin/bash -e
#
# Completes the application bundle made by macdeployqt, so that it needs
# nothing from Homebrew (https://github.com/LibreCAD/LibreCAD/issues/3355):
#
# - macdeployqt resolves a Homebrew library's "@loader_path/../lib" rpath
#   against the copy inside the bundle, so it leaves out that library's own
#   @rpath dependencies (libbrotlicommon, libsharpyuv), and still exits 0;
# - it does not process ttf2lff, which stays linked to Homebrew's FreeType.
#
# Missing libraries are copied into Contents/Frameworks and changed files are
# signed again. Fails if anything in the bundle still loads a file that is
# neither inside the bundle nor part of macOS.
#
# usage: bundle-osx-libs.sh <App.app> [codesign identity]
# With an identity, the bundle is also sealed again and verified.

app=${1%/}
identity=$2
frameworks=$app/Contents/Frameworks

if [[ ! -d $app/Contents/MacOS ]]; then
    echo "usage: $0 <App.app> [codesign identity]" >&2
    exit 2
fi

macho_files() {
    find "$app/Contents" -type f -print0 | xargs -0 file -0 |
        while IFS= read -r -d '' path && IFS= read -r kind; do
            # for a universal binary, file adds a line per architecture
            if [[ $kind == *Mach-O* && -f $path ]]; then printf '%s\n' "$path"; fi
        done
}

# what a Mach-O file loads, without its own install name
dependencies() {
    local id
    id=$(otool -D "$1" | sed 1d)
    otool -L "$1" | awk '/^\t/ { print $1 }' | grep -vxF -- "$id" || true
}

sign() {
    codesign --force --sign "${identity:--}" "$1"
}

# a library as installed by Homebrew: linked formulae first, then keg-only ones
homebrew_library() {
    local prefix candidate
    prefix=$(brew --prefix)
    for candidate in "$prefix/lib/$1" "$prefix"/opt/*/lib/"$1"; do
        if [[ -f $candidate ]]; then
            printf '%s\n' "$candidate"
            return
        fi
    done
    echo "bundle-osx-libs: $1 is not installed under $prefix" >&2
    return 1
}

bundle_library() {
    local name=${1##*/}
    echo "bundle-osx-libs: adding $1"
    cp -L "$1" "$frameworks/$name"
    chmod u+w "$frameworks/$name"
    install_name_tool -id "@executable_path/../Frameworks/$name" "$frameworks/$name"
    sign "$frameworks/$name"
}

# A copied library has dependencies of its own, so repeat until nothing is added.
added=1
while (( added )); do
    added=0
    while IFS= read -r file; do
        changed=0
        while IFS= read -r dependency; do
            case $dependency in
                /System/* | /usr/lib/*)
                    ;;
                @rpath/*.dylib)
                    # found through the executables' rpath to Contents/Frameworks
                    if [[ ! -e $frameworks/${dependency#@rpath/} ]]; then
                        library=$(homebrew_library "${dependency#@rpath/}")
                        bundle_library "$library"
                        added=1
                    fi
                    ;;
                /*.dylib)
                    if [[ ! -e $frameworks/${dependency##*/} ]]; then
                        bundle_library "$dependency"
                        added=1
                    fi
                    install_name_tool -change "$dependency" \
                        "@executable_path/../Frameworks/${dependency##*/}" "$file"
                    changed=1
                    ;;
            esac
        done < <(dependencies "$file")
        if (( changed )); then sign "$file"; fi
    done < <(macho_files)
done

# Everything the bundle loads must now be part of macOS or inside the bundle.
checked=0
missing=0
while IFS= read -r file; do
    checked=$((checked + 1))
    while IFS= read -r dependency; do
        case $dependency in
            /System/* | /usr/lib/*) continue ;;
            @executable_path/*) target=$app/Contents/MacOS/${dependency#@executable_path/} ;;
            @loader_path/*) target=${file%/*}/${dependency#@loader_path/} ;;
            @rpath/*) target=$frameworks/${dependency#@rpath/} ;;
            *) target= ;;
        esac
        if [[ -z $target || ! -e $target ]]; then
            echo "bundle-osx-libs: $file loads $dependency, which is not in the bundle" >&2
            missing=1
        fi
    done < <(dependencies "$file")
done < <(macho_files)
if (( missing || ! checked )); then
    echo "bundle-osx-libs: $app is not self-contained ($checked Mach-O files checked)" >&2
    exit 1
fi
echo "bundle-osx-libs: $checked Mach-O files, all dependencies are in the bundle"

if [[ $identity ]]; then
    sign "$app"
    codesign --verify --deep --strict "$app"
fi
