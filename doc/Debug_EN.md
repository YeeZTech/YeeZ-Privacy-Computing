Compile Fidelius (Debug Simulation Mode)
------------------------
### Dependency
Fidelius Debug version does not have special hardware requirements, but requires installation of software dependencies.

- Make sure you have the following operating system:
  * Ubuntu 20.04+ LTS Server 64bits (18.04+ compatible)

- Install [SGX SDK](https://download.01.org/intel-sgx/latest/linux-latest/distro/) according to the specific operating system.

- Install dependencies (protobuf, glog, boost, cppconn, etc.):
```bash
sudo apt install build-essential ocaml ocamlbuild automake autoconf libtool wget python3 libssl-dev git cmake perl
sudo apt install libssl-dev libcurl4-openssl-dev protobuf-compiler libprotobuf-dev debhelper cmake reprepro unzip
sudo apt install mysql-server libgoogle-glog-dev libboost-all-dev libmysqlcppconn-dev
```

### Compile Fidelius
```bash
git clone --depth 1 https://github.com/YeeZTech/YeeZ-Privacy-Computing.git
cd YeeZ-Privacy-Computing && ./build.sh compile-project debug
```
> **Note**: `Debug` mode automatically generates ephemeral development signing keys under `build/debug/sgx_dev_keys/`, so no external signing key is required. For SGX hardware `PreRelease` or `Release` builds, see [Release_EN.md](./Release_EN.md).

Run Fidelius
------------------------
### Example (Use the Iris dataset as the data source to run the K-Means algorithm)
The K-Means clustering based on the Iris dataset is a very classic learning example in machine learning.

- Run example code:
```bash
cd YeeZ-Privacy-Computing/test/integrate
python3 test_iris.py
```

- Getting the following results indicates that the sample code has run successfully:
```text
$ result is :  ['0 -  (5.004082 ,3.416327 ,1.465306 ,0.244898) \n', '1 -  (5.883607 ,2.740984 ,4.388525 ,1.434426) \n', '2 -  (6.864864 ,3.067567 ,5.735135 ,2.059460) \n']
```
