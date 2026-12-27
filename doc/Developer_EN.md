Developing Fidelius Applications
------------------------

> [中文](./Developer_ZH.md) / English

### Install Fidelius SDK
Before developing applications, install the Fidelius development environment (SDK). See [Release_EN.md](./Release_EN.md) for compilation and installation instructions.

When installed via `./build.sh`, Fidelius defaults to `$HOME/install` (configurable via `YPC_INSTALL_PREFIX`), with the following layout:
```text
.
├── bin
├── include
├── lib
└── share
```
- `include`: Fidelius C/C++ headers and EDL definitions.
- `lib`: shared/static libraries, signed core enclaves (`keymgr.signed.so`, `keymgr_gmssl.signed.so`), and parser plugins (`lib/fidelius/parser-modules/`).
- `bin`: CLI tools including `yterminus` (crypto/protocol tool), `keymgr_tool` (key management), `data_provider` / `unseal_file` (data sealing/unsealing), `fid_analyzer` (analysis runner), and `ydump` (metadata inspection).
- `share`: parser registry fragments (`share/fidelius/parser-registry.d/`) and offline registration scripts (`share/fidelius/registry-tools/`).

### Application Project Layout
A typical Fidelius application project looks like:
```text
src
├── CMakeLists.txt
├── enclave
│   ├── CMakeLists.txt
│   ├── enclave.config.xml
│   ├── enclave.config.debug.xml
│   ├── enclave_parser.h
│   └── eparser.cpp
└── plugin
    ├── CMakeLists.txt
    ├── my_reader.cpp
    └── my_reader.h
```
The `enclave` directory implements the confidential analytics algorithm, while `plugin` implements how input records are read from storage.

> **Security note (signing keys)**: Never place enclave signing private keys (`*.pem`) inside your source tree or commit them to Git. Store signing keys outside the repository (`chmod 600`) or on an offline signing host; see [Release_EN.md](./Release_EN.md).

#### `enclave` Directory
- `enclave.config.xml` / `enclave.config.debug.xml`: SGX enclave configuration defining `ProdID`, `ISVSVN`, `DisableDebug`, stack/heap sizes, and TCS count.
  - **Recommended settings**: Business applets should use `<ProdID>2</ProdID>` (separated from `keymgr`'s `ProdID=0`) and `<ISVSVN>1</ISVSVN>` (non-Debug builds enforce peer `ISVSVN >= 1` anti-rollback by default). Non-Debug configs must keep `<DisableDebug>1</DisableDebug>`.
- Linker scripts (`.lds`): `add_ypc_applet()` automatically applies the hardened framework linker scripts (`cmake/default_enclave.lds` for non-Debug, exporting only the 4 required SGX runtime symbols without `g_global_data_sim`; `cmake/default_enclave_debug.lds` for Debug). Custom `.lds` files are optional via `add_ypc_applet(... LDSCRIPT ...)`, and non-Debug scripts must not export `g_global_data_sim`.
- Example `enclave/CMakeLists.txt`:
```cmake
add_ypc_applet(my_parser
  CRYPTO stdeth
  SRCS eparser.cpp
)

if(SGX_MODE STREQUAL "Debug")
  enclave_sign(my_parser ROLE APPLET
    CONFIG enclave.config.debug.xml)
else()
  enclave_sign(my_parser ROLE APPLET
    CONFIG enclave.config.xml)
endif()
```

##### `enclave_parser.h`
Define an analytics parser class (e.g. `my_enclave_parser`) implementing `inline stbox::bytes do_parse(const stbox::bytes &param)`:

```c++
// enclave_parser.h
class my_enclave_parser {
public:
  my_enclave_parser(ypc::data_source<stbox::bytes> *source)
      : m_source(source) {}
  inline stbox::bytes do_parse(const stbox::bytes &param) {
    return stbox::bytes("Hello!");
  }

protected:
  ypc::data_source<stbox::bytes> *m_source;
};
```
You can also leverage [HPDA](./pdf/hpda.pdf) (engine, extractors, processors, outputs) to build complex analytics inside `do_parse`.

##### `eparser.cpp`
A typical `eparser.cpp` instantiates `ypc::algo_wrapper`:
```c++
// eparser.cpp
#include "enclave_parser.h"
#include "ypc/core_t/analyzer/algo_wrapper.h"
#include "ypc/core_t/analyzer/macro.h"
#include "ypc/corecommon/crypto/stdeth.h"

using Crypto = ypc::crypto::eth_sgx_crypto;
ypc::algo_wrapper<Crypto, ypc::sealed_data_stream,
                  my_enclave_parser,
                  ypc::onchain_result<Crypto>> pw;

YPC_PARSER_IMPL(pw);
```

Template declaration (see `include/ypc/core_t/analyzer/algo_wrapper.h`):
```c++
template <typename Crypto,
          typename DataSession,
          typename ParserT,
          typename Result,
          typename ModelT = void,
          template <typename> class DataAllowancePolicy = check_data_allowance,
          template <typename> class ModelAllowancePolicy = check_model_allowance>
class algo_wrapper;
```

- `Crypto`: cryptographic suite:
  - `ypc::crypto::eth_sgx_crypto`: Secp256k1, Keccak-256 (sha3-256), Rijndael128GCM (Ethereum-compatible).
  - `ypc::crypto::gmssl_sgx_crypto`: SM2, SM3, SM4.
- `DataSession`: input stream type:
  - `noinput_data_stream`: no input data source
  - `raw_data_stream`: single unencrypted data source
  - `sealed_data_stream`: single encrypted data source
  - `multi_data_stream`: multiple encrypted data sources
- `ParserT`: developer-defined analytics class.
- `Result`: result delivery type:
  - `local_result`: unencrypted local output
  - `onchain_result<Crypto>`: encrypted & signed output sized for on-chain delivery
  - `offchain_result<Crypto>`: encrypted & signed output for off-chain delivery
  - `offchain_file_result<Crypto>`: writes encrypted large results directly to a sandboxed local file and returns digest + signature
  - `forward_result<Crypto>`: encrypts and forwards output to a downstream computation task
  - Custom `Result` types may optionally implement `reset_result()` to support persistent-enclave cross-task cleanup (SFINAE automatically falls back to base result buffer cleanup when omitted).
- `ModelT`: model parameter type (`ff::util::ntobject<...>`), defaults to `void` (no model).
- `DataAllowancePolicy`: **defaults to `check_data_allowance`** (enforces data allowance verification). Explicitly pass `ypc::ignore_data_allowance` only when allowance checking is intentionally not required.
- `ModelAllowancePolicy`: **defaults to `check_model_allowance`** (enforces model allowance verification). Explicitly pass `ypc::ignore_model_allowance` only when allowance checking is intentionally not required.

#### `plugin` Directory
Implement the following C interface to read custom input formats:
```c++
// Open data source and return reader handle
void *create_item_reader(const char *file_path, int len);

// Reset reader cursor to the beginning
int reset_for_read(void *handle);

// Read one item into buf and update len
int read_item_data(void *handle, char *buf, int *len);

// Close reader handle and release resources
int close_item_reader(void *handle);

// Return total item count
uint64_t get_item_number(void *handle);
```

### Security and Runtime Notes
- **Persistent enclave reuse & task isolation**: `algo_wrapper` enforces an explicit task state machine, rotates its per-task `internal_key_var`, and wipes state and closes the `keymgr` session on reset/completion.
- **File OCALL path sandbox**: `offchain_file_result` and enclave file OCALLs (`cxxfile_bridge`) only permit relative paths or canonical absolute paths strictly inside the sandbox root (`YPC_SGX_FILE_DIR`, defaulting to current working directory), rejecting `..` traversal and escaping symlinks.
- **Signature protocol & forwarding constraints**:
  - Domain-separated, length-prefixed **v2 signatures** with `model_hash` binding are enabled by default (`YPC_SIGNATURE_PROTOCOL_V2=ON`). Pass `-DYPC_SIGNATURE_PROTOCOL_V2=OFF` only when legacy v1 interoperability is needed.
  - `yterminus --forward` requires `--use-enclave-hash <64-hex MRENCLAVE>` by default (wildcard forwarding is refused unless `--allow-any-enclave` is passed explicitly).
  - Never log secret keys, raw plaintext inputs, model weights, or unencrypted results inside enclaves.

### Parser Plugins
To support a new EDL contract / data format without modifying Fidelius, build a parser plugin DSO in your own project; see [ParserPlugin_ZH.md](./ParserPlugin_ZH.md).

### References
- [Fidelius Programming](./pdf/programming.pdf)
- [HPDA Framework](./pdf/hpda.pdf)
- [Data Delegation](./pdf/delegation.pdf)
- [Off-chain Delivery](./pdf/offchain.pdf)
- [Multi-stream Fusion](./pdf/multi_stream.pdf)
- [Task Graph](./pdf/task_graph.pdf)
