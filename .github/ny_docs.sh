# The guides and licences inside the macOS installers. Since 2026-12-22 a Mac download is the installer itself (a
# .pkg, no zip round it), so what used to lie beside it in the zip is installed. Sourced by Tools/make_installer.sh:
#   . "$ROOT/../.github/ny_docs.sh"
#   ny_docs_package <app> <version> <identifier> <out.pkg> <read-me> <licences> [<guide.pdf>...]
# It installs into NY_DOCS_DIR, where the "?" in each window looks for the guides (Libs/GuideButton):
#     <app> - Getting Started.pdf     <app> - Read Me.txt     Licences/<app> - Licences.txt
NY_DOCS_DIR="/Applications/NY Plug-ins"

ny_docs_package()
{
    local app="$1" version="$2" id="$3" out="$4" readme="$5" licences="$6" work guide
    shift 6
    work="$(mktemp -d)"
    mkdir -p "$work/root/Licences" "$work/scripts"
    cp "$readme" "$work/root/$app - Read Me.txt"
    cp "$licences" "$work/root/Licences/$app - Licences.txt"
    for guide in "$@"; do
        [[ -s "$guide" ]] || { echo "error: no guide $guide" >&2; return 1; }
        cp "$guide" "$work/root/"
    done
    xattr -cr "$work/root"
    chmod -R u=rwX,go=rX "$work/root"
    # (as /Applications itself: an administrator can move these to the Trash, or replace them, without a password)
    cat > "$work/scripts/postinstall" <<EOF
#!/bin/bash
chgrp -R admin "$NY_DOCS_DIR" && chmod -R g+w "$NY_DOCS_DIR"
exit 0
EOF
    chmod 755 "$work/scripts/postinstall"
    COPYFILE_DISABLE=1 pkgbuild --root "$work/root" --scripts "$work/scripts" --identifier "$id" --version "$version" \
             --install-location "$NY_DOCS_DIR" "$out" >/dev/null
    rm -rf "$work"
}

# For a build installed on this Mac without the installer (each app's install_local.sh): its guide, where the "?" looks.
#   ny_docs_local <app> <make_guide.sh> [its options...]
ny_docs_local()
{
    local app="$1" make="$2"; shift 2
    if mkdir -p "$NY_DOCS_DIR" 2>/dev/null && "$make" "$@" "$NY_DOCS_DIR/$app - Getting Started.pdf" >/dev/null; then
        echo "Installed: $NY_DOCS_DIR/$app - Getting Started.pdf"
    else
        echo "warning: no guide for $app in $NY_DOCS_DIR (the \"?\" opens the download page instead)" >&2
    fi
}
