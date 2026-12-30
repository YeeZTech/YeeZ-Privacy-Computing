# 编译 Fidelius

注意：本文内容仅适合 Fidelius 的开发者，如果您只是需要使用 Fidelius 或基于 Fidelius 进行开发，请直接安装二进制文件或参考 [Release_ZH.md](./Release_ZH.md)！

## 简介
Fidelius 的构建系统使用 CMake（>= 3.15），根目录提供便捷脚本 `build.sh`。

## 获取源代码

```bash
git clone https://github.com/YeeZTech/YeeZ-Privacy-Computing.git
cd YeeZ-Privacy-Computing
git submodule update --init
```

## 编译 Fidelius

### 1. 编译 Debug 版本（仿真模式，无需 SGX 硬件）

`Debug` 模式会自动在构建目录生成临时开发签名私钥：

```bash
# 使用 build.sh
./build.sh compile-project debug

# 或直接使用 CMake
cmake -DCMAKE_BUILD_TYPE=Debug -DSGX_MODE=Debug -DSGX_HW=OFF -S . -B ./build/debug
cmake --build ./build/debug -j
```

### 2. 编译 PreRelease / Release 版本（SGX 硬件模式）

为避免公开共享私钥风险，仓库中已移除所有内置 `.pem` 签名私钥，并强制区分 `KEYMGR` 与 `APPLET` 签名角色。`PreRelease` 模式下未配置私钥且未显式开启临时私钥开关时，CMake 将直接报错中止（Fail-Fast）。请按实际使用场景选择以下三种方案：

#### 场景 A：本地开发 / 测试（临时测试私钥，不兼容存量历史 key）
```bash
# 使用 build.sh（环境变量方式）
YPC_ALLOW_EPHEMERAL_DEV_KEYS=ON ./build.sh compile-project prerelease

# 或使用 build.sh（透传 CMake 参数）
./build.sh compile-project prerelease -DYPC_ALLOW_EPHEMERAL_DEV_KEYS=ON

# 或直接使用 CMake
cmake -DCMAKE_BUILD_TYPE=RelWithDebInfo -DYPC_ALLOW_EPHEMERAL_DEV_KEYS=ON -S . -B ./build/prerelease
cmake --build ./build/prerelease -j
```
> 临时私钥位于 `build/prerelease/sgx_dev_keys/`，清空构建目录后会重新生成并改变 `MRSIGNER`，仅限本地测试。

#### 场景 B：PreRelease 外置分离私钥（预发环境 / 兼容已有存量 key pair）
在仓库外准备两把独立 RSA-3072（`e=3`）私钥（`chmod 600`）；其中 `YPC_KEYMGR_SIGN_KEY` 指向原有 `keymgr` 私钥时，可 100% 兼容历史 `ISVSVN=0` 密封的密钥：
```bash
# 生成独立 applet 私钥示例
mkdir -p ~/.ypc-keys && chmod 700 ~/.ypc-keys
openssl genrsa -out ~/.ypc-keys/applet_private.pem -3 3072 && chmod 600 ~/.ypc-keys/applet_private.pem

# 使用 build.sh（环境变量方式）
export YPC_KEYMGR_SIGN_KEY="$HOME/.ypc-keys/keymgr_private.pem"
export YPC_APPLET_SIGN_KEY="$HOME/.ypc-keys/applet_private.pem"
./build.sh compile-project prerelease

# 或直接使用 CMake
cmake -DCMAKE_BUILD_TYPE=RelWithDebInfo   -DYPC_KEYMGR_SIGN_KEY="$HOME/.ypc-keys/keymgr_private.pem"   -DYPC_APPLET_SIGN_KEY="$HOME/.ypc-keys/applet_private.pem"   -S . -B ./build/prerelease
cmake --build ./build/prerelease -j
```

#### 场景 C：Release 生产两步离线签名（构建机无需私钥）
1. 在离线签名机导出 `keymgr_public_key.pem` 与 `applet_public_key.pem` 并计算各自的 64 位十六进制 `MRSIGNER`（计算命令见 [Release_ZH.md](./Release_ZH.md)）。
2. 在构建机编译并导出待签哈希至 `./hash_hex`：
```bash
./build.sh compile-project release   -DYPC_TRUSTED_KEYMGR_MRSIGNER="<64-hex-keymgr-mrsigner>"   -DYPC_TRUSTED_APPLET_MRSIGNER="<64-hex-applet-mrsigner>"
```
3. 将 `./hash_hex` 传至离线签名机，用双分离私钥签名：
```bash
./build.sh sign-enclave-hash /secure/keymgr_private.pem /secure/applet_private.pem ./hash_hex
```
4. 将签名结果传回构建机，合成 `lib/*.signed.so` 并安装：
```bash
./build.sh create-signed-so ./hash_hex
cmake --install build/release
```

### 常用 CMake / 环境变量说明
- `SGX_MODE`：`Debug`、`PreRelease`、`Release`（由 `CMAKE_BUILD_TYPE` 自动映射：`Debug` -> `Debug`，`RelWithDebInfo` -> `PreRelease`，`Release` -> `Release`）。
- `YPC_KEYMGR_SIGN_KEY` / `YPC_APPLET_SIGN_KEY`：支持 `-D...` 或同名环境变量传入外部签名私钥。
- `YPC_ALLOW_EPHEMERAL_DEV_KEYS`：默认 `OFF`，支持 `-D...=ON` 或同名环境变量在 `PreRelease` 启用临时测试私钥。
- `YPC_SIGNATURE_PROTOCOL_V2`：默认 `ON`（域分离 + `model_hash` 绑定），设为 `OFF` 可切回 v1 兼容模式。
- `YPC_TRUSTED_KEYMGR_MRSIGNER` / `YPC_TRUSTED_APPLET_MRSIGNER`：`Release` 两步离线双私钥签名时分别指定受信任的 64 位十六进制 `MRSIGNER`。
- `YPC_SGX_LVI_MITIGATION`：默认 `AUTO`（检测到支持 `-mlfence-after-load=yes` 的 binutils 时自动开启 `LOAD` 缓解，可选 `LOAD`/`CF`/`OFF`）。
- `FID_REGISTRY_SIGN_KEY` / `FID_REGISTRY_TRUSTED_PUBKEY_FILE`：构建期自动签名解析器注册表片段，以及固化 `fid_analyzer` 默认验签公钥（详见 [ParserPlugin_ZH.md](./ParserPlugin_ZH.md)）。
- `YPC_BUILD_TESTS`：`Debug` 模式默认 `ON`，非 `Debug` 模式默认 `OFF`，可按需在任意构建模式下启用单元测试。
- `YPC_ENABLE_CLANG_TIDY`：默认 `ON`，控制宿主机 C++ 目标编译期 `clang-tidy` 静态检查。

> **注意（共享输出目录）**：`Debug` 与 `PreRelease`/`Release` 默认共用源码根目录下的 `lib/` 和 `bin/` 输出目录。在同一仓库切换构建模式前，建议先清理旧产物（`rm -f lib/lib*.a lib/lib*.so* lib/*.signed.so`），避免仿真与硬件 Enclave 或静态库混链。

## 测试

### 单元测试
使用 CTest 运行所有单元测试：
```bash
cd ./build/debug
ctest
```
也可以在 `bin/` 目录下执行相应的测试程序。

### 测试覆盖
在已经安装了 `lcov` 的情况下，会在 `CMAKE_BUILD_TYPE` 为 `Debug` 时自动开启测试覆盖功能，可以执行：
```bash
cmake --build ./build/debug -t coverage
```
获得测试覆盖报告（位于 `build/debug/coverage/index.html`），可以使用浏览器打开该报告。

### CDash
可以使用如下命令生成一份测试报告，并将测试报告上传至 [CDash](https://my.cdash.org/index.php?project=Fidelius)：

仅提交测试报告时的命令如下：
```bash
cd build/debug && ctest --dashboard Experimental
```
同时进行构建、测试及提交测试报告的命令如下：
```bash
cmake --build ./build/debug --target Experimental
```

## 安装
在生成编译脚本时，可以通过 `-DCMAKE_INSTALL_PREFIX` 指定安装目录（使用 `build.sh` 时可通过环境变量 `YPC_INSTALL_PREFIX` 指定，默认为 `$HOME/install`）。

可以同时安装 `Debug` 版本和 `Release` 版本，安装文件不会冲突。

## 打包
使用 CPack 进行打包：
```bash
cd ./build/debug && cpack -G "DEB;7Z;ZIP"
```
生产 Debian 打包可使用脚本 [tools/build_deb.sh](../tools/build_deb.sh)（支持 `--keymgr-sign-key` / `--applet-sign-key` 分离私钥以及 `--prepare-signing` / `--signing-dir` 两步离线签名）。

## FAQ

1. Q: 每次构建 CMake 时 GoogleTest 的检查太慢

   A: 每次构建脚本时，都会检查 GoogleTest 是否更新了，在网络状况不太好的情况下，会比较慢。可以在另一个目录下 clone 整个 GoogleTest，然后将这个目录配置到环境变量 `GTEST_REPO` 中，例如：
   `export GTEST_REPO=/home/user/git/googletest`
