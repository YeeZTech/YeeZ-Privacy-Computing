Compile and Install Fidelius
------------------------
### Dependency
- Make sure you have the following operating system:
  * Ubuntu 20.04 LTS Server 64bits

- Ensure that SGX is enabled in BIOS and CPU. Follow the [README](https://github.com/ayeks/SGX-hardware/blob/master/README.md) in [SGX-hardware](https://github.com/ayeks/SGX-hardware) or use the following method to confirm directly.
```bash
git clone --depth 1 --branch ayeks-patch-1 https://github.com/ayeks/SGX-hardware.git
cd SGX-hardware
gcc test-sgx.c -o test-sgx
./test-sgx
```
If the following is included, then the hardware configuration for Intel SGX is compliant.
```text
...
sgx available: 1
sgx launch control: 1

...
sgx 1 supported: 1
sgx 2 supported: 0
...
```
If the `sgx available` field is `0`, it means that the CPU itself does not support Intel SGX; if the `sgx 1 supported` field is `0`, it indicates that the BIOS does not support or has not enabled the Intel SGX feature. To be able to execute programs that use Intel SGX, you also need to correctly install the Intel SGX SDK in the next step.

- Compile and install the `Intel(R) SGX` driver, `SDK`, and `PSW` according to the instructions in the [README](https://github.com/intel/linux-sgx/blob/master/README.md) document of the linux-sgx project.
Note: It is not possible to install the `PSW` if the hardware environment does not support SGX.

- Install dependencies (protobuf, glog, boost, cppconn, etc.):
```bash
sudo apt install build-essential ocaml ocamlbuild automake autoconf libtool wget python3 libssl-dev git cmake perl
sudo apt install libssl-dev libcurl4-openssl-dev protobuf-compiler libprotobuf-dev debhelper cmake reprepro unzip
sudo apt install mysql-server libgoogle-glog-dev libboost-all-dev libmysqlcppconn-dev
```

### Compile and Install Fidelius

```bash
git clone --depth 1 https://github.com/YeeZTech/YeeZ-Privacy-Computing.git
cd YeeZ-Privacy-Computing
```

> **Security Note (SGX Enclave Signing Key Management)**:
> All previously committed shared `.pem` private keys have been removed from the repository, and `KEYMGR` vs. `APPLET` enclaves use separated signing roles:
> - **`Debug` mode** (simulation / no SGX hardware): automatically generates ephemeral development signing keys inside the build directory (`./build.sh compile-project debug`).
> - **`PreRelease` mode** (SGX hardware, dev/staging): enforces **fail-fast** protection by default. CMake refuses to configure unless you provide external signing keys (**Scenario B**) or explicitly opt into ephemeral test keys (**Scenario A**).
> - **`Release` mode** (production): uses two-step offline signing so no private keys ever exist on the build machine (**Scenario C**).
>
> `build.sh` forwards both supported environment variables and any trailing `-D...` CMake flags (CLI flags take precedence over environment variables). The default install prefix is `YPC_INSTALL_PREFIX` (default `$HOME/install`).

#### Debug Mode (Without SGX Hardware)
If `sgx available` is `0`, build in simulation debug mode:
```bash
./build.sh compile-project debug
```

#### Scenario A: PreRelease Local Development / Testing (Ephemeral Dev Keys)
Use this for local verification when you do **not** need to unseal previously sealed historical keys:

Option 1 (environment variable, recommended):
```bash
YPC_ALLOW_EPHEMERAL_DEV_KEYS=ON ./build.sh compile-project prerelease
```

Option 2 (forwarding CMake flag via `build.sh`):
```bash
./build.sh compile-project prerelease -DYPC_ALLOW_EPHEMERAL_DEV_KEYS=ON
```

Option 3 (direct CMake):
```bash
cmake -DCMAKE_INSTALL_PREFIX="$HOME/install" -DCMAKE_BUILD_TYPE=RelWithDebInfo   -DYPC_ALLOW_EPHEMERAL_DEV_KEYS=ON -B build/prerelease
cmake --build build/prerelease -j
cmake --install build/prerelease
```

> **Warning**: Ephemeral keys are generated under `build/prerelease/sgx_dev_keys/` (`keymgr_dev_private.pem` and `applet_dev_private.pem`). Cleaning `build/prerelease` regenerates new random keys with a different `MRSIGNER`, so they **cannot** unseal existing historical keys and must **never** be used in production.

#### Scenario B: PreRelease with External Separated Keys (Staging / Existing Sealed Key Compatibility)
Use this for staging environments or when rebuilding while preserving compatibility with existing `keymgr` sealed key pairs (e.g. keys listed by `./bin/keymgr_tool --list`):

1. Prepare two separate RSA-3072 (`e=3`) private keys **outside** the repository (never commit them to Git):
```bash
mkdir -p ~/.ypc-keys && chmod 700 ~/.ypc-keys

# For a fresh deployment, generate a dedicated keymgr signing key.
# To stay compatible with existing sealed key pairs, place your existing keymgr signing key here instead:
openssl genrsa -out ~/.ypc-keys/keymgr_private.pem -3 3072 && chmod 600 ~/.ypc-keys/keymgr_private.pem

# Generate a separate signing key for analyzer/business applets:
openssl genrsa -out ~/.ypc-keys/applet_private.pem -3 3072 && chmod 600 ~/.ypc-keys/applet_private.pem
```

2. Build by supplying both keys via environment variables or CLI flags:

Option 1 (environment variables; once exported in your shell profile, `./build.sh compile-project prerelease` works directly):
```bash
export YPC_KEYMGR_SIGN_KEY="$HOME/.ypc-keys/keymgr_private.pem"
export YPC_APPLET_SIGN_KEY="$HOME/.ypc-keys/applet_private.pem"
./build.sh compile-project prerelease
```

Option 2 (`build.sh` CLI flags):
```bash
./build.sh compile-project prerelease   -DYPC_KEYMGR_SIGN_KEY="$HOME/.ypc-keys/keymgr_private.pem"   -DYPC_APPLET_SIGN_KEY="$HOME/.ypc-keys/applet_private.pem"
```

Option 3 (direct CMake):
```bash
cmake -DCMAKE_INSTALL_PREFIX="$HOME/install" -DCMAKE_BUILD_TYPE=RelWithDebInfo   -DYPC_KEYMGR_SIGN_KEY="$HOME/.ypc-keys/keymgr_private.pem"   -DYPC_APPLET_SIGN_KEY="$HOME/.ypc-keys/applet_private.pem"   -B build/prerelease
cmake --build build/prerelease -j
cmake --install build/prerelease
```

> **Compatibility note**: `keymgr` uses `ProdID=0, ISVSVN=1`. When signed with your existing `keymgr` private key (same `MRSIGNER`), it remains backward-compatible with existing `ISVSVN=0` sealed keys. Applet enclaves use `ProdID=2, ISVSVN=1`, and mutual `MRSIGNER` trust is wired automatically during CMake configuration.

#### Scenario C: Release Production Two-Step Offline Signing (Zero Private Keys on Build Host)
Use this for production releases where signing keys remain exclusively on an offline signing host or HSM:

1. **On the offline signing host**, extract the public keys from the two separated private keys and compute each 64-hex `MRSIGNER` (only public keys and `MRSIGNER` values are needed on the build host):
```bash
openssl rsa -in /secure/keymgr_private.pem -pubout -out keymgr_public_key.pem
openssl rsa -in /secure/applet_private.pem -pubout -out applet_public_key.pem

KEYMGR_MRSIGNER=$(python3 -c "import hashlib,subprocess; m=bytes.fromhex(subprocess.check_output(['openssl','rsa','-pubin','-in','keymgr_public_key.pem','-modulus','-noout'],text=True).split('=',1)[1].strip()); assert len(m)==384; print(hashlib.sha256(m[::-1]).hexdigest())")
APPLET_MRSIGNER=$(python3 -c "import hashlib,subprocess; m=bytes.fromhex(subprocess.check_output(['openssl','rsa','-pubin','-in','applet_public_key.pem','-modulus','-noout'],text=True).split('=',1)[1].strip()); assert len(m)==384; print(hashlib.sha256(m[::-1]).hexdigest())")
echo "KEYMGR_MRSIGNER=$KEYMGR_MRSIGNER"
echo "APPLET_MRSIGNER=$APPLET_MRSIGNER"
```

2. **On the build host**, build in `release` mode and export unsigned enclave hashes to `./hash_hex` (no private keys required; pass both trusted `MRSIGNER` values when using separated signing keys):
```bash
./build.sh compile-project release   -DYPC_TRUSTED_KEYMGR_MRSIGNER="$KEYMGR_MRSIGNER"   -DYPC_TRUSTED_APPLET_MRSIGNER="$APPLET_MRSIGNER"
```
*(You may also pass `YPC_TRUSTED_KEYMGR_MRSIGNER` and `YPC_TRUSTED_APPLET_MRSIGNER` via environment variables. They can be omitted only when using legacy single-key signing.)*

3. Transfer `./hash_hex` to the **offline signing host** and sign with the two separated private keys (producing `*_sig.hex`, `keymgr_public_key.pem`, and `applet_public_key.pem`):
```bash
./build.sh sign-enclave-hash /secure/keymgr_private.pem /secure/applet_private.pem ./hash_hex
```

4. Transfer the signed `./hash_hex` back to the **build host**, assemble `lib/*.signed.so`, and install:
```bash
./build.sh create-signed-so ./hash_hex
cmake --install build/release
```
*(If you also run the built-in example enclaves through `fid_analyzer`, rebuild their `<target>-parser-registry` targets after `create-signed-so` before running `cmake --install build/release`, and optionally sign the registry fragments with `tools/sign_parser_registry.sh`; see [ParserPlugin_ZH.md](./ParserPlugin_ZH.md).)*

> For Debian packaging with two-step offline signing, see [tools/build_deb.sh](../tools/build_deb.sh) (`--prepare-signing` / `--signing-dir`).

#### Common Build Environment Variables / CMake Options
| Variable / Option | Default | Description |
| --- | --- | --- |
| `YPC_INSTALL_PREFIX` | `$HOME/install` | Install prefix used by `build.sh` (`-DCMAKE_INSTALL_PREFIX`) |
| `YPC_KEYMGR_SIGN_KEY` | empty | External RSA-3072 private key path for `KEYMGR` enclaves |
| `YPC_APPLET_SIGN_KEY` | empty | External RSA-3072 private key path for `APPLET` enclaves |
| `YPC_ALLOW_EPHEMERAL_DEV_KEYS` | `OFF` | Set to `ON` to allow ephemeral per-build dev keys in `PreRelease` |
| `YPC_TRUSTED_KEYMGR_MRSIGNER` | auto-derived | Trusted 64-hex `keymgr` `MRSIGNER` for Release two-step separated-key signing |
| `YPC_TRUSTED_APPLET_MRSIGNER` | auto-derived | Trusted 64-hex `applet` `MRSIGNER` for Release two-step separated-key signing |
| `YPC_SIGNATURE_PROTOCOL_V2` | `ON` | Domain-separated v2 signature protocol (`model_hash`-bound); set `OFF` for legacy v1 |
| `YPC_SGX_LVI_MITIGATION` | `AUTO` | Intel SGX LVI (CVE-2020-0551) mitigation mode: `AUTO` / `LOAD` / `CF` / `OFF` |

Run Fidelius
------------------------
### Example (Use the Iris dataset as the data source to run the K-Means algorithm)
The K-Means clustering based on the Iris dataset is a very classic learning example in machine learning.
- Download example code:
```bash
git clone --depth 1 https://github.com/YeeZTech/YPC-algo-example.git
```

- Compile example code:
```bash
cd YPC-algo-example && mkdir -p build && cd build
cmake -DCMAKE_PREFIX_PATH="$YPC_INSTALL_DIR/lib/cmake" -DCMAKE_BUILD_TYPE="$BUILD_TYPE" ..
make -j8
```
**Note**: `$YPC_INSTALL_DIR` is the installation path, which defaults to `$HOME/install` when built via `build.sh`. Set `$BUILD_TYPE` to `Debug` for debug mode, or `RelWithDebInfo` for prerelease/release mode.

- Run example code:
```bash
cd YPC-algo-example/integrate && python3 test_iris.py
```

- Getting the following results indicates that the sample code has run successfully:
```text
$ result is :  ['0 -  (5.004082 ,3.416327 ,1.465306 ,0.244898) \n', '1 -  (5.883607 ,2.740984 ,4.388525 ,1.434426) \n', '2 -  (6.864864 ,3.067567 ,5.735135 ,2.059460) \n']
```
