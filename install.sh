#!/bin/sh
# install.sh: puts the latest Plumelet in ~/.local/bin. Again: updates it.
#
#   curl -fsSL https://raw.githubusercontent.com/guilbep/plumelet/main/install.sh | sh
#
# It changes that one file and needs no sudo. To have it elsewhere, or another
# version, put this after the `|`:
#
#   PLUMELET_DIR=/usr/local/bin PLUMELET_VERSION=0.1.3 sh
set -eu

stop() { echo "plumelet: $1" >&2; exit 1; }

main() { # all of it is here, so that half a download does nothing
  case "$(uname -s) $(uname -m)" in
    "Linux x86_64" | "Linux amd64") name=linux-x64 ;;
    "Linux aarch64" | "Linux arm64") name=linux-arm64 ;;
    "Darwin arm64") name=macos-arm64 ;;
    "Darwin x86_64")
      # A terminal that runs for Intel on a Mac with an Apple chip says this too
      [ "$(sysctl -n sysctl.proc_translated 2> /dev/null || true)" = 1 ] || stop "there is no program for Macs with an Intel chip. With a C compiler, ./build.sh in the repository makes one"
      name=macos-arm64
      ;;
    *) stop "there is no program for $(uname -s) on $(uname -m), only for Linux and macOS" ;;
  esac
  for need in curl tar; do command -v "$need" > /dev/null || stop "this needs $need"; done

  releases=https://github.com/guilbep/plumelet/releases
  if [ -n "${PLUMELET_VERSION:-}" ]; then from="$releases/download/v${PLUMELET_VERSION#v}"; else from="$releases/latest/download"; fi
  from=${PLUMELET_FROM:-$from} # for the tests
  file="plumelet-$name.tar.gz"
  folder=${PLUMELET_DIR:-$HOME/.local/bin}

  work=$(mktemp -d)
  trap 'rm -r "$work"' EXIT
  curl -fsSL -o "$work/$file" "$from/$file" || stop "$from/$file cannot be downloaded"
  curl -fsSL -o "$work/SHA256SUMS" "$from/SHA256SUMS" || stop "$from/SHA256SUMS cannot be downloaded"
  (
    cd "$work"
    grep " $file\$" SHA256SUMS > wanted || stop "SHA256SUMS does not have $file"
    if command -v sha256sum > /dev/null; then sha256sum -c wanted; else shasum -a 256 -c wanted; fi > /dev/null 2>&1
  ) || stop "the download is not what was released (its checksum is another one). Nothing was changed"
  tar xzf "$work/$file" -C "$work" plumelet
  version=$("$work/plumelet" --version) || stop "the program does not run on this machine. Nothing was changed"

  mkdir -p "$folder" 2> /dev/null && [ -w "$folder" ] || stop "$folder cannot be written to: choose another one with PLUMELET_DIR"
  # Under another name first: the old one may be running
  cp "$work/plumelet" "$folder/.plumelet.new"
  chmod 755 "$folder/.plumelet.new"
  mv -f "$folder/.plumelet.new" "$folder/plumelet"
  echo "Plumelet $version is in $folder"

  case ":$PATH:" in
    *":$folder:"*)
      found=$(command -v plumelet || true)
      if [ -n "$found" ] && [ "$found" != "$folder/plumelet" ]; then echo "But \`plumelet\` runs another one, which comes first: $found"; fi
      echo "Start with: plumelet new my-site"
      ;;
    *)
      case "${SHELL:-}" in
        */zsh) start="~/.zshrc" ;;
        */bash) start="~/.bashrc" ;;
        *) start= ;;
      esac
      echo
      if [ "${SHELL##*/}" = fish ]; then
        echo "Your terminal does not look there yet. Run this once:"
        echo "  fish_add_path \"$folder\""
      else
        echo "Your terminal does not look there yet. Add this line to ${start:-the file your shell starts with}, and open a new terminal:"
        echo "  export PATH=\"$folder:\$PATH\""
      fi
      ;;
  esac
}

main
