# ビルド

[English](build.md) · **日本語**　|　[概要](../README.ja.md) · **ビルド** · [デモ](demos.ja.md) · [基本操作](usage.ja.md)

配布版を使う場合は、[MCP サーバーの設定](usage.ja.md#mcp-サーバー) または [デモの導入](demos.ja.md) に進んでください。本体とデモは別々の CMake プロジェクトです。以下のコマンドは、このリポジトリのルートで実行します。

## デモだけをビルドする

CMake 3.20 以上、Ninja、本体と同じ CPU 向けの C++20 コンパイラを使います。Windows では Visual Studio 2022 の x64 開発者用 PowerShell、macOS では対象の CPU でネイティブ動作するターミナルを開きます。

```sh
cmake -S examples -B out/demos -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build out/demos
cmake --install out/demos --prefix "$PWD/out/demo-files"
```

`out/demo-files` の**中身**を [ユーザーデータフォルダー](demos.ja.md) にコピーします。既定ではリポジトリ内の [PluginSDK](../PluginSDK) を使います。特定の配布版に付属する SDK を使う場合は、最初のコマンドに `-DIVE_PLUGIN_SDK="/path/to/SDK/Reader/include"` を追加してください。

## 本体をビルドする

### 必要なもの

- Git、CMake 3.28 以上、Ninja、C++23 コンパイラ。配布版には Windows で MSVC 2022、macOS で Apple Clang を使います。
- Widgets、OpenGLWidgets、Network、SVG を含む Qt 6。VTK は同じ Qt を使って `GUISupportQt` を有効にし、サードパーティーのライセンスファイルも含めてインストールします。
- rapidyaml（`ryml`）と、以下の手順でパーサーをビルドした [OpenADAPT](https://github.com/thayakawa-gh/OpenADAPT)。QtNodes は CMake の構成時に `FetchContent` で取得し、本体と一緒にビルドします。

ここでは OpenADAPT のソースが `../OpenADAPT` にあるとします。`../deps/qt`、`../deps/vtk`、`../deps/ryml` は、それぞれのインストール先に置き換えてください。配布版の依存ライブラリのバージョンと VTK のモジュール一覧は、[Windows](../.github/windows/dependencies.ps1) と [macOS](../.github/macos/dependencies.sh) のスクリプトで確認できます。

### 1. OpenADAPT のパーサーをビルドする

[PrebuiltParserConfig.cmake](../IVE/PrebuiltParserConfig.cmake) を指定し、単一の Tree 用と、2入力・3入力の Join 用のパーサーを作ります。メモリ使用量を抑えるため、1つずつコンパイルします。

```sh
cmake -S ../OpenADAPT -B out/parser -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF -DENABLE_PREBUILT_PARSER=ON "-DPREBUILT_PARSER_CONFIG:FILEPATH=$PWD/IVE/PrebuiltParserConfig.cmake"
cmake --build out/parser --parallel 1
cmake --install out/parser --prefix "$PWD/out/openadapt"
```

### 2. MCP サーバーの準備と本体の構成

以下では配布版のビルドと同じく Python 3.12 を使います。OS に合わせてどちらか一方を実行してください。

**Windows（開発者用 PowerShell）**

```powershell
python -m venv out/mcp
.\out\mcp\Scripts\python.exe -m pip install -r MCP/requirements.txt
cmake -S . -B out/ive -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_SCAN_FOR_MODULES=OFF -DBUILD_TESTING=OFF -DIVE_BUILD_MCP=ON "-DPython3_EXECUTABLE=$PWD/out/mcp/Scripts/python.exe" "-DOpenADAPT_DIR=$PWD/out/openadapt/cmake" "-DCMAKE_PREFIX_PATH=$PWD/../deps/qt;$PWD/../deps/vtk;$PWD/../deps/ryml"
```

`IVE_BUILD_MCP=ON` で本体と一緒にサーバーをビルドします。省く場合は Python の準備と `Python3_EXECUTABLE` の指定を省略し、`-DIVE_BUILD_MCP=OFF` に変更します。

**macOS（ターミナル）**

```sh
python3 -m venv out/mcp
out/mcp/bin/python -m pip install -r MCP/requirements.txt
cmake -S . -B out/ive -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_SCAN_FOR_MODULES=OFF -DBUILD_TESTING=OFF "-DOpenADAPT_DIR=$PWD/out/openadapt/cmake" "-DCMAKE_PREFIX_PATH=$PWD/../deps/qt;$PWD/../deps/vtk;$PWD/../deps/ryml"
```

macOS では Python 環境からサーバーを直接起動できます。配布版では [パッケージ作成時](../.github/macos/package.sh) にサーバーを実行ファイルに変換してアプリに同梱し、署名します。

### 3. ビルドとインストール

```sh
cmake --build out/ive --target IVE
cmake --install out/ive --prefix "$PWD/out/install"
```

- **Windows** では `out/install/ADAPT-IVE/Release/ADAPT-IVE.exe` を起動します。同じフォルダーの `ADAPT-IVE-MCP/ADAPT-IVE-MCP.exe` を [AI クライアントに登録](usage.ja.md#mcp-サーバー) します。
- **macOS** では `out/install/ADAPT-IVE.app` を起動します。開発用の MCP 設定では `out/mcp/bin/python` を起動コマンドに、`MCP/server.py` と `out/install/ADAPT-IVE.app/Contents/MacOS/ADAPT-IVE` をこの順に別々の引数として指定します。3つとも絶対パスにしてください。

## 配布版のビルド

[Windows](../.github/workflows/windows.yml) と [macOS](../.github/workflows/macos.yml) の GitHub Actions を手動で実行すると、対象の OS・CPU ごとに本体とデモの ZIP が別々に生成されます。デモの Reader は本体 ZIP から展開した SDK でビルドします。検証工程では、4つのデータファイルを読み込み、3つの Workflow と CMS の計算プリセットの構文を確認します。
