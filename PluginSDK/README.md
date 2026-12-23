# ファイルリーダー DLL の作成

読み込み用SDKは `ReaderABI.h` と `Reader.h` です。C++20以上で利用できます。
Qt、VTK、OpenADAPTのパーサライブラリへのリンクは不要です。
実際の OpenADAPT `DTree` は IVE が所有し、SDK の `adapt::ive::plugin::DTree` はその操作を委譲するプロキシです。
OpenADAPT の構造定義・ストレージ操作に合わせた API を提供します。

DLLの公開関数名と型名は、`IVE_` + PascalCaseの名前 + 小文字の版接尾辞`_v1`に統一します。
必須の`IVE_Read_v1`と、任意の`IVE_Describe_v1`・`IVE_GetReaderInfo_v1`・`IVE_Write_v1`・`IVE_DescribeWriter_v1`を使用します。
構造体は`IVE_String_v1`や`IVE_WriterHost_v1`、関数ポインタ型は対応する関数の処理名にFnを付けた`IVE_ReadFn_v1`や`IVE_DescribeWriterFn_v1`などです。
引数とメンバ変数には、コールバックを格納する`get_field`なども含めてスネークケースを使います。

固定の Schema を持つ Reader は、任意の `IVE_Describe_v1` で入力ファイルを開かずに構造を返せます。
層とフィールドを定義して `VerifyStructure()` を呼ぶ処理は、通常の読み込みと共用できます。
`examples/reader-plugin/MultiReader.cpp` の `Define` がその例です。
入力ごとに構造が決まる場合はこの関数を省略します。Workflow Editor は指定された入力を読み込んで出力を調べます。

## 元形式での抽出保存

任意拡張の`WriterABI.h` / `Writer.h`で、同じDLLに`IVE_DescribeWriter_v1`と`IVE_Write_v1`を追加できます。
読み込み専用の Reader では両方とも省略できます。

- `IVE_DescribeWriter_v1`はReaderの出力名を受け取り、対応するファイルフィルターと既定拡張子を返します。非対応の出力では1を返します。説明文字列はDLLの静的領域を借用します。
- `IVE_Write_v1`には、選択した入力の元Treeへの読み取り専用callbackと出力名を渡します。ファイルパスや元のReader引数は渡しません。
- `Writer::Field`でフィールドを一度解決し、`Get`で元位置の値を取得します。返却文字列は次のホスト呼出までの借用です。
- `Writer::Children`は保存対象となる子の元添字を入力順に返します。祖先・子孫を含む選択をホストが解決し、重複を除去します。階層ごとの作業vectorを再利用してください。
- `Writer::Write`でバイト列をホストへ渡し、`RunWriter`でDLL内の例外を捕捉します。出力ファイルはホストが所有し、成功時だけ同名ファイルを置き換えます。

各callbackは同期呼出内の一つのスレッドで使用し、保持して後から呼び出してはいけません。
Treeの複製・JSONへの変換・元ファイルの再読み込みは不要です。選択位置列と階層ごとの添字バッファだけを保持し、値は元Treeから参照します。
形式のヘッダー、件数、整合性の再計算はWriter側で行います。
どちらかのエントリポイントが未定義、または`IVE_DescribeWriter_v1`が非対応を返した場合、その入力のSaveボタンは無効になります。
入力が一つの場合はrank選択画面を省略するため、未対応なら保存先の選択前にエラーを表示します。
APIからの保存要求もファイルを開く前にエラーにします。ホストはJSONなど別形式での保存に代替しません。

## 階層データを格納する例

一つの点群に複数の点が属する場合は、点群を0層、点を1層に置きます。
以下は格納方法を示すために固定値を使います。ファイルから座標を読み取る例は `examples/reader-plugin/Reader.cpp` にあります。

```cpp
#include <Reader.h>

using namespace adapt::ive::plugin;

void Read(DTree& tree, const std::filesystem::path&)
{
	using enum FieldType;
	// 全体のタイトル、点群の識別子、各点の座標をそれぞれの層に置く。
	tree.SetTopLayer({ { "title", Str } });
	tree.AddLayer({ { "group_id", I64 } });
	tree.AddLayer({ { "x", F64 }, { "y", F64 }, { "z", F64 } });
	tree.VerifyStructure();
	tree.SetTopFields("example");
	tree.Push(42);

	// 先頭の点群に点を追加し、同じプレースホルダーで座標を更新・参照する。
	auto group = tree[uint64_t(0)];
	group.Reserve(100);
	group.Push(1., 2., 3.);
	auto x = tree.GetPlaceholder("x");
	group[uint64_t(0)][x] = 4.;
	const double value = group[uint64_t(0)][x].f64();
}

extern "C" IVE_READER_EXPORT int32_t IVE_CALL IVE_Read_v1(const IVE_Host_v1* api, void* context,
	IVE_String_v1 input, char* error, uint32_t capacity)
{
	return Run(api, context, input, error, capacity, Read);
}
```

`Run` は UTF-8 のパスを `std::filesystem::path` に変換し、DLL内で例外を捕捉します。
Windowsでも日本語のパスをそのまま `std::ifstream(path)` で開けます。
返却されたプロキシは行インデックスを保持するため、行の追加による再確保で無効になりません。
`Resize` による削除後のインデックスは使わないでください。

## 利用可能な操作

- 構造: `SetTopLayer`, `AddLayer`, `VerifyStructure`（一度だけ）。名前は全階層で一意、`$children` は予約名。
- 格納: `SetTopFields`, `Push`, `SetFields`, `Resize`, `Reserve`。
- 参照: `GetSize`, `IsEmpty`, `Front`, `Back`, `operator[](index)`, `GetBranch({0, 1})`。
- フィールド: `GetPlaceholder`, `operator[](placeholder/name)`, 代入、`i08/i16/i32/i64/f32/f64/str()`。
- 型: `I08/I16/I32/I64/F32/F64/Str`。文字列は長さ付きで、埋め込みNULも保持します。
- 一括追加: `PushRows<N>(std::span<const std::array<Value,N>>)`。`MakeValue`で各値を準備します。
  一度のDLL呼び出しで複数行を追加でき、ホストは階層・プレースホルダーを一度解決してから連続処理します。
- 中断: `CheckCancelled()` / `IsCancelled()`。格納操作でも中断をチェックします。

数値代入は整数幅を検査し、整数→浮動小数点の変換を認めます。浮動小数点→整数の暗黙変換は行いません。
SDKの文字列値は呼び出し終了まで借用します。`PushRows` 用に `MakeValue(string)` を保持する場合は、
追加が完了するまで元の文字列を変更・破棄しないでください。ホストは呼び出し中に自分のストレージへコピーします。

API v1 は `Bpos/JBpos` フィールド、任意C++型、STree、式パーサ、Traverserのプロキシを提供しません。
今回は読み込みに必要な構造定義と格納操作を対象としています。OpenADAPT本体の変更は不要です。

## 境界とメモリ所有権

境界を通るのは、バージョン付きC関数表、固定幅整数、浮動小数点数、長さ付きバイト列、行インデックスです。
`DTree`, `std::string`, `std::vector`, C++例外を渡さず、他モジュールが確保したメモリを解放しません。
読み込み完了後はDLLをアンロードでき、表示・抽出・保存はホストのDTreeだけで動作します。
Debug/ReleaseやCRTの構成を一致させる必要はありませんが、プロセスのアーキテクチャ（現在の配布はx64）は一致させてください。
SDKのサンプルはMSVCでビルドすると各DLLが専用の静的CRTを使用します。

ホスト関数はエラーを捕捉してステータスを返し、SDKはそのエラーをDLL内で例外に変換します。
一度失敗した読み込み全体は破棄され、不完全なソースは公開しません。
コールバック・コンテキストは `IVE_Read_v1` の実行中に限り有効です。
同じコンテキストへの並行呼び出しは禁止です。並列解析を行う場合は、格納操作を一つのスレッドに集約してください。
長時間の解析中は中断を定期的に確認してください。DLLを安全に強制停止する機能はありません。
DLLはIVEのプロセス内で実行されるため、任意のDLLのクラッシュを隔離する設計ではありません。

## Reader の説明情報（任意）

`IVE_GetReaderInfo_v1` は入力ファイルを開かずに説明を返します。Reader の探索や通常の読込では呼びません。
構造の取得には従来どおり `IVE_Describe_v1` を使います。両関数とも省略でき、互いに独立しています。
既存の関数表や必須エントリポイントに変更はありません。

```cpp
extern "C" IVE_READER_EXPORT IVE_String_v1 IVE_CALL IVE_GetReaderInfo_v1() noexcept
{
	// DLLが保持するUTF-8の文字列リテラルを返す。ホストがアンロード前にコピーする。
	return adapt::ive::plugin::ReaderInfo(R"({
		"Name": "Point cloud",
		"Fields": [{"Output": "points", "Layer": 0, "Name": "x", "Unit": "mm"}]
	})");
}
```

UTF-8 の JSON オブジェクトを返します。長さは終端 NUL を除くバイト数です。すべての項目は任意です。

- `Name`、`Version`、`Description` は文字列、`Extensions` はドットから始まる拡張子の配列です。
- `Input.Description` は DLL に渡す引数の形式を表す文字列です。
- `Fields` はフィールドごとの説明の配列です。`Name`、`Description`、`Unit` は文字列で、`Layer` は −1 からの整数です。
  複数出力では対象を `Output` に指定します。未知の単位は省略します。実際の構造・型は返された Tree で確認してください。

## 別プロセスでの検査

配布先の `ADAPT-IVE-ReaderCheck.exe` を使うと、作業中の IVE に DLL を読み込ませずに試験できます。
コンパイル例と検証手順は [DevelopmentGuide.md](DevelopmentGuide.md) を参照してください。
開発者が信頼できる DLL を対象とします。プロセスを分けてもファイル操作などは制限されません。

```powershell
# 第1引数は検証対象のDLLのパス。第2引数を省略すると説明と固定Schemaだけを取得する。
./ADAPT-IVE-ReaderCheck.exe ./ExampleIVEReader.dll
./ADAPT-IVE-ReaderCheck.exe ./ExampleIVEReader.dll ./points.xyz --bpos 1
./ADAPT-IVE-ReaderCheck.exe ./ExampleIVEMultiReader.dll ./points.xyz --output points --bpos 1
```

- 第2引数は Reader へ渡す文字列です。空白を含む場合は引用符で囲み、ハイフンから始まる場合は引数の手前に `--` を置きます。
- 通常終了は終了コード 0、引数・ロード・読込などのエラーは 1 です。標準出力に UTF-8 JSON を1件返します。
  失敗時は `error` を確認します。DLL がクラッシュした場合には JSON が返らないことがあります。
- `info` は説明のオブジェクトで、未実装なら null です。`elapsed_ms` は説明取得後の Schema 取得または読込時間で、集計時間は含みません。
- `outputs` は出力名と階層別のフィールド名・型を含みます。入力なしでは `loaded=false` となり、固定 Schema がなければ空配列です。
  実読込時は各層に件数と先頭行 `first`（1件以上）、末尾行 `last`（2件以上）を返します。−1 層はトップ要素1件です。
- `--bpos 0,1` は0層の先頭の子のうち2件目を `sample` に返します。複数出力なら `--output` で名前を指定します。
  非有限値は `NaN`、`Infinity`、`-Infinity` の文字列です。I64 は整数のまま返すので、取得側も整数精度を保つパーサを使ってください。

## ビルドと登録

配布物の `SDK/Reader` またはリポジトリ直下からサンプルを単独でビルドできます。以下は Visual Studio 開発者シェルで実行します。

```powershell
cmake -S examples/reader-plugin -B "$env:TEMP/IVEReaderExample/build"
cmake --build "$env:TEMP/IVEReaderExample/build" --config Release
```

SDKを別の場所へコピーした場合は `-DIVE_PLUGIN_SDK=...` に Reader.h のあるフォルダーを指定します。
生成されたReaderとWorkflow YAMLは、`Tools > Settings > User data location… > Open`で開いたフォルダの`plugins/readers`と`workflows`に配置してください。
探索先は本体同梱分とユーザー追加分の二つです。`IVE_READER_PATH`は使用しません。Readerバイナリは対象OS・アーキテクチャに合わせてビルドします。
本体の再ビルドやReader専用マニフェストは不要です。OpenFileの一覧はWorkflow YAMLから作ります。

```yaml
Version: 1
Name: XYZ points
Nodes:
  - Id: Path
    Type: FilePath
    Inputs: []
    EditOnOpen: true
    Settings: {Path: '', FileFilter: 'XYZ (*.xyz);;All files (*)'}
  - Id: Reader
    Type: Reader
    Inputs: [Path]
    Settings: {Reader: ExampleIVEReader.dll}
  - Id: Draw
    Type: Draw
    Inputs: [Reader]
    Settings: {Version: 1, Shape: 0, Layer: 0, Position: [x, y, z]}
```

`Settings.Reader`にはDLLのファイル名またはWorkflow基準のパスを指定します。
ファイル名だけならDLL検索先を探します。ABIは実際にロードするときに検査します。
ファイル選択条件はFilePathの`FileFilter`、描画はDraw／Extract、絞り込みはFilterに記述します。
同じDLL・同じ引数の出力はWorkflow間で共有し、全利用者が参照を手放すまで再読込しません。複数出力のTreeも一回の読込単位で寿命を共有します。登録表は弱参照なので、利用者がいなくなったデータを保持し続けません。
各ノードの`EditOnOpen`と`EditOnRerun`が実行時の入力画面への公開を制御します。
いずれもWorkflow editorのチェックボックスから設定でき、指定がなければ保存済みの値を使います。
`Rerun with conditions…`は保持済みの入力を使うためReaderを呼び出しません。Reader自身と、その入力・設定に影響する全依存ノードは公開指定があっても固定されます。入力を変更するときはOpen FileまたはEditorのRunを使ってください。

## 保存と抽出

リーダー由来のソースは構造定義付きJSON (`"$ive":"tree/1"`) で保存します。
元のフィールド名・型、空の階層、64bit整数、NaN/Infinityを保持して再読込できます。描画設定はWorkflowに保存します。
特殊浮動小数点値は当該型のフィールドに限って文字列 `NaN/Infinity/-Infinity` で記録します。
標準JSONを開いた場合の既存保存形式は変わりません。
抽出では親のメタデータを維持します。子の件数を表すフィールドも入力時の値を保持します。
元形式での保存時に件数の更新が必要な場合は、Writer 側で `Writer::Children` が返す保存対象から再計算します。

## JSON読み込み

JSON を扱う Reader は、ファイルから読み込んだバイト列を `ImportJson(bytes)` に渡してホストの JSON 解析を利用できます。
通常の JSON からの Schema 推定と構造定義付き JSON の双方に対応し、保存時にも入力形式を保持します。
空のコンテキストで一度だけ使用し、構造定義や格納操作と混在させないでください。ホストが未対応の場合はエラーになります。

## 一度の読み込みから複数のDTreeを返す

単一出力のRunとDTreeは従来どおり使用できます。複数出力ではRunManyに渡す関数の第一引数をOutputs&にし、Addで名前付きTreeを作ります。各Treeの定義・格納・JSONインポートには既存のAPIをそのまま使います。名前は出力集合内で一意かつ空でない文字列とし、同じ入力に対して安定した名前を返してください。

実装例はexamples/reader-plugin/MultiReader.cppです。同じXYZファイルを一度だけ読み、metadataとpointsの2個のDTreeを作ります。Qt・VTK・OpenADAPTへのリンクは不要です。

```cpp
void Read(Outputs& outputs, const std::filesystem::path& path)
{
	// 各Treeは独立したSchemaを持ち、記憶領域はIVE側が所有する。
	auto metadata = outputs.Add("metadata");
	auto images = outputs.Add("images");
	// ここから先は各TreeにSetTopLayer、AddLayer、VerifyStructure、Push等を使う。
}

extern "C" IVE_READER_EXPORT int32_t IVE_CALL IVE_Read_v1(const IVE_Host_v1* api, void* context,
	IVE_String_v1 input, char* error, uint32_t capacity)
{
	return RunMany(api, context, input, error, capacity, Read);
}
```

上記は入口の説明です。Readを完了するまでに、各Treeの構造定義とVerifyStructure（またはImportJson）を実行してください。全出力の処理が成功した場合だけ結果を公開します。重複名・未完のTree・例外・キャンセルは読み込み全体の失敗となり、部分的な結果はキャッシュしません。単一Treeと名前付きTreeを同じ呼出しに混在させたり、出力集合を入れ子にすることはできません。

固定Schemaを持つ場合は、任意のIVE_Describe_v1もRunManyで実装し、実読込と同じ出力名・Schemaを返せます。構造情報だけの結果は実データのキャッシュへ登録されません。入力によってTreeの個数や名前が変わる場合は、入力を指定してから出力一覧を取得します。

WorkflowではReaderの「Reader settings…」を開き、「Detect outputs」でDLLから出力一覧を取得します。IVE_Describe_v1があればファイルは読みません。なければ接続された入力を一度読みます。「Output names」は直接編集も可能です。保存すると名前付きTreeポートが並び、それぞれをFilter・Extract等へ接続できます。出力名が同じなら、順序変更時も既存の接続を維持します。削除した出力のデータ接続は切断し、残った名前付き設定参照はMissingとして表示します。

YAMLではReaderのSettings.Outputsに名前の配列を保存し、下流のInputPortsで接続元ポート番号を指定します（0始まり）。従来のReaderはOutputsを省略できます。ReferenceポートはReaderにつき1個のままで、Reference valuesのSource containerで出力名まで選びます。名前付き設定参照はValueCalculations.Outputに保存します。DLLとWorkflowの出力一覧が一致しない場合は実行エラーとし、別Treeを暗黙に選びません。

同じDLL・入力文字列の読込結果は、異なるWorkflowからも出力集合全体を再利用します。SourceはSceneをすべて削除しても入力を保持し、Sourceを明示的に削除したときに参照を解放します。どれか一つの出力への参照が残っていれば、他の出力も保持して再読込を防ぎます。最後の参照がなくなると出力集合を解放します。条件再実行では、その実行時点で保持した全Treeを再利用します。

複数出力には `IVE_Host_v1` 末尾の `create_output` を使います。`RunMany` は関数表のサイズを確認し、未対応のホストではエラーを返します。
単一出力の `Run` と `ImportJson` はこのコールバックを必要としません。
