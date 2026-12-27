# Build

**English** · [日本語](build.ja.md)　|　[Overview](../README.md) · **Build** · [Demos](demos.md) · [Basic usage](usage.md)

If you have the packaged application, go straight to [MCP server setup](usage.md#mcp-server) or [Demos](demos.md). The application and the demos have separate CMake projects. Run the commands below from the root of this repository.

## Build only the demos

Use CMake 3.20 or later, Ninja, and a C++20 compiler targeting the same CPU as the application. On Windows, use the x64 Developer PowerShell for Visual Studio 2022. On macOS, use a terminal running natively on the target CPU.

```sh
cmake -S examples -B out/demos -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build out/demos
cmake --install out/demos --prefix "$PWD/out/demo-files"
```

Copy the **contents** of `out/demo-files` to the [user data folder](demos.md). By default the build uses [PluginSDK](../PluginSDK). To use the SDK from a particular application package, pass `-DIVE_PLUGIN_SDK="/path/to/SDK/Reader/include"` to the first command.

## Build the application

### Prerequisites

- Git, CMake 3.28 or later, Ninja, and a C++23 compiler. The distribution builds use MSVC 2022 on Windows and Apple Clang on macOS.
- Qt 6 with Widgets, OpenGLWidgets, Network, and SVG. Build VTK against the same Qt installation with `GUISupportQt` enabled. Include VTK's third-party license files.
- rapidyaml (`ryml`) and [OpenADAPT](https://github.com/thayakawa-gh/OpenADAPT) with the prebuilt parsers below. CMake fetches QtNodes with `FetchContent` during configuration and builds it with the application.

The examples assume the OpenADAPT checkout is at `../OpenADAPT`. Replace `../deps/qt`, `../deps/vtk`, and `../deps/ryml` with the three installation prefixes. See the dependency scripts for [Windows](../.github/windows/dependencies.ps1) and [macOS](../.github/macos/dependencies.sh) for the versions and VTK modules used in CI.

### 1. Build the OpenADAPT parsers

Use [PrebuiltParserConfig.cmake](../IVE/PrebuiltParserConfig.cmake) to build the parsers for a single tree and for joins of two or three trees. Compiling one at a time limits peak memory use.

```sh
cmake -S ../OpenADAPT -B out/parser -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF -DENABLE_PREBUILT_PARSER=ON "-DPREBUILT_PARSER_CONFIG:FILEPATH=$PWD/IVE/PrebuiltParserConfig.cmake"
cmake --build out/parser --parallel 1
cmake --install out/parser --prefix "$PWD/out/openadapt"
```

### 2. Prepare the MCP server and configure the application

These examples use Python 3.12, as in the distribution builds. Run the block for your OS.

**Windows (Developer PowerShell)**

```powershell
python -m venv out/mcp
.\out\mcp\Scripts\python.exe -m pip install -r MCP/requirements.txt
cmake -S . -B out/ive -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_SCAN_FOR_MODULES=OFF -DBUILD_TESTING=OFF -DIVE_BUILD_MCP=ON "-DPython3_EXECUTABLE=$PWD/out/mcp/Scripts/python.exe" "-DOpenADAPT_DIR=$PWD/out/openadapt/cmake" "-DCMAKE_PREFIX_PATH=$PWD/../deps/qt;$PWD/../deps/vtk;$PWD/../deps/ryml"
```

`IVE_BUILD_MCP=ON` builds the server with the application. To omit the server, skip the Python setup, remove the `Python3_EXECUTABLE` argument, and set `-DIVE_BUILD_MCP=OFF`.

**macOS (Terminal)**

```sh
python3 -m venv out/mcp
out/mcp/bin/python -m pip install -r MCP/requirements.txt
cmake -S . -B out/ive -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_SCAN_FOR_MODULES=OFF -DBUILD_TESTING=OFF "-DOpenADAPT_DIR=$PWD/out/openadapt/cmake" "-DCMAKE_PREFIX_PATH=$PWD/../deps/qt;$PWD/../deps/vtk;$PWD/../deps/ryml"
```

On macOS you can run the server directly from the Python environment. The [packaging script](../.github/macos/package.sh) builds a standalone server, includes it in the app, and signs the bundle for distribution.

### 3. Build and install

```sh
cmake --build out/ive --target IVE
cmake --install out/ive --prefix "$PWD/out/install"
```

- **Windows** — Launch `out/install/ADAPT-IVE/Release/ADAPT-IVE.exe`. [Configure your AI client](usage.md#mcp-server) to run `ADAPT-IVE-MCP/ADAPT-IVE-MCP.exe` from the same installation directory.
- **macOS** — Launch `out/install/ADAPT-IVE.app`. For development, set the MCP command to `out/mcp/bin/python` and pass `MCP/server.py` and `out/install/ADAPT-IVE.app/Contents/MacOS/ADAPT-IVE` as two separate arguments in that order. Use absolute paths for all three.

## Distribution builds

The manual [Windows](../.github/workflows/windows.yml) and [macOS](../.github/workflows/macos.yml) workflows build separate application and demo ZIPs for each selected target. The demo Readers are built with the SDK extracted from the application ZIP. The verification step loads all four data files and checks the three workflows and the CMS calculation preset.
