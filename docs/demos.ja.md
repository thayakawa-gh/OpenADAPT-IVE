# デモ

[English](demos.md) · **日本語**　|　[概要](../README.ja.md) · [ビルド](build.ja.md) · **デモ** · [基本操作](usage.ja.md)

デモ用 ZIP には、3種類の Reader、データ、Workflow と、CMS 用の計算プリセットが入っています。追加のデータをダウンロードせずに、すべてのデモを試せます。

## デモを導入する

1. **バージョン・OS・CPU が一致する**本体とデモの ZIP を用意します。配布状況は [リリース一覧](https://github.com/thayakawa-gh/OpenADAPT-IVE/releases) で確認できます。デモ用 ZIP がない場合は、[デモだけをビルド](build.ja.md) できます。
2. 本体の ZIP を展開し、Windows では `ADAPT-IVE.exe`、macOS では `ADAPT-IVE.app` を起動します。
3. **Tools → Settings → User data location…** を選び、**Current location** の横の **Open** でユーザーデータフォルダーを開きます。保存先は変更せず、アプリを終了します。
4. デモ用 ZIP を展開し、その中身を先ほど開いたフォルダーにコピーします。同名のフォルダーは中身をまとめ、既存の別のファイルは残してください。
5. ADAPT-IVE を再起動します。以下の例のように AI に実行を依頼するか、**File → Open** から Workflow を選びます。各デモのデータファイルは自動的に読み込まれます。

| 対象 | デモ用 ZIP |
| --- | --- |
| Windows x64 | `ADAPT-IVE-Demos-<version>-Windows-x64.zip` |
| macOS、Apple シリコン | `ADAPT-IVE-Demos-<version>-macOS-arm64.zip` |
| macOS、Intel | `ADAPT-IVE-Demos-<version>-macOS-x86_64.zip` |

メニューが空の場合は、**Current location** の直下に `workflows/Japan.yaml` があり、余分な階層がないことを確認してください。TSV は YAML と同じフォルダーに置きます。Reader が見つからない場合は、`plugins/readers` に対象の DLL または dylib があるか確認してください。

## AI で試す

[AI アシスタントを接続](usage.ja.md#mcp-サーバー) すると、表示したい条件を言葉で指定できます。ADAPT-IVE を起動した状態で、次のように依頼してみてください。

> 保存済みの地震デモ（`japan_earthquakes`）をもとに、深さ 100 km 以上かつマグニチュード 6 以上の地震だけを新しい Scene に表示してください。海岸線は残し、元の YAML は変更しないでください。震源の件数を数え、そのうち1件を元の行までたどって深さとマグニチュードを確認してください。

`Select` の条件は `depth_km >= 100 && magnitude >= 6.0` です。デモのデータでは **Hypocenters** に **31 件**が残ります。元の表示と重なったら、**Workflow View** の目のアイコンで元の Scene を非表示にしてください。

## デモで試せること

条件を切り替えるには、**Workflow View** で `[run …]` の行を選び、**Workflow → Rerun with conditions…** でプリセットを選択して **OK** を押します。元の表示と重なったら、目のアイコンで元の結果を非表示にします。

### Earthquakes around Japan (2010-2024)

日本列島を横から見るように回転させてみてください。球はマグニチュード 4.5 以上の地震 11,200 件の震源です。赤い帯と青い帯が海岸線に対してどこにあるかを見比べてみましょう。**Deep earthquakes** を選んで再実行すると、深さ 100 km 以上の地震に絞れます。

### Domestic flights in Germany (2025-10-08)

**Aircraft** を選び、ページを1つ進めてください。航跡を表示したまま、機体を表す矢印が1分進みます。最初のページは 07:00 UTC で、全 1,440 ページの途中で 23:59 から同じ日の 00:00 に戻ります。機体の位置は観測点の間を補間し、高度は4倍に拡大しています。**From Munich** を選ぶと、418 便のうちミュンヘン発の便だけを表示できます。

### CMS - Four-lepton Higgs candidates (2011-2012)

ページを切り替えて、3つの衝突事象を見比べられます。ピンクの飛跡がミューオン、緑が電子・陽電子です。画面上部の数値は4粒子全体の不変質量です。

3事象目でピンクの飛跡2本を [複数選択](usage.ja.md#視点の移動と選択) し、右クリックで **CMS - Dilepton mass** を選びます。**Output** に表示されるペアの不変質量は約 **75.79 GeV**、4粒子全体では **127.05 GeV** です。

## データの出典

- 震源位置とマグニチュードは [USGS ComCat](https://doi.org/10.5066/F7MS3QZH)、海岸線と国境は [Natural Earth](https://www.naturalearthdata.com/) を使用しています。
- 航跡は [ADSB.lol とそのデータ提供者・パートナー](https://github.com/adsblol/globe_history_2025/releases/tag/v2025.10.08-planes-readsb-prod-0) によるものです。加工したデータベース [Germany.tsv](../examples/germany-flights/Germany.tsv) は [ODbL 1.0](https://opendatacommons.org/licenses/odbl/1-0/) で提供します。空港の位置は [OurAirports](https://ourairports.com/data/) を使用しています。
- Thomas McCauley (2014), [Higgs candidate events for use in education and outreach](https://doi.org/10.7483/OPENDATA.CMS.N9MJ.QEEC), CERN Open Data Portal, CC0 1.0。この可視化は CMS および CERN の公認を受けたものではありません。

[基本操作に進む](usage.ja.md)
