# 构建

依赖：CMake 3.20+、C++23 编译器、libcurl、OpenSSL。头文件库优先用系统里的 nlohmann-json 和 argparse，找不到再从 GitHub 下载。

```bash
./build.sh
./build/gekddns version
```

FreeBSD 上建议先安装头文件库：

```bash
sudo pkg install nlohmann-json argparse
```

`./build-static.sh` 用 Docker 里的 Alpine 打静态链接的 Linux 二进制，需要本机有 Docker。

调试构建可以打开 AddressSanitizer 和 UBSan：`cmake -B build-asan -DENABLE_SANITIZERS=ON && cmake --build build-asan`。

[返回文档目录](catalog.md)
