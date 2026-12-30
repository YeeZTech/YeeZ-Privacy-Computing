#!/usr/bin/env bash
set -euo pipefail

usage() {
  cat <<'EOF'
Usage:
  sign_parser_registry.sh genkey <private_key.pem> <public_key.pem> [ecdsa|ed25519]
  sign_parser_registry.sh sign   <private_key.pem> <fragment.json|registry_dir>
  sign_parser_registry.sh verify <public_key.pem>  <fragment.json|registry_dir>

Signs or verifies Fidelius parser registry JSON fragments using detached
signatures (<fragment>.json.sig) with OpenSSL ECDSA/RSA (SHA-256) or
Ed25519/Ed448 keys.
EOF
}

if [ "$#" -lt 3 ]; then
  usage >&2
  exit 2
fi

cmd="$1"
key_file="$2"
target="$3"

require_regular_non_symlink() {
  local path="$1"
  local label="$2"
  if [ -L "$path" ]; then
    echo "Refusing symlink for ${label}: $path" >&2
    exit 1
  fi
  if [ ! -f "$path" ]; then
    echo "${label} not found or not a regular file: $path" >&2
    exit 1
  fi
}

is_eddsa_key() {
  local path="$1"
  local is_pub="$2"
  local text
  if [ "$is_pub" = "pub" ]; then
    text="$(openssl pkey -pubin -in "$path" -text -noout 2>/dev/null || true)"
  else
    text="$(openssl pkey -in "$path" -text -noout 2>/dev/null || true)"
  fi
  case "$text" in
    *ED25519*|*ED448*) return 0 ;;
    *) return 1 ;;
  esac
}

openssl_has_rawin() {
  openssl pkeyutl -help 2>&1 | grep -q -- '-rawin'
}

eddsa_libcrypto_op() {
  # Fallback for OpenSSL 1.1.1 where libcrypto supports Ed25519/Ed448 via
  # EVP_DigestSign/EVP_DigestVerify(md=NULL) but pkeyutl lacks -rawin.
  python3 - "$@" <<'PY'
import ctypes, ctypes.util, sys

mode, key_path, data_path, sig_path = sys.argv[1:5]
lib_name = ctypes.util.find_library("crypto") or "libcrypto.so.1.1"
lib = ctypes.CDLL(lib_name)

lib.BIO_new_mem_buf.argtypes = [ctypes.c_void_p, ctypes.c_int]
lib.BIO_new_mem_buf.restype = ctypes.c_void_p
lib.BIO_free.argtypes = [ctypes.c_void_p]
lib.PEM_read_bio_PrivateKey.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p]
lib.PEM_read_bio_PrivateKey.restype = ctypes.c_void_p
lib.PEM_read_bio_PUBKEY.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p]
lib.PEM_read_bio_PUBKEY.restype = ctypes.c_void_p
lib.EVP_PKEY_free.argtypes = [ctypes.c_void_p]
lib.EVP_MD_CTX_new.restype = ctypes.c_void_p
lib.EVP_MD_CTX_free.argtypes = [ctypes.c_void_p]
lib.EVP_DigestSignInit.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p]
lib.EVP_DigestSignInit.restype = ctypes.c_int
lib.EVP_DigestSign.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.POINTER(ctypes.c_size_t), ctypes.c_void_p, ctypes.c_size_t]
lib.EVP_DigestSign.restype = ctypes.c_int
lib.EVP_DigestVerifyInit.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p]
lib.EVP_DigestVerifyInit.restype = ctypes.c_int
lib.EVP_DigestVerify.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t, ctypes.c_void_p, ctypes.c_size_t]
lib.EVP_DigestVerify.restype = ctypes.c_int

pem = open(key_path, "rb").read()
data = open(data_path, "rb").read()
bio = lib.BIO_new_mem_buf(pem, len(pem))
if not bio:
    sys.exit("BIO_new_mem_buf failed")
try:
    if mode == "sign":
        pkey = lib.PEM_read_bio_PrivateKey(bio, None, None, None)
    else:
        pkey = lib.PEM_read_bio_PUBKEY(bio, None, None, None)
finally:
    lib.BIO_free(bio)
if not pkey:
    sys.exit(f"Failed to load PEM key: {key_path}")

ctx = lib.EVP_MD_CTX_new()
if not ctx:
    lib.EVP_PKEY_free(pkey)
    sys.exit("EVP_MD_CTX_new failed")
try:
    if mode == "sign":
        if lib.EVP_DigestSignInit(ctx, None, None, None, pkey) != 1:
            sys.exit("EVP_DigestSignInit failed")
        siglen = ctypes.c_size_t(0)
        if lib.EVP_DigestSign(ctx, None, ctypes.byref(siglen), data, len(data)) != 1:
            sys.exit("EVP_DigestSign size query failed")
        buf = ctypes.create_string_buffer(siglen.value)
        if lib.EVP_DigestSign(ctx, buf, ctypes.byref(siglen), data, len(data)) != 1:
            sys.exit("EVP_DigestSign failed")
        with open(sig_path, "wb") as fp:
            fp.write(buf.raw[:siglen.value])
    else:
        sig = open(sig_path, "rb").read()
        if lib.EVP_DigestVerifyInit(ctx, None, None, None, pkey) != 1:
            sys.exit("EVP_DigestVerifyInit failed")
        if lib.EVP_DigestVerify(ctx, sig, len(sig), data, len(data)) != 1:
            sys.exit("EdDSA signature verification failed")
finally:
    lib.EVP_MD_CTX_free(ctx)
    lib.EVP_PKEY_free(pkey)
PY
}

case "$cmd" in
  genkey)
    pub_file="$target"
    alg="${4:-ecdsa}"
    if [ -L "$key_file" ] || [ -L "$pub_file" ]; then
      echo "Refusing to write key to symlink path" >&2
      exit 1
    fi
    mkdir -p "$(dirname "$key_file")" "$(dirname "$pub_file")"
    umask 077
    case "$alg" in
      ecdsa)
        openssl ecparam -name prime256v1 -genkey -noout -out "$key_file"
        ;;
      ed25519)
        openssl genpkey -algorithm ED25519 -out "$key_file"
        ;;
      *)
        echo "Unsupported key algorithm: $alg (expected ecdsa or ed25519)" >&2
        exit 2
        ;;
    esac
    chmod 600 "$key_file"
    openssl pkey -in "$key_file" -pubout -out "$pub_file"
    chmod 644 "$pub_file"
    echo "Generated parser registry signing keypair (${alg}): $key_file / $pub_file"
    ;;
  sign)
    require_regular_non_symlink "$key_file" "Signing key"
    eddsa=0
    has_rawin=0
    if is_eddsa_key "$key_file" "priv"; then
      eddsa=1
      if openssl_has_rawin; then
        has_rawin=1
      fi
    fi
    sign_one() {
      local f="$1"
      require_regular_non_symlink "$f" "Registry fragment"
      if [ -L "${f}.sig" ]; then
        echo "Refusing symlink signature destination: ${f}.sig" >&2
        exit 1
      fi
      local tmp
      tmp="$(mktemp "${f}.sig.tmp.XXXXXX")"
      if [ "$eddsa" -eq 1 ]; then
        if [ "$has_rawin" -eq 1 ]; then
          if ! openssl pkeyutl -sign -rawin -inkey "$key_file" -in "$f" -out "$tmp"; then
            rm -f "$tmp"
            exit 1
          fi
        else
          if ! eddsa_libcrypto_op sign "$key_file" "$f" "$tmp"; then
            rm -f "$tmp"
            exit 1
          fi
        fi
      else
        if ! openssl dgst -sha256 -sign "$key_file" -out "$tmp" "$f"; then
          rm -f "$tmp"
          exit 1
        fi
      fi
      chmod 644 "$tmp"
      mv -f "$tmp" "${f}.sig"
    }
    if [ -L "$target" ]; then
      echo "Refusing symlink target: $target" >&2
      exit 1
    elif [ -d "$target" ]; then
      shopt -s nullglob
      count=0
      for f in "$target"/*.json; do
        sign_one "$f"
        count=$((count + 1))
      done
      if [ "$count" -eq 0 ]; then
        echo "No *.json registry fragments found in $target" >&2
        exit 1
      fi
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
    require_regular_non_symlink "$key_file" "Public key"
    eddsa=0
    has_rawin=0
    if is_eddsa_key "$key_file" "pub"; then
      eddsa=1
      if openssl_has_rawin; then
        has_rawin=1
      fi
    fi
    verify_one() {
      local f="$1"
      local sig="${f}.sig"
      require_regular_non_symlink "$f" "Registry fragment"
      require_regular_non_symlink "$sig" "Signature file"
      if [ "$eddsa" -eq 1 ]; then
        if [ "$has_rawin" -eq 1 ]; then
          openssl pkeyutl -verify -rawin -pubin -inkey "$key_file" -sigfile "$sig" -in "$f" >/dev/null
        else
          eddsa_libcrypto_op verify "$key_file" "$f" "$sig"
        fi
      else
        openssl dgst -sha256 -verify "$key_file" -signature "$sig" "$f" >/dev/null
      fi
    }
    if [ -L "$target" ]; then
      echo "Refusing symlink target: $target" >&2
      exit 1
    elif [ -d "$target" ]; then
      shopt -s nullglob
      count=0
      for f in "$target"/*.json; do
        verify_one "$f"
        count=$((count + 1))
      done
      if [ "$count" -eq 0 ]; then
        echo "No *.json registry fragments found in $target" >&2
        exit 1
      fi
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
