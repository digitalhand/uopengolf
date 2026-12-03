#!/usr/bin/env bash
# Sign the packages attached to this release while the staging job holds its release lock.
set -euo pipefail

case "$TAG" in v[0-9]*) ;; *) echo "Expected a release tag." >&2; exit 1 ;; esac
if [[ "$(gh release view "$TAG" --json isDraft --jq .isDraft)" != true ]]; then
    echo "Signing is available only while a release is unpublished."
    exit 1
fi

package="UOpenGolf-${TAG#v}"
names=$(gh release view "$TAG" --json assets --jq '.assets[].name')
if ! grep -Fxq "$package-Linux-amd64.deb" <<< "$names"; then
    echo "Signing will run when the Linux packages arrive."
    exit 0
fi

: "${RELEASE_SIGNING_SUBKEY:?Set the release-signing environment secret}"
: "${RELEASE_SIGNING_PASSPHRASE:?Set the release-signing environment secret}"
umask 077
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
cd "$work"
export GNUPGHOME="$work/gnupg"
mkdir -m 700 "$GNUPGHOME"
gh release download "$TAG" --pattern "$package-*"
for file in "$package-Linux-amd64.deb" "$package-Linux-x86_64.rpm" "$package-Linux-x64.tar.gz"; do
    test -s "$file"
done
for file in "$package-Linux-amd64.deb" "$package-Linux-x86_64.rpm" "$package-Linux-x64.tar.gz"; do
    sha256sum -- "$file" >> SHA256SUMS
    read -r digest name < "$file.sha256"
    [[ "$name" == "$file" && "${digest,,}  $file" == "$(tail -n 1 SHA256SUMS)" ]]
done

gpg --batch --import <<< "$RELEASE_SIGNING_SUBKEY"
unset RELEASE_SIGNING_SUBKEY
gpg --batch --pinentry-mode loopback --passphrase-fd 0 --armor --detach-sign \
    --local-user 4B898D0D17153A4E15F14B6F2548F3B1E1C16B5D --output SHA256SUMS.asc SHA256SUMS <<< "$RELEASE_SIGNING_PASSPHRASE"
unset RELEASE_SIGNING_PASSPHRASE
gpg --batch --dearmor --output release.gpg "$GITHUB_WORKSPACE/Assets/Installer/release-signing-key.asc"
gpgv --keyring "$work/release.gpg" SHA256SUMS.asc SHA256SUMS
gh release upload "$TAG" SHA256SUMS SHA256SUMS.asc --clobber
mkdir published-files
gh release download "$TAG" --pattern 'SHA256SUMS*' --dir published-files
cmp SHA256SUMS published-files/SHA256SUMS
cmp SHA256SUMS.asc published-files/SHA256SUMS.asc
