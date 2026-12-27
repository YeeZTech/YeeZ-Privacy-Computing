编译 Fidelius（Debug 仿真模式）
------------------------
### 软件依赖
Fidelius Debug 版本不对硬件有特殊要求，但需要安装软件依赖。

- 确保拥有如下操作系统：
  * Ubuntu 20.04+ LTS Server 64bits（兼容 18.04+）

- 根据具体操作系统，安装 [SGX SDK](https://download.01.org/intel-sgx/latest/linux-latest/distro/)。

- 安装依赖工具（protobuf，glog，boost，cppconn 等）：
```bash
sudo apt install build-essential ocaml ocamlbuild automake autoconf libtool wget python3 libssl-dev git cmake perl
sudo apt install libssl-dev libcurl4-openssl-dev protobuf-compiler libprotobuf-dev debhelper cmake reprepro unzip
sudo apt install mysql-server libgoogle-glog-dev libboost-all-dev libmysqlcppconn-dev
```

### 编译 Fidelius
```bash
git clone --depth 1 https://github.com/YeeZTech/YeeZ-Privacy-Computing.git
cd YeeZ-Privacy-Computing && ./build.sh compile-project debug
```
> **说明**：`Debug` 模式会自动在 `build/debug/sgx_dev_keys/` 下生成临时开发签名私钥，无需手工配置私钥。如需在 SGX 硬件环境编译 `PreRelease` 或 `Release` 版本，请参考 [Release_ZH.md](./Release_ZH.md)。

运行 Fidelius
------------------------
### 示例（使用 Iris 数据集作为数据源，运行 K-Means 算法）
基于 Iris 数据集的 K-Means 聚类是机器学习中一个非常经典的学习示例。

- 运行示例代码：
```bash
cd YeeZ-Privacy-Computing/test/integrate
python3 test_iris.py
```

- 得到以下结果，表示示例代码运行成功：
```text
$ result is :  ['0 -  (5.004082 ,3.416327 ,1.465306 ,0.244898) \n', '1 -  (5.883607 ,2.740984 ,4.388525 ,1.434426) \n', '2 -  (6.864864 ,3.067567 ,5.735135 ,2.059460) \n']
```
