#!/bin/bash
set -euo pipefail

SGX_SDK_PATH="${SGX_SDK:-/opt/intel/sgxsdk}"

sign_enclave_hash() {
  local keymgr_key_path=""
  local applet_key_path=""
  local enclave_hash_dir=""
  local separated_keys=0

  if [[ $# -eq 3 ]]; then
    keymgr_key_path=$1
    applet_key_path=$2
    enclave_hash_dir=$3
    separated_keys=1
  elif [[ $# -eq 2 ]]; then
    keymgr_key_path=$1
    applet_key_path=$1
    enclave_hash_dir=$2
    echo "WARNING: Using a single signing key for both KEYMGR and APPLET enclaves." >&2
    echo "         For production (C-9), provide separate keys:" >&2
    echo "         ./build.sh sign-enclave-hash <keymgr_private.pem> <applet_private.pem> <enclave_hash_dir>" >&2
  else
    echo "Usage:" >&2
    echo "  ./build.sh sign-enclave-hash <keymgr_private.pem> <applet_private.pem> <enclave_hash_dir>" >&2
    echo "  ./build.sh sign-enclave-hash <private_key.pem> <enclave_hash_dir>   # legacy single-key mode" >&2
    exit 1
  fi

  [[ -f "$keymgr_key_path" ]] || { echo "ERROR: keymgr private key not found: $keymgr_key_path" >&2; exit 1; }
  [[ -f "$applet_key_path" ]] || { echo "ERROR: applet private key not found: $applet_key_path" >&2; exit 1; }
  [[ -d "$enclave_hash_dir" ]] || { echo "ERROR: enclave hash directory not found: $enclave_hash_dir" >&2; exit 1; }

  declare -a keymgr_enclaves=("keymgr" "keymgr_gmssl")
  declare -a applet_enclaves=("iris_classifier" "iris_parser_for_offchain" "iris_parser"
                              "person_first_match" "person_first_match_multi" "person_first_match_multi_offchain"
                             )
  # 1. Generate 3072-bit RSA private keys (separate keys for KEYMGR and APPLET):
  #    openssl genrsa -out keymgr_private.pem -3 3072
  #    openssl genrsa -out applet_private.pem -3 3072
  # 2. Produce the public keys:
  #    openssl rsa -in keymgr_private.pem -pubout -out keymgr_public_key.pem
  #    openssl rsa -in applet_private.pem -pubout -out applet_public_key.pem
  # 3. Sign each enclave signing material file:
  #    openssl dgst -sha256 -out <name>_sig.hex -sign <private.pem> -keyform PEM <name>_hash.hex

  if [[ $separated_keys -eq 1 ]]; then
    openssl rsa -in "$keymgr_key_path" -pubout -out "${enclave_hash_dir}/keymgr_public_key.pem"
    openssl rsa -in "$applet_key_path" -pubout -out "${enclave_hash_dir}/applet_public_key.pem"
  else
    openssl rsa -in "$keymgr_key_path" -pubout -out "${enclave_hash_dir}/public_key.pem"
  fi

  local signed_count=0
  for filename in "${keymgr_enclaves[@]}"; do
    local enclave_hash="${enclave_hash_dir}/${filename}_hash.hex"
    local enclave_sig="${enclave_hash_dir}/${filename}_sig.hex"
    if [[ -f "$enclave_hash" ]]; then
      openssl dgst -sha256 -out "$enclave_sig" -sign "$keymgr_key_path" -keyform PEM "$enclave_hash"
      signed_count=$((signed_count + 1))
    fi
  done

  for filename in "${applet_enclaves[@]}"; do
    local enclave_hash="${enclave_hash_dir}/${filename}_hash.hex"
    local enclave_sig="${enclave_hash_dir}/${filename}_sig.hex"
    if [[ -f "$enclave_hash" ]]; then
      openssl dgst -sha256 -out "$enclave_sig" -sign "$applet_key_path" -keyform PEM "$enclave_hash"
      signed_count=$((signed_count + 1))
    fi
  done

  if [[ $signed_count -eq 0 ]]; then
    echo "ERROR: No *_hash.hex files found in ${enclave_hash_dir}" >&2
    exit 1
  fi
  echo "Signed ${signed_count} enclave hash file(s) in ${enclave_hash_dir}."
}

create_signed_so() {
  local enclave_hash_dir="${1:-}"
  if [[ -z "$enclave_hash_dir" || ! -d "$enclave_hash_dir" ]]; then
    echo "Usage: ./build.sh create-signed-so <enclave_hash_dir>" >&2
    exit 1
  fi

  local ypc_home
  ypc_home=$(pwd)
  local ypc_lib_path="${ypc_home}/lib"
  local sgx_sign_bin="${SGX_SDK_PATH}/bin/x64/sgx_sign"

  local keymgr_pubkey="${enclave_hash_dir}/keymgr_public_key.pem"
  local applet_pubkey="${enclave_hash_dir}/applet_public_key.pem"
  local legacy_pubkey="${enclave_hash_dir}/public_key.pem"
  [[ -f "$keymgr_pubkey" ]] || keymgr_pubkey="$legacy_pubkey"
  [[ -f "$applet_pubkey" ]] || applet_pubkey="$legacy_pubkey"

  declare -A keymgr_configs=(
    ["keymgr"]="ypc/keymgr/default/enclave/ekeymgr.config.xml"
    ["keymgr_gmssl"]="ypc/keymgr/default/enclave/ekeymgr.config.xml"
  )
  declare -A applet_configs=(
    ["iris_classifier"]="example/iris/classifier/enclave/enclave.config.xml"
    ["iris_parser_for_offchain"]="example/iris/analyzer/enclave_for_offchain/enclave.config.xml"
    ["iris_parser"]="example/iris/analyzer/enclave/enclave.config.xml"
    ["person_first_match"]="example/personlist/first_match/enclave/enclave.config.xml"
    ["person_first_match_multi"]="example/multi_personlist/first_match/enclave/enclave.config.xml"
    ["person_first_match_multi_offchain"]="example/multi_personlist/first_match/enclave_for_offchain/enclave.config.xml"
  )

  local created_count=0
  for filename in "${!keymgr_configs[@]}"; do
    local enclave_hash="${enclave_hash_dir}/${filename}_hash.hex"
    local enclave_sig="${enclave_hash_dir}/${filename}_sig.hex"
    if [[ -f "$enclave_hash" ]]; then
      [[ -f "$keymgr_pubkey" ]] || { echo "ERROR: missing keymgr public key ($keymgr_pubkey)" >&2; exit 1; }
      [[ -f "$enclave_sig" ]] || { echo "ERROR: missing signature file: $enclave_sig" >&2; exit 1; }
      "$sgx_sign_bin" catsig         -enclave "${ypc_lib_path}/lib${filename}.so"         -config "${ypc_home}/${keymgr_configs[$filename]}"         -out "${ypc_lib_path}/${filename}.signed.so"         -key "$keymgr_pubkey"         -sig "$enclave_sig"         -unsigned "$enclave_hash"
      created_count=$((created_count + 1))
    fi
  done

  for filename in "${!applet_configs[@]}"; do
    local enclave_hash="${enclave_hash_dir}/${filename}_hash.hex"
    local enclave_sig="${enclave_hash_dir}/${filename}_sig.hex"
    if [[ -f "$enclave_hash" ]]; then
      [[ -f "$applet_pubkey" ]] || { echo "ERROR: missing applet public key ($applet_pubkey)" >&2; exit 1; }
      [[ -f "$enclave_sig" ]] || { echo "ERROR: missing signature file: $enclave_sig" >&2; exit 1; }
      "$sgx_sign_bin" catsig         -enclave "${ypc_lib_path}/lib${filename}.so"         -config "${ypc_home}/${applet_configs[$filename]}"         -out "${ypc_lib_path}/${filename}.signed.so"         -key "$applet_pubkey"         -sig "$enclave_sig"         -unsigned "$enclave_hash"
      created_count=$((created_count + 1))
    fi
  done

  if [[ $created_count -eq 0 ]]; then
    echo "ERROR: No signed enclaves created from ${enclave_hash_dir}" >&2
    exit 1
  fi
  echo "Created ${created_count} signed enclave(s) in ${ypc_lib_path}."
}

clean_build_path() {
  local now_path=$1
  local build_path=$2
  if [ -d "$build_path" ]; then
    (cd "$build_path" && make clean) || true
    cd "$now_path" && rm -rf -- "$build_path"
  fi
}

compile_project() {
  local ypc_home
  ypc_home=$(pwd)
  local mode="${1:-}"
  shift || true

  local build_path=""
  local build_type=""
  local suffix=""
  case "$mode" in
    "DEBUG" | "Debug" | "debug")
      build_path=${ypc_home}/build/debug
      build_type="Debug"
      suffix="_debug"
      ;;
    "PRERELEASE" | "PreRelease" | "Prerelease" | "prerelease" | "pre_release")
      build_path=${ypc_home}/build/prerelease
      build_type="RelWithDebInfo"
      suffix=""
      ;;
    "RELEASE" | "Release" | "release")
      build_path=${ypc_home}/build/release
      build_type="Release"
      suffix=""
      ;;
    *)
      echo "Please specify build type "Debug" | "PreRelease" | "Release" !" >&2
      echo "Usage: ./build.sh compile-project {debug|prerelease|release} [EXTRA_CMAKE_ARGS...]" >&2
      exit 1
      ;;
  esac
  clean_build_path "$ypc_home" "$build_path"

  local install_prefix="${YPC_INSTALL_PREFIX:-$HOME/install}"
  local cmake_args=(
    "-DCMAKE_INSTALL_PREFIX=${install_prefix}"
    "-DCMAKE_BUILD_TYPE=${build_type}"
    "-DCMAKE_DEBUG_POSTFIX=${suffix}"
  )

  # Forward optional security/signing environment variables (CLI args below take precedence)
  [[ -n "${YPC_KEYMGR_SIGN_KEY:-}" ]] && cmake_args+=("-DYPC_KEYMGR_SIGN_KEY=${YPC_KEYMGR_SIGN_KEY}")
  [[ -n "${YPC_APPLET_SIGN_KEY:-}" ]] && cmake_args+=("-DYPC_APPLET_SIGN_KEY=${YPC_APPLET_SIGN_KEY}")
  [[ -n "${YPC_ALLOW_EPHEMERAL_DEV_KEYS:-}" ]] && cmake_args+=("-DYPC_ALLOW_EPHEMERAL_DEV_KEYS=${YPC_ALLOW_EPHEMERAL_DEV_KEYS}")
  [[ -n "${YPC_TRUSTED_KEYMGR_MRSIGNER:-}" ]] && cmake_args+=("-DYPC_TRUSTED_KEYMGR_MRSIGNER=${YPC_TRUSTED_KEYMGR_MRSIGNER}")
  [[ -n "${YPC_TRUSTED_APPLET_MRSIGNER:-}" ]] && cmake_args+=("-DYPC_TRUSTED_APPLET_MRSIGNER=${YPC_TRUSTED_APPLET_MRSIGNER}")
  [[ -n "${YPC_MIN_PEER_ISVSVN:-}" ]] && cmake_args+=("-DYPC_MIN_PEER_ISVSVN=${YPC_MIN_PEER_ISVSVN}")
  [[ -n "${YPC_SIGNATURE_PROTOCOL_V2:-}" ]] && cmake_args+=("-DYPC_SIGNATURE_PROTOCOL_V2=${YPC_SIGNATURE_PROTOCOL_V2}")
  [[ -n "${YPC_SGX_LVI_MITIGATION:-}" ]] && cmake_args+=("-DYPC_SGX_LVI_MITIGATION=${YPC_SGX_LVI_MITIGATION}")
  [[ -n "${YPC_LVI_BINUTILS_DIR:-}" ]] && cmake_args+=("-DYPC_LVI_BINUTILS_DIR=${YPC_LVI_BINUTILS_DIR}")

  if [[ $# -gt 0 ]]; then
    cmake_args+=("$@")
  fi

  cmake "${cmake_args[@]}" -B "$build_path"
  cmake --build "$build_path" -j

  if [[ "$build_type" == "Release" ]]; then
    local hash_dir="${ypc_home}/hash_hex"
    rm -rf -- "$hash_dir" && mkdir -p "$hash_dir"
    cp ./lib/*_hash.hex "$hash_dir"
    echo "Release unsigned enclave hashes exported to ${hash_dir}."
    echo "Next steps for two-step offline signing:"
    echo "  1. Offline signer: ./build.sh sign-enclave-hash <keymgr_private.pem> <applet_private.pem> ${hash_dir}"
    echo "  2. Build host:     ./build.sh create-signed-so ${hash_dir}"
    echo "  3. Install:        cmake --install ${build_path}"
  else
    cmake --install "$build_path"
  fi
}

package_ypc() {
  local ypc_home
  ypc_home=$(pwd)
  local mode="${1:-}"
  local build_path=""
  case "$mode" in
    "DEBUG" | "Debug" | "debug")
      build_path=${ypc_home}/build/debug
      ;;
    "PRERELEASE" | "PreRelease" | "Prerelease" | "prerelease" | "pre_release")
      build_path=${ypc_home}/build/prerelease
      ;;
    "RELEASE" | "Release" | "release")
      build_path=${ypc_home}/build/release
      ;;
    *)
      echo "Please specify build type "Debug" | "PreRelease" | "Release" !" >&2
      echo "Usage: ./build.sh package-ypc {debug|prerelease|release} {deb|rpm}" >&2
      exit 1
      ;;
  esac
  local file_type=""
  case "${2:-}" in
    "RPM" | "rpm")
      file_type=RPM
      ;;
    "DEB" | "deb")
      file_type=DEB
      ;;
    *)
      file_type=DEB
      ;;
  esac
  (cd "$build_path" && cpack -G "$file_type")
}

case "${1:-}" in
  compile-project)
    shift
    compile_project "$@"
    ;;
  sign-enclave-hash)
    shift
    sign_enclave_hash "$@"
    ;;
  create-signed-so)
    shift
    create_signed_so "$@"
    ;;
  package-ypc)
    shift
    package_ypc "$@"
    ;;
  *)
    echo "Usage:" >&2
    echo "  ./build.sh compile-project {debug|prerelease|release} [EXTRA_CMAKE_ARGS...]" >&2
    echo "  ./build.sh sign-enclave-hash <keymgr_private.pem> <applet_private.pem> <enclave_hash_dir>" >&2
    echo "  ./build.sh create-signed-so <enclave_hash_dir>" >&2
    echo "  ./build.sh package-ypc {debug|prerelease|release} {deb|rpm}" >&2
    exit 1
    ;;
esac
