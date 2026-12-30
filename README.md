  ![image](https://github.com/YeeZTech/YeeZ-Privacy-Computing/assets/5715598/0a388380-381e-4a49-b679-eb9c5c60cf26)

# Fidelius - 基于可信执行环境的熠智隐私计算中间件
English / [中文](doc/README_ZH.md)

# Fidelius - YeeZ Privacy Computing
## Introduction
Fidelius has launched an all-in-one privacy protection solution for data collaboration based on the idea of "data availability but not visible." This solution effectively ensures the consistency of original data, controllability of computing logic, correctness of computing results, and privacy protection.

The following figure describes the abstract process of data collaboration based on Fidelius. The participants include the data provider and the data user. Fidelius middleware runs on both the data provider and the data user, and the two parties interact with Fidelius to achieve data collaboration. The original data will not leave the Fidelius middleware of the data provider, fundamentally avoiding the problem of privacy data leakage.

<p align="center">
  <img src="doc/Fidelius-Infr.png" alt="drawing" width="61.8%"/>
</p>

In the figure, the trusted third party can choose to be a blockchain network. As the blockchain itself has characteristics such as a decentralized network and public verifiability, Fidelius can use it as a trusted transmission channel and data computing verification platform.

## Documentation
- [Fidelius: YeeZ Privacy Protection for Data Collaboration - A Blockchain based Solution](https://download.yeez.tech/doc/Fidelius_Introduction.pdf)
- [Build & Install Guide (PreRelease / Release)](./doc/Release_EN.md)
- [Build & Install Guide (Debug Simulation Mode)](./doc/Debug_EN.md)
- [Developer Guide](./doc/Developer_EN.md)
- [Parser Plugin Development (ZH)](./doc/ParserPlugin_ZH.md)
- [CMake Build Reference (ZH)](./doc/Compile-ZH.md)

## Publication
The Fidelius system is described in the following publication:

Wang, Chenmin, Chunhua Su, Zhenxing Hu, Xuepeng Fan, and Yulong Zeng. "Fidelius: A Novel Secure Data Analysis Framework Leveraging Intel SGX and Blockchain." Proceedings of the 7th ACM International Symposium on Blockchain and Secure Critical Infrastructure, 1-9, 2025.

```bibtex
@inproceedings{wang2025fidelius,
  title={Fidelius: A Novel Secure Data Analysis Framework Leveraging Intel SGX and Blockchain},
  author={Wang, Chenmin and Su, Chunhua and Hu, Zhenxing and Fan, Xuepeng and Zeng, Yulong},
  booktitle={Proceedings of the 7th ACM International Symposium on Blockchain and Secure Critical Infrastructure},
  pages={1--9},
  year={2025}
}
```

## Quick Start
Fidelius runs on Intel SGX and requires confirmation that the hardware environment is equipped with a supported central processing unit (CPU), BIOS settings, and the installation of drivers and related software. Even without the required hardware environment, the debug simulation version can still run after installing the Intel SGX SDK.

- **SGX Hardware (`PreRelease` / `Release`)**: Please refer to [Release_EN.md](./doc/Release_EN.md) to compile and run Fidelius. Note that repository signing keys have been removed for security; `PreRelease` requires external separated `KEYMGR`/`APPLET` signing keys (or explicit `YPC_ALLOW_EPHEMERAL_DEV_KEYS=ON` for local testing), and `Release` uses two-step offline signing.
- **Simulation Mode (`Debug`, no SGX hardware required)**: Please refer to [Debug_EN.md](./doc/Debug_EN.md).
- **Requirements & Security Highlights**: Requires CMake >= 3.15. KeyMgr enforces a compiled-in `YPC_TRUSTED_APPLET_MRSIGNER` baseline (runtime `set_access_control_policy` only tightens it), defaults to the v2 domain-separated signature protocol (`YPC_SIGNATURE_PROTOCOL_V2=ON`), isolates stdeth/GMSSL sealed keys via separate SGX AADs, and implements RFC 8998 / GB/T 36624 / NIST SP 800-38D SM4-GCM alongside GB/T 32918.2 SM2 `ZA` signing.

## Advanced Use
- [developer documentation](./doc/Developer_EN.md)
- [parser plugin development (ZH)](./doc/ParserPlugin_ZH.md)
- [doxygen documentation](https://doc-fidelius.yeez.tech/index.html)
- [wiki documentation](https://doc-dianshu.yeez.tech/index.php/Fidelius)

## License
The `YeeZ-Privacy-Computing` library (i.e. all code outside of the `toolkit` directory) is licensed under the [Apache License 2.0](https://www.apache.org/licenses/LICENSE-2.0), also included in our repository in the `COPYING.APACHE` file.

The `YeeZ-Privacy-Computing` binaries (i.e. all code inside of the `toolkit` directory) is licensed under the [GNU General Public License v3.0](https://www.gnu.org/licenses/gpl-3.0.en.html), also included in our repository in the `COPYING` file.

## How to contribute
If you want to contribute to this project, feel free to create an issue at our Issue page (e.g., documentation, new idea and proposal).

This is an active open source project for everyone, and we are open to everyone who wants to use this system or contribute to it.
## Contributors
<a href="https://github.com/YeeZTech/YeeZ-Privacy-Computing/graphs/contributors">
  <img src="https://contrib.rocks/image?repo=YeeZTech/YeeZ-Privacy-Computing" />
</a>

Made with [contrib.rocks](https://contrib.rocks).

## Community

- Wechat Official Account:
- <img width="213" alt="CleanShot 2023-02-02 at 14 21 19@2x" src="https://user-images.githubusercontent.com/5715598/216247527-d60fbcc1-0de8-4a6c-88ba-9a1f51f903fc.png">
