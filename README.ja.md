# ADAPT-IVE

[English](README.md) · **日本語**　|　**概要** · [ビルド](docs/build.ja.md) · [デモ](docs/demos.ja.md) · [基本操作](docs/usage.ja.md)

ADAPT-IVE は、階層構造を持つデータを 3D で表示し、気になる箇所から元のデータをたどれるデスクトップアプリケーションです。
粒子の飛跡を構成する線分から、その粒子や衝突事象を調べたり、飛行経路の全体を表示したまま、時刻を進めて航空機の位置を追ったりできます。

独自のデータを扱うときは、AI アシスタントと一緒に Reader や Workflow を作ることをおすすめします。入力ファイルの例を示し、何を見たいかを伝えてください。AI は本体付属の **MCP サーバー** を通じて Reader SDK の仕様を調べ、Workflow を実行し、画面上の点や線を元データの行までたどれます。

[**デモを試す**](docs/demos.ja.md) · [AI アシスタントを接続する](docs/usage.ja.md#mcp-サーバー) · [リリース一覧](https://github.com/thayakawa-gh/OpenADAPT-IVE/releases)

<img src="examples/japan-earthquakes/JapanEarthquakes.png" width="560" alt="日本周辺の震源分布。太平洋側に浅い地震が帯状に並び、内陸側にはより深い地震が分布している。">

*日本周辺の震源分布（2010～2024年）。球が大きいほどマグニチュードが大きく、震源が浅いほど赤く、深いほど青く表示されます。震源は [USGS ComCat](https://doi.org/10.5066/F7MS3QZH)、海岸線は [Natural Earth](https://www.naturalearthdata.com/) のデータを使用しています。*

## 仕組み

**Reader** がファイルを読み込み、[OpenADAPT](https://github.com/thayakawa-gh/OpenADAPT) の階層型データ構造 `DTree` に格納します。どの行を選び、何を計算し、どう描くかは **Workflow** で指定します。Workflow は画面上で編集し、YAML 形式で保存できます。

例えば航空機のデモでは、1便の下に航跡を構成する多数の線分があります。便の階層で出発空港を指定すると、該当する便の航跡全体を取り出して、絞り込み前の表示と比較できます。

同じデータから散布図やヒストグラムを作ることもできます。2D グラフの描画には Gnuplot を使います。3つのデモは Gnuplot なしで動作します。

## 使い始めるには

- [デモ](docs/demos.ja.md) — 地震、航空機、粒子の衝突事象のサンプルを導入します。
- [基本操作](docs/usage.ja.md) — 視点を動かし、個々のデータを調べ、条件を変えて結果を比較します。
- [ビルド](docs/build.ja.md) — 本体やデモをソースからビルドします。独自形式の読み込みには [Reader SDK](PluginSDK/README.md) を参照してください。

本体のライセンスは [MIT License](LICENSE) です。[デモのデータ](docs/demos.ja.md#データの出典) にはそれぞれの利用条件が適用されます。
