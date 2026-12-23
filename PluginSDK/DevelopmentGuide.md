# Reader の開発と検証

新しいファイルへの対応を依頼されたら、Reader と、そのデータに合った描画用 Workflow を一緒に検討します。
IVE の画面を開く前に、この SDK と ADAPT-IVE-ReaderCheck だけで読込結果を検証できます。
MCP の `get_development_guide("reader")` はこの手引きと、ヘッダー・API 仕様・サンプル・試験プログラムの絶対パスを返します。

## 1. 形式と表示目的の確認

- 仕様書、既存の読込コード、実ファイルを照合します。バイナリでは版、バイト順、整数幅、パディング、件数、可変長部分、終端を確認します。
  テキストでは文字コード、区切り、コメント、欠損値の規則を確認します。サンプルだけから確定できない点はユーザーに確認します。
- フレーム → 点群 → 点などの親子関係と元の識別子を保ちます。ファイル全体に共通の値はトップ（−1層）に置けます。
  一つの親子関係で表せない独立した表には名前付きの複数出力を検討します。
- 実際のフィールドを挙げて、何を点・線分・体積として描くか、どの座標系と単位を使うか、色分け・ページ単位・同期キーを提案します。
  例えば時系列の点群なら「フレームごとにページを分けますか、それとも複数のフレームを色分けして重ねますか」と尋ねます。
  3次元座標や単位を推測で補わないでください。

## 2. C++20 での実装

ソースとビルド先はユーザーの作業領域に置きます。配布 SDK は参照用です。API の詳細は同じフォルダーの `README.md` にあります。
単一出力は `examples/reader-plugin/Reader.cpp`、複数出力は `MultiReader.cpp` を参照してください。

- 必須の `IVE_Read_v1` から `Run` または `RunMany` を呼び、例外は DLL 内で捕捉します。
  フィールド名は Tree 内で一意にし、構造を定義して `VerifyStructure()` を呼んでから値を格納します。
- 件数を検証してから確保し、長いループでは `CheckCancelled()` を使います。途中の読込失敗には行番号やレコード位置を含めます。
- 固定構造なら `IVE_Describe_v1` で実読込と同じ出力名と構造を返せます。説明・単位などは任意の `IVE_GetReaderInfo_v1` に記述できます。
  説明未定義でも読み込めます。標準出力は試験プログラムの JSON 用に空けてください。

Windows x64 の例です。x64 Native Tools の環境で配布版の ADAPT-IVE.exe のあるフォルダーをカレントにし、出力は作業領域に置きます。
Visual Studio IDE、CMake、Qt、VTK、OpenADAPT の開発環境はこの例には不要です。

```powershell
# 既存のサンプルをC++20コンパイラで直接ビルドする。
$sdk = (Resolve-Path ./SDK/Reader).Path
$sample = "$sdk/examples/reader-plugin"
$work = "$env:TEMP/IVEReaderExample"
New-Item -ItemType Directory -Force -Path $work | Out-Null
cl.exe /nologo /std:c++20 /EHsc /utf-8 /MT /LD "/I$sdk/include" "$sample/Reader.cpp" "/Fo$work/Reader.obj" "/Fe$work/ExampleIVEReader.dll"

# 説明と固定Schemaを確認してから実データの2行目を調べる。
& ./ADAPT-IVE-ReaderCheck.exe "$work/ExampleIVEReader.dll"
& ./ADAPT-IVE-ReaderCheck.exe "$work/ExampleIVEReader.dll" "$sample/points.xyz" --bpos 1
```

CMake を使う場合は `cmake -S $sample -B $work/build` と `cmake --build $work/build --config Release` で両方の例を作成できます。

## 3. 結果の照合

- 上の例では固定 Schema がないため、入力なしでは `info.Name` が XYZ points、`outputs` は空です。
  実読込では0層が4件で、Bpos [1] の (x, y, z) は (10, 0, 0) です。
- 新規 Reader では出力ごとの階層、型、件数、先頭・末尾、親が切り替わる位置の値を、仕様書や独立した既存コードの既知の値と比較します。
  空の入力、破損・途中終了、別の実ファイルも試します。成功した確認と、基準値がなく未確認の事項を分けて報告します。
- 検査は毎回別プロセスです。開発中の DLL は直接パスで指定します。通常の IVE が同じ DLL・入力を保持している場合は、
  更新後の検証にそのキャッシュを使わず、新しい IVE でも確認します。

## 4. Workflow と引き渡し

- `get_development_guide("workflow")` で接続規則と実行例を取得します。合意した表示に合わせて FilePath → Reader → Filter → Extract → Draw → Scene を組み立てます。
  選択も変換も不要なら Reader から Draw へ直接接続できます。
  Open data 用の FilePath は `EditOnOpen: true` にします。読込だけを希望する場合は Reader で終えられます。
  複数出力では `Settings.Outputs` の名前と `InputPorts` の番号を確認します。単一出力の YAML 例はサンプルの CMakeLists.txt にあります。
- `validate_workflow` で構造を検証し、`run_workflow` で描画して、表示した行数やページ数を照合します。
  `read_actor_rows` と `trace_row` で描画行を元の Reader の位置まで辿り、`ADAPT-IVE-ReaderCheck` の値と比較します。
  `capture_view` の画像で、軸・縮尺や意図した色分けも確認します。
  出力名は Workflow Editor の Detect outputs でも確認できます。試行中の定義は明示的な保存を求められるまで YAML に書き出しません。
  再利用する場合は、Reader と対になる Workflow の保存を提案します。
- `list_instances()` が返す `user_resource_root` の下で、DLL は `plugins/readers`、保存した YAML は `workflows` に配置します。
  Windows の既定のルートは `%LOCALAPPDATA%\ADAPT-IVE` です。DLL は Reader ノードの Choose library… から直接指定することもできます。
  検証したソース、ビルド手順、DLL の場所、対応する Workflow の使い方を伝えてください。
