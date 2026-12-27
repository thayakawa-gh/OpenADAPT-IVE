# 基本操作

[English](usage.md) · **日本語**　|　[概要](../README.ja.md) · [ビルド](build.ja.md) · [デモ](demos.ja.md) · **基本操作**

[AI の接続と利用](#mcp-サーバー) · [視点と選択](#視点の移動と選択) · [地震の検索](#東北地方太平洋沖地震の本震を探す) · [条件の比較](#条件を変えて比較する) · [編集と出力](#処理の編集と結果の利用)

## MCP サーバー

ADAPT-IVE には、AI アシスタントとアプリをつなぐ MCP（Model Context Protocol）サーバーが付属しています。AI に「何をどう表示したいか」を伝えると、AI が Workflow を作成して実行し、結果を手元のウィンドウに表示できます。画面上で選んだ点や線について、元データの値を AI に調べてもらうこともできます。

### AI アシスタントを接続する

ローカルの MCP サーバーを起動できる AI クライアントを使います。配布版では Python のインストールは不要です。

1. クライアントの MCP 設定でサーバーを追加します。名前は任意（例 `openadapt-ive`）、通信方式は `stdio`、引数は空欄にします。
2. 起動コマンド（`command`）に下表のように実行ファイルの絶対パスを指定します。展開先に合わせて書き換えてください。本体とサーバーの相対位置は変えず、サーバーの起動はクライアントに任せます。
3. 同じ配布版の ADAPT-IVE を起動し、AI に「ADAPT-IVE の `list_instances` でウィンドウを確認し、`list_workflows` で利用できる Workflow を教えてください」と依頼します。複数開いているときは対象のウィンドウのタイトルも伝えます。

| OS | 起動コマンドの例 |
| --- | --- |
| Windows | `C:\Tools\ADAPT-IVE\ADAPT-IVE-MCP\ADAPT-IVE-MCP.exe` |
| macOS | `/Applications/ADAPT-IVE.app/Contents/MacOS/ADAPT-IVE-MCP` |

ウィンドウが見つからないときは、`list_instances` が返す `user_resource_root` と、アプリの **Tools → Settings → User data location…** にある **Current location** が一致するか確認してください。

AI にはツールが返すデータ行、ファイルのパス、スクリーンショットなどが渡ります。非公開データを扱う場合は、利用するクライアントや AI サービスのデータの取り扱いを確認してください。

### Workflow を作成して実行する

[地震デモの絞り込み](demos.ja.md#ai-で試す) の例のように、元にする Workflow の名前、変えたい条件、確認したい結果を伝えます。AI は次の手順で作業できます。

1. `get_saved_workflow` で保存済みの YAML と、相対パスの基準となるフォルダーを取得します。`get_development_guide` で、このバージョンの Workflow や式の書き方を参照できます。新規作成の場合は、入力ファイルと使用する Reader を伝えます。
2. 編集した YAML の構造を `validate_workflow` で確認します。読み込み済みのデータに対する式は `validate_expression` で別途検証できます。
3. 元の基準フォルダーを指定して `run_workflow` で実行します。描画結果は新しい Scene に表示されます。`read_actor_rows` で描画した行を調べ、`trace_row` で入力までたどれます。

描画の確認画面が出た場合は、ADAPT-IVE 側で応答してください。実行しただけでは YAML は保存されません。Workflow を再利用するには、Scene を選び、**Workflow → Edit source workflow…** で開いて保存します。

### 独自形式の Reader を作る

サンプルファイルに、列の意味、単位、親子関係、期待する表示を添えてください。例えば、飛跡上の点を記録した CSV なら、次のように依頼できます。

> この CSV の列は `event_id,track_id,x_mm,y_mm,z_mm` で、1行が1点です。事象と飛跡の ID が両方とも同じ点を、ファイルに現れる順に線分で結んでください。事象ごとにページを分け、座標は mm で表示します。付属の SDK で Reader を作成・ビルドし、ReaderCheck で事象数と最初の飛跡の座標を元の CSV と照合してください。続いて Workflow を作成・実行し、最初のページを表示してください。

MCP の `get_development_guide("reader")` で SDK、サンプル、検証ツール `ADAPT-IVE-ReaderCheck` の場所を取得できます。ソースの作成とビルドには、ファイルの編集とコマンド実行ができる AI アシスタントと、本体と同じ CPU 向けの C++20 コンパイラを使います。本体の再ビルドは不要です。

再利用する場合は、[ユーザーデータフォルダー](demos.ja.md#デモを導入する) の `plugins/readers/` に Reader（DLL または dylib）を、`workflows/` に Workflow（YAML）を置きます。次回から入力ファイルを選べるようにするには、Workflow の `FilePath` で `EditOnOpen: true` を指定します。

Reader はネイティブコードを実行するため、信頼できるものだけを読み込んでください。詳しくは [Reader の開発と検証](../PluginSDK/DevelopmentGuide.md) と [Workflow の開発ガイド](../IVE/Workflow/DevelopmentGuide.md) を参照してください。

## 視点の移動と選択

[地震デモを導入](demos.ja.md) して、**File → Open → Earthquakes around Japan (2010-2024)** を開いてください。以下では既定の操作を使います。

| 操作 | マウス・キーボード |
| --- | --- |
| 回転 | 左ボタンでドラッグ |
| 平行移動 | Shift ＋ 左ドラッグ |
| 拡大・縮小 | マウスホイール |
| 全体を画面に収める | **Camera → Fit all** または **Home** |
| 1つ選択 | 左クリック |
| 選択に追加・選択から除外 | Ctrl ＋ 左クリック |
| 選択を解除 | **Esc** |
| 時刻や事象のページを切り替える | ページのある描画を選び、**Page** 欄の矢印または **PgUp** / **PgDn** |

操作の割り当ては **Tools → Settings** の **Mouse bindings…** と **Keyboard shortcuts…** で変更できます。

## 東北地方太平洋沖地震の本震を探す

1. **Workflow View** で地震デモの実行結果を展開し、**Hypocenters** を選びます。球の1つひとつが地震の震源です。
2. **Actor → Find…** を開き、**Condition** に `magnitude >= 9.0` と入力して **Find next** を押します。
3. 検索画面を開いたまま **Raw Value View** を確認します。該当する地震は 2011年3月11日 05:46 UTC に発生した **M9.1**、深さ **29 km** の地震です。上部のリストで、入力データと描画用に計算した値を切り替えられます。
4. 検索画面を閉じ、**Camera → Fit all** で全体表示に戻します。別の球をクリックすると、その地震の値を確認できます。長い値はダブルクリックで全文を表示できます。

## 条件を変えて比較する

**Workflow View** では、同じ入力データの組（**Source**）ごとに実行結果がまとまります。1回の実行で作られる表示が **Scene**、その中の「海岸線」「震源の集合」といった描画単位が **Actor** です。

1. 海岸線と震源の両方を含めて再実行するため、`[run …]` と表示された **Scene** の行を選びます。
2. **Workflow → Rerun with conditions…** を開き、**Deep earthquakes** を選んで **OK** を押します。
3. 目のアイコンで Scene を1つずつ表示して見比べます。新しい Scene には深さ 100 km 以上の地震だけが表示され、元の Scene には全 11,200 件が残っています。

## 処理の編集と結果の利用

Scene を選んで **Workflow → Edit source workflow…** を開きます。地震デモでは、`Select` で地震を絞り込み、`Symbols` で各球の直径と色を計算し、`Hypocenters` で描画しています。編集後は **Run** で結果を確認できます。

- **Tools → Calculate / output selection…** で選択した行に対して式を計算できます。
- **File → Export view → Save screenshot…** で現在の表示を PNG 形式で保存できます。
- **Workflow → New workflow…** で空のエディターを開けます。新しく作る際は [地震デモの Workflow](../examples/japan-earthquakes/Japan.yaml) と [Reader の例](../examples/reader-plugin/Reader.cpp) を参考にしてください。
