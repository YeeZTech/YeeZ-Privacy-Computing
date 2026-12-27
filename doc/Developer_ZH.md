开发 Fidelius 应用
------------------------

> 中文 / [English](./Developer_EN.md)

### 安装 Fidelius SDK
开发应用需安装 Fidelius 开发环境，即 Fidelius SDK，编译安装请参考[文档](./Release_ZH.md)。

通过 `./build.sh` 编译安装时，Fidelius 的默认安装目录为 `$HOME/install`（可通过环境变量 `YPC_INSTALL_PREFIX` 覆盖），其目录结构如下：
```text
.
├── bin
├── include
├── lib
└── share
```
- `include` 为 Fidelius 提供的头文件，`lib` 为 Fidelius 提供的动态、静态链接库及已签名核心 Enclave（`keymgr.signed.so`、`keymgr_gmssl.signed.so`）与解析插件（`lib/fidelius/parser-modules/`）。
- `bin` 为 Fidelius 提供的工具，如密码协议工具（`yterminus`）、密钥管理工具（`keymgr_tool`）、数据加密工具（`data_provider`、`unseal_file`）、数据分析工具（`fid_analyzer`）、元数据导出工具（`ydump`）等。
- `share` 包含解析器注册表目录（`share/fidelius/parser-registry.d/`）及离线注册脚本（`share/fidelius/registry-tools/`）。

### 应用项目
一个典型的应用项目目录结构如下：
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
目录 `enclave` 包含了数据分析的核心算法，目录 `plugin` 定义了输入数据的读取方式。

> **安全提示（私钥管理）**：严禁将 Enclave 签名私钥（`*.pem`）放入项目代码目录或提交至 Git 仓库。签名私钥应保存在仓库外部受控路径（权限 `600`）或离线签名机中，构建方式参见 [Release_ZH.md](./Release_ZH.md)。

#### `enclave` 目录说明

- `enclave.config.xml` / `enclave.config.debug.xml`：Enclave 配置文件，定义了产品号（`ProdID`）、安全版本号（`ISVSVN`）、调试开关（`DisableDebug`）以及栈、堆与 TCS 资源大小。
  - **推荐配置**：业务 Applet 应设置 `<ProdID>2</ProdID>`（与 `keymgr` 的 `ProdID=0` 角色隔离）和 `<ISVSVN>1</ISVSVN>`（非 Debug 模式下默认要求对端 `ISVSVN >= 1` 防回滚）；非 Debug 配置文件必须保持 `<DisableDebug>1</DisableDebug>`。
- 链接脚本（`.lds`）：使用 `add_ypc_applet()` 时默认已自动应用框架安全加固链接脚本（非 Debug 模式为 `cmake/default_enclave.lds`，仅导出 4 个 SGX 运行时符号且不包含 `g_global_data_sim`；Debug 模式为 `cmake/default_enclave_debug.lds`），通常无需手工维护 `.lds` 文件。如需自定义，可通过 `add_ypc_applet(... LDSCRIPT ...)` 指定，但非 Debug 脚本切勿导出 `g_global_data_sim`。
- `CMakeLists.txt` 示例（使用 `add_ypc_applet` 与角色化 `enclave_sign`）：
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

##### `enclave_parser.h` 说明
在 `enclave_parser.h` 中，需定义一个数据分析类（例如 `my_enclave_parser`），并实现数据分析函数 `inline stbox::bytes do_parse(const stbox::bytes &param)`：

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
除此之外，Fidelius 还提供了 [高性能计算框架 HPDA](./pdf/hpda.pdf) 帮助开发者实现 `do_parse` 函数、完成数据分析算法的开发，HPDA 中包括计算引擎、输入/输出、算子等。

##### `eparser.cpp` 说明
一个典型的 `eparser.cpp` 内容如下：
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

`eparser.cpp` 是 Fidelius 中算法模板 `ypc::algo_wrapper` 的实例化。该模板包含 7 个参数，可按需组合以适配不同业务场景（例如：[数据托管场景](./pdf/delegation.pdf)、[链下交付场景](./pdf/offchain.pdf) 等）。

算法模板定义及参数说明如下（见 `include/ypc/core_t/analyzer/algo_wrapper.h`）：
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

- `Crypto`：密码算法簇，目前支持以下两种：
  - `ypc::crypto::eth_sgx_crypto`：椭圆曲线为 Secp256k1，哈希函数为 Keccak-256（sha3-256），对称加密算法为 Rijndael128GCM，兼容以太坊。
  - `ypc::crypto::gmssl_sgx_crypto`：椭圆曲线为 SM2，哈希函数为 SM3，对称加密算法为 SM4。
- `DataSession`：数据源方式，支持：
  - 无数据源（`noinput_data_stream`）
  - 单一未加密数据源（`raw_data_stream`）
  - 单一加密数据源（`sealed_data_stream`）
  - 多数据源（`multi_data_stream`），且其中每一个数据源均为加密数据。
- `ParserT`：表示自定义的算法类，由开发者自行实现。
- `Result`：表示计算结果交付方式，支持：
  - 本地结果（`local_result`）：结果不加密
  - 链上结果（`onchain_result<Crypto>`）：将加密结果与签名返回用于链上交付，要求结果大小适合上链
  - 链下结果交付（`offchain_result<Crypto>`）：密文结果与签名链下返回
  - 链下文件结果交付（`offchain_file_result<Crypto>`）：将加密大结果直接写入本地沙箱文件并返回摘要与签名
  - 结果加密转发（`forward_result<Crypto>`）：将结果加密转发给下一个计算任务使用
  - 如使用自定义 `Result` 类型，建议提供 `reset_result()` 方法以配合常驻 Enclave 跨任务清理（未提供时也会通过 SFINAE 自动回退清理基类结果缓存）。
- `ModelT`：表示模型参数类型（`ff::util::ntobject<...>`），由开发者指定，默认为 `void`（无模型参数）。
- `DataAllowancePolicy`：数据源许可验证策略，**默认为 `check_data_allowance`（强制校验数据源许可）**：
  - `check_data_allowance`（默认）：校验数据源许可
  - `ignore_data_allowance`：跳过数据源许可校验（仅在确认无需许可控制的场景显式指定）
- `ModelAllowancePolicy`：模型许可验证策略，**默认为 `check_model_allowance`（强制校验模型许可）**：
  - `check_model_allowance`（默认）：校验模型参数许可
  - `ignore_model_allowance`：跳过模型许可校验（仅在确认无需许可控制的场景显式指定）

#### `plugin` 目录说明
数据分析中的输入数据格式是任意的，因此开发者在开发算法的同时，可通过实现以下 C 接口定义自定义数据读取插件：
```c++
// 打开文件，创建读取句柄
void *create_item_reader(const char *file_path, int len);

// 重置读取位置
int reset_for_read(void *handle);

// 从当前位置读取一个 item 并存入 buf
int read_item_data(void *handle, char *buf, int *len);

// 关闭读取句柄并释放资源
int close_item_reader(void *handle);

// 获取 item 总数
uint64_t get_item_number(void *handle);
```

### 安全与运行时注意事项
- **常驻 Enclave 与任务隔离**：`algo_wrapper` 内置任务状态机，每次新任务会自动清理上次任务状态并轮换内部密钥（`internal_key_var`），`end_parse_data_item` 结束后及时释放 `keymgr` 会话与临时密钥，安全支持常驻 Enclave 跨任务复用。
- **文件 OCALL 路径沙箱**：使用 `offchain_file_result` 或 Enclave 文件桥接 OCALL（`cxxfile_bridge`）时，仅允许相对路径或规范化后位于沙箱根目录（环境变量 `YPC_SGX_FILE_DIR`，未设置时为当前工作目录）之内的绝对路径，自动拒绝 `..` 目录穿越与越界符号链接。
- **签名协议与转发约束**：
  - 默认启用域分离、长度前缀且绑定 `model_hash` 的 **v2 签名协议**（`YPC_SIGNATURE_PROTOCOL_V2=ON`）；如需与旧版链上/链下校验端互通，可在编译时传 `-DYPC_SIGNATURE_PROTOCOL_V2=OFF` 切回 v1 兼容模式。
  - 使用 `yterminus --forward` 转发私钥时，默认必须通过 `--use-enclave-hash <64位十六进制 MRENCLAVE>` 绑定目标 Enclave，不再静默允许通配符转发（仅在显式指定 `--allow-any-enclave` 时放行）。
  - Enclave 日志中严禁打印私钥、原始明文数据、模型权重或未加密结果。

### 解析插件
新增一种数据格式的解析能力不需要修改 Fidelius，在自己的项目里编译一个解析插件即可，
见[开发 Fidelius 解析插件](./ParserPlugin_ZH.md)。

### 参考文档
- [Fidelius 编程](./pdf/programming.pdf)
- [Fidelius 高性能计算框架（HPDA）](./pdf/hpda.pdf)
- [Fidelius 数据托管场景](./pdf/delegation.pdf)
- [Fidelius 链下交付场景](./pdf/offchain.pdf)
- [Fidelius 多数据融合场景](./pdf/multi_stream.pdf)
- [Fidelius 复杂任务场景](./pdf/task_graph.pdf)
