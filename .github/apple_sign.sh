# Apple signing for the macOS installers. Sourced by each app's Tools/make_installer.sh:
#   . "$ROOT/../.github/apple_sign.sh"
#   ny_sign_bundle <bundle> [<entitlement>...]     signs a plug-in or app, then verifies it strictly. An app that records needs
#                                       com.apple.security.device.audio-input (.camera), one that loads other makers'
#                                       plug-ins com.apple.security.cs.disable-library-validation: without them a signed
#                                       app gets silence, or refuses the plug-ins
#   productbuild ... ${NY_PKG_SIGN[@]+"${NY_PKG_SIGN[@]}"} <pkg>        signs the package
#   ny_notarize <pkg>                   Apple's check, its ticket stapled to the package, then macOS's own check
#   NY_SIGNED                           1 when all of this is on, else empty (for the read-me's text)
#
# On when this Mac's keychain holds both Developer ID certificates and the notarytool profile "NY-Notary"; otherwise
# (other people's Macs) everything is as before: ad hoc signatures, an unsigned package. NY_UNSIGNED=1 turns it
# off for one run (a quick local build: Apple's check takes about a minute and needs the network).
NY_SIGNED=""; NY_APP_ID=""; NY_PKG_SIGN=()
NY_NOTARY_PROFILE="${NY_NOTARY_PROFILE:-NY-Notary}"
if [[ -z "${NY_UNSIGNED:-}" ]]; then
    ny_ids="$(security find-identity -v 2>/dev/null || true)"
    NY_APP_ID="$(sed -n 's/.*"\(Developer ID Application: [^"]*\)".*/\1/p' <<< "$ny_ids" | head -1)"
    ny_pkg_id="$(sed -n 's/.*"\(Developer ID Installer: [^"]*\)".*/\1/p' <<< "$ny_ids" | head -1)"
    if [[ -n "$NY_APP_ID" && -n "$ny_pkg_id" ]]; then
        # (certificates but no working Apple login: stop, rather than quietly make an unsigned installer)
        xcrun notarytool history --keychain-profile "$NY_NOTARY_PROFILE" >/dev/null 2>&1 \
            || { echo "error: the notarytool profile $NY_NOTARY_PROFILE can't be read. Is this Mac's screen locked (macOS gives it out only" \
                      "while unlocked), or is there no network? NY_UNSIGNED=1 builds without signing" >&2; exit 1; }
        NY_SIGNED=1; NY_PKG_SIGN=(--sign "$ny_pkg_id" --timestamp)
    fi
fi

ny_sign_bundle()
{
    local bundle="$1" plist="" key
    shift
    if [[ -n "$NY_SIGNED" && $# -gt 0 ]]; then
        plist="$(mktemp)"
        { echo '<?xml version="1.0" encoding="UTF-8"?><plist version="1.0"><dict>'
          for key in "$@"; do echo "<key>$key</key><true/>"; done
          echo '</dict></plist>'; } > "$plist"
    fi
    if [[ -n "$NY_SIGNED" ]]; then
        codesign --force --options runtime --timestamp ${plist:+--entitlements "$plist"} --sign "$NY_APP_ID" "$bundle"
    else codesign --force --sign - --timestamp=none "$bundle"; fi
    [[ -z "$plist" ]] || rm -f "$plist"
    codesign --verify --deep --strict "$bundle"
}

ny_notarize()
{
    [[ -n "$NY_SIGNED" ]] || return 0
    local out id
    out="$(xcrun notarytool submit "$1" --keychain-profile "$NY_NOTARY_PROFILE" --wait 2>&1)" || { echo "$out" >&2; return 1; }
    if ! grep -q 'status: Accepted' <<< "$out"; then
        echo "$out" >&2
        id="$(sed -n 's/^ *id: //p' <<< "$out" | head -1)"
        [[ -z "$id" ]] || xcrun notarytool log "$id" --keychain-profile "$NY_NOTARY_PROFILE" >&2
        echo "error: Apple didn't accept $(basename "$1")" >&2; return 1
    fi
    xcrun stapler staple "$1" >/dev/null
    spctl --assess --type install "$1"
    echo "Signed, and accepted by Apple: $(basename "$1")"
}
