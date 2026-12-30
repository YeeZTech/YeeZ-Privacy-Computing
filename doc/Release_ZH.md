编译安装 Fidelius
------------------------
### 环境依赖

- 确保拥有如下操作系统：

  * Ubuntu 20.04 LTS Server 64bits

- 确保 BIOS 和 CPU 启用 SGX，请遵循 [SGX-hardware](https://github.com/ayeks/SGX-hardware) 中的 [README](https://github.com/ayeks/SGX-hardware/blob/master/README.md) 。或直接使用如下方式进行确认：
```bash
git clone --depth 1 --branch ayeks-patch-1 https://github.com/ayeks/SGX-hardware.git
cd SGX-hardware
gcc test-sgx.c -o test-sgx
./test-sgx
```
若其中包括如下，则 Intel SGX 的硬件配置是符合的。
```text
...
sgx available: 1
sgx launch control: 1

...
sgx 1 supported: 1
sgx 2 supported: 0
...
```
若 `sgx available` 字段为 `0`，则 CPU 本身不支持 Intel SGX；若 `sgx 1 supported` 字段为 `0`，则说明 BIOS 不支持或未开启 Intel SGX 功能。为了能够执行 Intel SGX 的程序，还需要按照下一步正确安装 Intel SGX SDK。

- 按照 linux-sgx 项目中 [README](https://github.com/intel/linux-sgx/blob/master/README.md) 文档进行编译并安装 `Intel(R) SGX` 驱动、`SDK` 和 `PSW`。注意：硬件环境不支持 SGX 的情况下无法安装 `PSW`。

- 安装依赖工具（protobuf，glog，boost，cppconn 等）：
```bash
sudo apt install build-essential ocaml ocamlbuild automake autoconf libtool wget python3 libssl-dev git cmake perl
sudo apt install libssl-dev libcurl4-openssl-dev protobuf-compiler libprotobuf-dev debhelper cmake reprepro unzip
sudo apt install mysql-server libgoogle-glog-dev libboost-all-dev libmysqlcppconn-dev
```

### 编译安装 Fidelius

```bash
git clone --depth 1 https://github.com/YeeZTech/YeeZ-Privacy-Computing.git
cd YeeZ-Privacy-Computing
```

> **安全说明（SGX Enclave 签名私钥管理）**：
> 为避免公开共享私钥导致签名伪造与密钥泄露风险，本仓库已移除所有内置的 `.pem` 签名私钥，并强制区分 `KEYMGR` 与 `APPLET` 两类 Enclave 的签名角色：
> - **`Debug` 模式**（无 SGX 硬件 / 仿真模式）：自动在构建目录生成临时开发私钥，直接执行 `./build.sh compile-project debug` 即可。
> - **`PreRelease` 模式**（有 SGX 硬件，开发/测试/预发）：默认启用 **Fail-Fast 保护**，未配置签名私钥且未显式开启临时私钥开关时将直接中止配置，需按下方**场景 A** 或**场景 B** 执行。
> - **`Release` 模式**（生产发布）：采用两步离线签名流程，构建机不接触任何签名私钥，按下方**场景 C** 执行。
>
> `build.sh` 支持通过环境变量或直接在命令行末尾追加 `-D...` 参数透传给 CMake（命令行参数优先级高于环境变量）；默认安装目录为 `YPC_INSTALL_PREFIX`（默认 `$HOME/install`）。

#### Debug 模式（无 SGX 硬件环境）
若 `sgx available` 为 `0`，使用仿真模式编译：
```bash
./build.sh compile-project debug
```

#### 场景 A：PreRelease 本地开发 / 测试（使用临时测试私钥）
适用于本地功能调试与集成测试，**不需要**解封机器上已有历史密钥（sealed key）：

方式 1（环境变量，推荐）：
```bash
YPC_ALLOW_EPHEMERAL_DEV_KEYS=ON ./build.sh compile-project prerelease
```

方式 2（`build.sh` 透传 CMake 参数）：
```bash
./build.sh compile-project prerelease -DYPC_ALLOW_EPHEMERAL_DEV_KEYS=ON
```

方式 3（直接调用 CMake）：
```bash
cmake -DCMAKE_INSTALL_PREFIX="$HOME/install" -DCMAKE_BUILD_TYPE=RelWithDebInfo   -DYPC_ALLOW_EPHEMERAL_DEV_KEYS=ON -B build/prerelease
cmake --build build/prerelease -j
cmake --install build/prerelease
```

> **注意**：临时私钥保存在 `build/prerelease/sgx_dev_keys/` 下（`keymgr_dev_private.pem` 与 `applet_dev_private.pem`）。每次清理 `build/prerelease` 重新构建时都会生成新的随机私钥，导致 `MRSIGNER` 变化，因此**无法**解封之前旧 `keymgr` 密封的存量密钥，且**严禁**用于生产环境。

#### 场景 B：PreRelease 外置分离私钥（预发环境 / 兼容存量历史密钥）
适用于预发环境，或需要在保留现有 `keymgr` 存量密钥（如 `./bin/keymgr_tool --list` 中的历史 key pair）的前提下重新编译：

1. 在**仓库外部**安全目录准备两把独立的 RSA-3072（`e=3`）签名私钥（严禁提交至 Git）：
```bash
mkdir -p ~/.ypc-keys && chmod 700 ~/.ypc-keys

# 若是全新部署，生成独立的 keymgr 私钥；
# 若需兼容已有历史 key pair，请将原有妥善保管的 keymgr 私钥放到 ~/.ypc-keys/keymgr_private.pem
openssl genrsa -out ~/.ypc-keys/keymgr_private.pem -3 3072 && chmod 600 ~/.ypc-keys/keymgr_private.pem

# 为业务分析 Applet 生成独立私钥（与 keymgr 私钥隔离）
openssl genrsa -out ~/.ypc-keys/applet_private.pem -3 3072 && chmod 600 ~/.ypc-keys/applet_private.pem
```

2. 通过环境变量或命令行参数传入两把私钥进行编译：

方式 1（环境变量，可写入受控的 shell profile 后直接运行 `./build.sh compile-project prerelease`）：
```bash
export YPC_KEYMGR_SIGN_KEY="$HOME/.ypc-keys/keymgr_private.pem"
export YPC_APPLET_SIGN_KEY="$HOME/.ypc-keys/applet_private.pem"
./build.sh compile-project prerelease
```

方式 2（`build.sh` 命令行透传参数）：
```bash
./build.sh compile-project prerelease   -DYPC_KEYMGR_SIGN_KEY="$HOME/.ypc-keys/keymgr_private.pem"   -DYPC_APPLET_SIGN_KEY="$HOME/.ypc-keys/applet_private.pem"
```

方式 3（直接调用 CMake）：
```bash
cmake -DCMAKE_INSTALL_PREFIX="$HOME/install" -DCMAKE_BUILD_TYPE=RelWithDebInfo   -DYPC_KEYMGR_SIGN_KEY="$HOME/.ypc-keys/keymgr_private.pem"   -DYPC_APPLET_SIGN_KEY="$HOME/.ypc-keys/applet_private.pem"   -B build/prerelease
cmake --build build/prerelease -j
cmake --install build/prerelease
```

> **兼容性提示**：新版本 `keymgr` 默认配置为 `ProdID=0, ISVSVN=1`。只要 `YPC_KEYMGR_SIGN_KEY` 使用原 `keymgr` 签名私钥（保持相同 `MRSIGNER`），即可直接兼容并解封历史 `ISVSVN=0` 密封的密钥；业务 Applet 默认配置为 `ProdID=2, ISVSVN=1`，并在构建时自动完成双 `MRSIGNER` 互信配置。
>
> **信任策略与算法说明**：
> - **KeyMgr 强制签名者基线**：`YPC_TRUSTED_APPLET_MRSIGNER` 作为强制信任基线编译进 `keymgr`；运行时通过 `set_access_control_policy` 下发的白名单/黑名单仅在此基线内做**交集收紧**，无法放宽至未授权签名者。
> - **国密（GMSSL）合规说明**：SM4-GCM 采用标准右移 GHASH 乘法与 `inc32` 计数器（符合 RFC 8998 / GB/T 36624 / NIST SP 800-38D）；SM2 签名支持含用户标识 `ZA` 的 GB/T 32918.2 规范（64 字节裸 `r||s` 编码）；`keymgr`（stdeth）与 `keymgr_gmssl` 使用独立 SGX 密封 AAD 隔离密钥。
> - **Gas 计量字段**：`m_cost_gas` 当前为保留字段，结果签名中固定为 `0`。
> - **切换构建模式**：`Debug` 与 `PreRelease`/`Release` 共用源码目录下 `lib/` 与 `bin/`，切换模式前请先清理旧库与 `.signed.so`（`rm -f lib/lib*.a lib/lib*.so* lib/*.signed.so`）。

#### 场景 C：Release 生产两步离线签名（构建机零私钥）
适用于生产发布环境，私钥仅保存在离线签名机/HSM 中，构建机只接触公钥及待签哈希：

1. **在离线签名机上**准备两把独立私钥，导出对应公钥并计算各自的 64 位十六进制 `MRSIGNER`（可将公钥与 `MRSIGNER` 安全复制到构建机）：
```bash
# 导出公钥
openssl rsa -in /secure/keymgr_private.pem -pubout -out keymgr_public_key.pem
openssl rsa -in /secure/applet_private.pem -pubout -out applet_public_key.pem

# 计算 MRSIGNER（SHA256(384字节小端模数)）
KEYMGR_MRSIGNER=$(python3 -c "import hashlib,subprocess; m=bytes.fromhex(subprocess.check_output(['openssl','rsa','-pubin','-in','keymgr_public_key.pem','-modulus','-noout'],text=True).split('=',1)[1].strip()); assert len(m)==384; print(hashlib.sha256(m[::-1]).hexdigest())")
APPLET_MRSIGNER=$(python3 -c "import hashlib,subprocess; m=bytes.fromhex(subprocess.check_output(['openssl','rsa','-pubin','-in','applet_public_key.pem','-modulus','-noout'],text=True).split('=',1)[1].strip()); assert len(m)==384; print(hashlib.sha256(m[::-1]).hexdigest())")
echo "KEYMGR_MRSIGNER=$KEYMGR_MRSIGNER"
echo "APPLET_MRSIGNER=$APPLET_MRSIGNER"
```

2. **在构建机上**以 `release` 模式编译并导出待签哈希至 `./hash_hex`（构建机无需任何私钥；使用分离私钥时必须传入两个受信任 `MRSIGNER`）：
```bash
./build.sh compile-project release   -DYPC_TRUSTED_KEYMGR_MRSIGNER="$KEYMGR_MRSIGNER"   -DYPC_TRUSTED_APPLET_MRSIGNER="$APPLET_MRSIGNER"
```
*(也可以通过环境变量 `YPC_TRUSTED_KEYMGR_MRSIGNER` / `YPC_TRUSTED_APPLET_MRSIGNER` 传入。若采用兼容旧版的单私钥签名方案，可省略这两个参数。)*

3. 将 `./hash_hex` 目录传输至**离线签名机**，使用双分离私钥完成离线签名（生成 `*_sig.hex` 与 `keymgr_public_key.pem`、`applet_public_key.pem`）：
```bash
./build.sh sign-enclave-hash /secure/keymgr_private.pem /secure/applet_private.pem ./hash_hex
```

4. 将签名后的 `./hash_hex` 传回**构建机**，合成为最终已签名 Enclave（`lib/*.signed.so`）并安装：
```bash
./build.sh create-signed-so ./hash_hex
cmake --install build/release
```
*(若需通过 `fid_analyzer` 运行内置示例 Enclave，可在 `create-signed-so` 后刷新对应 `<target>-parser-registry` 目标再执行 `cmake --install build/release`，生产环境建议配合 `tools/sign_parser_registry.sh` 对注册表片段签名；详见 [ParserPlugin_ZH.md](./ParserPlugin_ZH.md)。)*

> 如需构建 Debian 安装包，可使用仓库打包脚本 [tools/build_deb.sh](../tools/build_deb.sh)（支持 `--prepare-signing` / `--signing-dir` 两步离线签名）。

#### 常用可选构建环境变量 / CMake 参数
| 参数 / 环境变量 | 默认值 | 说明 |
| --- | --- | --- |
| `YPC_INSTALL_PREFIX` | `$HOME/install` | `build.sh` 安装前缀目录（对应 `-DCMAKE_INSTALL_PREFIX`） |
| `YPC_KEYMGR_SIGN_KEY` | 空 | `KEYMGR` 类 Enclave 的外部 RSA-3072 签名私钥路径 |
| `YPC_APPLET_SIGN_KEY` | 空 | `APPLET` 类 Enclave 的外部 RSA-3072 签名私钥路径 |
| `YPC_ALLOW_EPHEMERAL_DEV_KEYS` | `OFF` | 设为 `ON` 时允许在 `PreRelease` 模式下生成临时开发私钥 |
| `YPC_TRUSTED_KEYMGR_MRSIGNER` | 自动推导 | Release 离线双私钥签名时指定的受信任 `keymgr` 64 位十六进制 `MRSIGNER` |
| `YPC_TRUSTED_APPLET_MRSIGNER` | 自动推导 | Release 离线双私钥签名时指定的受信任 `applet` 64 位十六进制 `MRSIGNER` |
| `YPC_SIGNATURE_PROTOCOL_V2` | `ON` | 域分离 v2 签名协议（绑定 `model_hash`）；设为 `OFF` 可回退 v1 兼容模式 |
| `YPC_SGX_LVI_MITIGATION` | `AUTO` | Intel SGX LVI（CVE-2020-0551）缓解级别：`AUTO` / `LOAD` / `CF` / `OFF` |
| `YPC_BUILD_TESTS` | Debug=`ON` / 其余=`OFF` | 是否编译单元测试（含 `gtest_keymgr`、`gtest_core`、`gtest_registry` 等） |
| `YPC_ENABLE_CLANG_TIDY` | `ON` | 宿主机 C++ 目标编译期是否启用 `clang-tidy` 静态检查 |


运行 Fidelius
------------------------
### 示例（使用 Iris 数据集作为数据源，运行 K-Means 算法）
基于 Iris 数据集的 K-Means 聚类是机器学习中一个非常经典的学习示例。
- 下载示例代码：
```bash
git clone --depth 1 https://github.com/YeeZTech/YPC-algo-example.git
```

- 编译示例代码：
```bash
cd YPC-algo-example && mkdir -p build && cd build
cmake -DCMAKE_PREFIX_PATH="$YPC_INSTALL_DIR/lib/cmake" -DCMAKE_BUILD_TYPE="$BUILD_TYPE" ..
make -j8
```
**注意**：`$YPC_INSTALL_DIR` 为 Fidelius 组件安装路径，`build.sh` 默认安装到 `$HOME/install`。若以 debug 模式编译，将 `$BUILD_TYPE` 设置为 `Debug`；否则，将 `$BUILD_TYPE` 设置为 `RelWithDebInfo`。

- 运行示例代码：
```bash
cd YPC-algo-example/integrate && python3 test_iris.py
```

- 得到以下结果，表示示例代码运行成功：
```text
$ result is :  ['0 -  (5.004082 ,3.416327 ,1.465306 ,0.244898) \n', '1 -  (5.883607 ,2.740984 ,4.388525 ,1.434426) \n', '2 -  (6.864864 ,3.067567 ,5.735135 ,2.059460) \n']
```
