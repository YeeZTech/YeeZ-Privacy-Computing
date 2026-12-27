#!/usr/bin/env bash
set -euo pipefail

usage() {
  cat <<'EOF'
Usage:
  sign_parser_registry.sh genkey <private_key.pem> <public_key.pem>
  sign_parser_registry.sh sign   <private_key.pem> <fragment.json|registry_dir>
  sign_parser_registry.sh verify <public_key.pem>  <fragment.json|registry_dir>

Signs or verifies Fidelius parser registry JSON fragments using detached
SHA-256 signatures (<fragment>.json.sig) with OpenSSL ECDSA/RSA keys.
EOF
}

if [ "$#" -lt 3 ]; then
  usage >&2
  exit 2
fi

cmd="$1"
key_file="$2"
target="$3"

case "$cmd" in
  genkey)
    pub_file="$target"
    mkdir -p "$(dirname "$key_file")" "$(dirname "$pub_file")"
    umask 077
    openssl ecparam -name prime256v1 -genkey -noout -out "$key_file"
    chmod 600 "$key_file"
    openssl pkey -in "$key_file" -pubout -out "$pub_file"
    chmod 644 "$pub_file"
    echo "Generated parser registry signing keypair: $key_file / $pub_file"
    ;;
  sign)
    if [ ! -f "$key_file" ]; then
      echo "Signing key not found: $key_file" >&2
      exit 1
    fi
    sign_one() {
      local f="$1"
      local tmp="${f}.sig.tmp.$$"
      openssl dgst -sha256 -sign "$key_file" -out "$tmp" "$f"
      chmod 644 "$tmp"
      mv -f "$tmp" "${f}.sig"
    }
    if [ -d "$target" ]; then
      shopt -s nullglob
      count=0
      for f in "$target"/*.json; do
        sign_one "$f"
        count=$((count + 1))
      done
      echo "Signed ${count} registry fragment(s) in $target"
    elif [ -f "$target" ]; then
      sign_one "$target"
      echo "Signed $target -> ${target}.sig"
    else
      echo "Target not found: $target" >&2
      exit 1
    fi
    ;;
  verify)
    if [ ! -f "$key_file" ]; then
      echo "Public key not found: $key_file" >&2
      exit 1
    fi
    verify_one() {
      local f="$1"
      local sig="${f}.sig"
      if [ ! -f "$sig" ]; then
        echo "Missing signature file: $sig" >&2
        exit 1
      fi
      openssl dgst -sha256 -verify "$key_file" -signature "$sig" "$f" >/dev/null
    }
    if [ -d "$target" ]; then
      shopt -s nullglob
      count=0
      for f in "$target"/*.json; do
        verify_one "$f"
        count=$((count + 1))
      done
      echo "Verified ${count} registry fragment(s) in $target"
    elif [ -f "$target" ]; then
      verify_one "$target"
      echo "Verified $target"
    else
      echo "Target not found: $target" >&2
      exit 1
    fi
    ;;
  *)
    usage >&2
    exit 2
    ;;
esac
