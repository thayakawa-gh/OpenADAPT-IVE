# Workflow の作成と描画

ファイルを読めるようにする依頼では、Reader と一緒に表示方法を提案してください。
ADAPT-IVE-ReaderCheck で出力名・階層・フィールド名と実際の値を調べ、軸、単位、色、ページ分けが不明ならユーザーに確認します。
描画後は件数と代表的な位置が想定どおりか確かめます。見え方は `capture_view` で描画領域の画像を取得して確認してください。

選出・集計の前に `get_development_guide("expression")` を参照し、判定する層と残す層を区別します。
該当する子が一つでもある親を選ぶには `exist(条件)` を使います。外部で求めた行番号を Filter に列挙すると、
入力を変えたときに再利用できません。読み込み済みの Tree では `validate_expression` で型と評価層を確認できます。

## Extract を置く前に

Extract は新しい Tree を作り、元の行を辿る位置情報も保持します。大きな入力では全件分の計算とメモリが必要になるため、
式に短い名前を付けるだけの Extract や、同じ列をそのまま写すだけの Extract は避けます。

- 元の Tree で判定できる条件は Reader 直後の Filter に書きます。階層関数も直接使えます。
  選出後にしか使わない平均値や描画用の列は、Filter の後の Extract でまとめて計算します。
- Draw と Plot は Tree を受け取るので、Filter や Join の出力との間には Extract が必要です。
  同じ選出結果を複数の Plot で使うなら、一つの Extract から分岐します。選出や列の加工が不要なら Reader から直接つなげます。
- 中間の Extract を省くと集計対象が変わる場合や、負荷の高い計算結果を複数の枝で共有する場合は、その用途に合わせて残します。

## 実行手順

1. `get_development_guide("workflow")` の `nodes` はこの IVE の接続型、入力数の上限、Editor でノードを追加した直後の設定例です。
   `max_inputs` が null なら上限はありません。`initial_settings_yaml` は各ノードの `Settings` に相当します。
   ファイル名等は実際の値に置き換えます。設定の省略時にこの例がそのまま補われるわけではありません。
2. 次のような文書全体を文字列のまま `validate_workflow(workflow_yaml)` に渡します。ファイルへの保存は不要です。
   YAML、設定の型、接続、循環などを調べます。DLL、入力ファイル、フィールドや式の評価は実行時に確認します。
3. `list_instances()` の pid とタイトルで対象を確認し、`run_workflow(workflow_yaml, base_directory, instance_id)` に同じ文書を渡します。
   `base_directory` は通常なら YAML を置く場所に相当する、実在するフォルダーの絶対パスです。
   Reader は IVE 内でコードを実行します。出所を確認した DLL だけを指定してください。
4. 通常の描画確認やキャンセルは IVE 側で行います。完了すると今回の Source 名、Scene 名、Actor と Plot の一覧が返ります。
   `node` は Draw の Id、`page` は0始まり、`page_rows` はそのページに対応する行数です。
   ページがない場合は両方とも省略されます。通信が途切れた場合は再実行前に `describe_view(instance_id)` で確認します。
5. 修正する場合も全文を渡します。成功するたびに新しい Scene が加わります。
   同じ入力は画面内で共有されるので、DLL や元データを更新した場合は新しい IVE で試してください。
   Scene または Actor から Workflow Editor で定義を開けます。YAML の保存は依頼があった場合に限ります。

## 4点のうち原点以外の3点を表示する例

Reader SDK の単一出力サンプルをビルドし、DLL と `points.xyz` のあるフォルダーを基準にした例です。
別々の場所にある場合は `Reader` と `Path` にそれぞれ絶対パスを指定します。
最初に読込自体を調べるには Filter と Extract を取り除き、Draw の `Inputs` を `[Points]` にすると4点とも表示できます。

```yaml
Version: 1
Name: XYZ 点群
Nodes:
  - Id: File
    Type: FilePath
    Inputs: []
    EditOnOpen: true
    Settings: {Path: 'points.xyz'}
  - Id: Points
    Type: Reader
    Inputs: [File]
    Settings: {Reader: './ExampleIVEReader.dll'}
  - Id: Selected
    Type: Filter
    Inputs: [Points]
    EditOnRerun: true
    Settings: {Expression: 'x*x + y*y + z*z > 0'}
  - Id: Coordinates
    Type: Extract
    Inputs: [Selected]
    Settings:
      Columns:
        - {Name: px, Expression: 'x'}
        - {Name: py, Expression: 'y'}
        - {Name: pz, Expression: 'z'}
  - Id: Spheres
    Type: Draw
    Inputs: [Coordinates]
    Settings: {Version: 1, Shape: 0, Layer: 0, Position: [px, py, pz]}
  - Id: View
    Type: Scene
    Inputs: [Spheres]
    Settings: {}
```

## 実行結果を検証する

以下ではすべての問い合わせに、実行結果と同じ `instance_id` を指定します。
別の実行を調べるときは `describe_view` の Source → Scene → Actor から対象の ID を選びます。

1. `run_workflow` の `actors` から Draw の Id が `Spheres` の Actor を選びます。
   `describe_data(data_id)` で層・型・件数を確認します。上の例の0層は Extract 後の3行、`inputs` の先の Reader は4行です。
2. `read_actor_rows(actor_id)` は現在のページを描画順に返します。例の先頭行の `bpos` は `[0]`、座標は (10, 0, 0) です。
   `trace_row(data_id, bpos)` でこの行を辿ると、元の Reader の位置は `[1]` です。
   返り値の `rows[0]` が指定行で、各行の `inputs` は同じ配列内の添字です。Join の場合は rank 順です。
3. `read_rows(data_id, parent)` は指定位置と直下の子を返します。トップは `[]`、0層の先頭は `[0]`、その2番目の子は `[0, 1]` です。
   `read_selection()` ではユーザーの選択をその順に取得できます。返された位置は必ず同じ行の `data_id` と組にして使います。
4. `capture_view()` で軸、重なり、縮尺、色などを確認します。ほかの Actor や選択の輪郭も写ります。
   遮蔽や画面外の点は画像から数えられないため、件数は `page_rows` や行取得の `total` と照合してください。
5. `get_workflow(scene_id)` で実行時の YAML と基準フォルダーを取得できます。後で変更した表示プロパティは含みません。

## 2次元のグラフを表示する

上の例で抽出した3行を散布図にも表示するには、次のノードを同じ `Nodes` に追加します。
この例では高さ pz を色と点の大きさで表します。サンプルの z の合計は10です。
元の Points からその合計を一度だけ取得し、サイズの式と色の上限で共有します。合計が0になり得るデータでは分母に使わないでください。
散布図だけが目的なら、Draw とそれに接続した Scene ノードは省略できます。

```yaml
  - Id: XY
    Type: Plot
    Inputs: [Coordinates]
    ReferenceInputs: [Points]
    ValueCalculations:
      - {Name: total_z, Source: Points, Expression: 'sum(z)'}
    Settings:
      Style: Points
      Layer: 0
      X: px
      Y: py
      Title: 'XY'
      XLabel: 'X'
      YLabel: 'Y'
      VariableColor: pz
      VariableSize: '1 + pz / ${total_z}'
      Palette: Heat
      ColorRange: [0, {ValueRef: total_z}]
      ColorBox: true
      ColorLabel: 'Z'
```

- `Style` は Points、Lines、LinesPoints、Impulses、Boxes、Steps、FSteps、HiSteps、Histogram、Histogram2D、Heatmap、Vectors、FilledCurves、Labels です。線は入力順に結びます。
- `X` と `Y` は指定した `Layer` の各行で評価できる数値式です。親の値は子ごとに繰り返し、子の集計値は親の1点になります。
- Points、Lines、LinesPoints の `XError` と `YError` は対称誤差の大きさを返す式です。片方だけでも指定できます。
  誤差は有限かつ0以上で、定数式も文字列で書きます。測定誤差が不明なときは値を推定せず省略します。
- `Color` は引用符で囲んだ '#RRGGBB' です。`PointType` は0～15（既定は7の塗りつぶし円）、
  `PointSize` と `LineWidth` は0.01～100の倍率です。
- `VariableColor` と `VariableSize` は X、Y と同じ行で評価する数値式です。指定するとそれぞれ `Color`、`PointSize` より優先します。
  固定値を使う場合は対応する式を省略します。
- `VariableColor` は Points、Lines、LinesPoints、Impulses、Boxes、Vectors、Labels で使えます。値は負数を含む有限値です。
  `Palette` は Default（既定）、Gray、BlueWhiteRed、Heat、Cubehelix から選びます。
  `ColorRange` は [下限, 上限] の順で指定し、下限 < 上限とします。省略すると自動で決まります。
  `ColorBox: false` でカラーバーを隠せます。既定では表示し、`ColorLabel` が空なら色の式をラベルに使います。
- `VariableSize` は誤差棒のない Points、LinesPoints で、`PointType` が1～15のときに使えます。
  各行で0以上の有限値を返す式を指定します。値は点の大きさの倍率です。
- 実行には pngcairo 対応の Gnuplot が必要です。複数の Plot は Plot View の別々のタブに表示されます。
  `run_workflow` の `plots` と `describe_view` の各 Scene の `plots` で、node、style、layer、rows（Histogram は集計に使った行数）を確認できます。
  Plot だけの実行では `actors` は空です。

同じ Coordinates に次の Plot を追加すると、X 座標の度数分布を別のタブに表示できます。

```yaml
  - Id: Distribution
    Type: Plot
    Inputs: [Coordinates]
    Settings: {Style: Histogram, X: px, BinCount: 3, BinMin: -2.5, BinMax: 12.5, BinError: Poisson68, Color: '#287db8'}
```

Histogram は X の有限値を等幅のビンに分けます。Y は不要です。`BinCount` の既定は30です。
`BinMin` 以上、`BinMax` 未満を集計し、両方を省略すると最大値も含む自動範囲になります。
`BinError` は None（既定）、Normal68、Normal95、Poisson68、Poisson95 から選びます。
Normal は度数 N に対して √N または 1.96√N の対称誤差、Poisson は OpenADAPT のポアソン信頼区間です。
度数に誤差を付けたときの横棒はビン幅です。

## 一つのグラフに複数の系列を重ねる

上の XY と、同じデータの別の式を重ねる例です。Nodes に追加します。

```yaml
  - Id: Projected
    Type: Plot
    Inputs: [Coordinates]
    Settings: {Style: Points, X: px, Y: 'py + pz', Title: 'Y + Z', PointType: 4, PointSize: 2, Color: '#2460ae'}
  - Id: Comparison
    Type: Canvas
    Inputs: [XY, Projected]
    Settings:
      Title: 'Comparison'
      XLabel: 'X'
      YLabel: 'Value'
      XRange: [-2, 12]
      YRange: [-2, 12]
      Grid: true
      Legend: TopRight
      Width: 1000
      Height: 750
```

- Canvas は1個以上の Plot を接続順に重ねます。異なる Tree の系列も使えます。
  接続した Plot は単独のタブを作りません。同じ Plot を別の Canvas でも使えます。
- 軸と画像のタイトルは Canvas で指定します。系列の凡例には Plot の Title、空欄ならノード名を使います。
  Legend は None、TopLeft、TopRight（既定）、BottomLeft、BottomRight、OutsideRight から選びます。
- XRange、YRange は省略すると自動です。各端には ValueRef も使えます。
  XLog、YLog を true にした軸で範囲を指定するときは正の値にします。
  画像サイズの既定は1200×900ピクセルです。幅320～4096、高さ240～4096を指定できます。
- VariableColor を使う系列同士は Palette、ColorRange、ColorBox、ColorLabel を揃えます。
  ヒストグラムのビンを揃える場合は各 Plot に同じ BinCount、BinMin、BinMax を指定します。

## 2次元ヒストグラムとヒートマップ

点の分布を数えるには Histogram2D、各セルの測定値を色で示すには Heatmap を選びます。
次は冒頭のサンプルの4点をすべて使う例です。File と Points を残し、Reader に直接つなぎます。

```yaml
  - Id: Density
    Type: Plot
    Inputs: [Points]
    Settings:
      Style: Histogram2D
      X: x
      Y: y
      BinCount: 2
      BinMin: -5
      BinMax: 15
      YBinCount: 3
      YBinMin: -5
      YBinMax: 25
      Palette: Heat
      ColorLabel: 'Count'
  - Id: Field
    Type: Plot
    Inputs: [Points]
    Settings:
      Style: Heatmap
      X: 'x + z'
      Y: 'y + z'
      Z: 'x - y'
      Palette: BlueWhiteRed
      ColorRange: [-10, 10]
```

- Histogram2D は X と Y がともに範囲内の有限値である行を数えます。X は Histogram と共通の BinCount、BinMin、BinMax、
  Y は YBinCount、YBinMin、YBinMax です。既定は各30ビンで、範囲は各軸ごとに両端を省略すると自動です。
  下限を含み上限を除きます。指定した範囲外の行はもう一方の軸の自動範囲にも含めません。
- Heatmap の X、Y は等間隔の格子のセル中心、Z は色を決める数値式です。行の順序は問いません。
  同じ座標に複数の値は指定できません。非有限値の行は除外し、欠けたセルは補間しません。
  この例では X、Y をそれぞれ0と10に配置し、4点を異なるセルに対応させています。
- どちらも各軸2セル以上、合計100万セル以下です。Palette、ColorRange、ColorBox、ColorLabel は可変色と共通です。
  VariableColor、VariableSize、誤差棒は使いません。Canvas で点や線を重ねるときは面を先に接続します。
- `read_plot_data` は Histogram2D では空ビンを含めて X から先に進み、x_min、x_max、y_min、y_max、中心 x、y と count を返します。
  Heatmap では入力順に x、y、z、bpos を返します。

## ベクトル、塗りつぶし、ラベル

次はサンプルの Points から直接、帯の上端に矢印と文字を重ねる例です。X の式はサンプルの入力順に0、10、20、30となります。

```yaml
  - Id: Band
    Type: Plot
    Inputs: [Points]
    Settings: {Style: FilledCurves, X: 'x + 2*y + 3*z', Y: '5 + y / 5', YBelow: '2 + y / 5', Color: '#3388bb', FillOpacity: 0.5}
  - Id: Arrows
    Type: Plot
    Inputs: [Points]
    Settings: {Style: Vectors, X: 'x + 2*y + 3*z', Y: '5 + y / 5', DeltaX: '-1', DeltaY: '2', ArrowHead: Head, ArrowFill: Filled, LineWidth: 2, VariableColor: x}
  - Id: Names
    Type: Plot
    Inputs: [Points]
    Settings: {Style: Labels, X: 'x + 2*y + 3*z', Y: '5 + y / 5', Label: source, LabelOffsetY: -1, LabelSize: 12, VariableColor: x}
  - Id: Annotated
    Type: Canvas
    Inputs: [Band, Arrows, Names]
    Settings: {XRange: [-5, 35], YRange: [0, 10], Legend: None}
```

- Vectors は (X, Y) から (X + DeltaX, Y + DeltaY) までの矢印です。終点の列がある場合は始点を引きます。
  ArrowHead は Head（先端）、Heads（両端）、NoHead（線分）、ArrowFill は Filled、Empty、NoFilled から選べます。
- FilledCurves は入力順に X に対する Y と YBelow の間を塗ります。YBelow は数値式で既定は `'0'` です。
  Closed: true では X、Y の最後の点から最初の点まで閉じ、YBelow を使いません。
  FillOpacity は0（透明）～1（不透明）、既定は0.5です。同じ Canvas では帯を先に接続します。
- Labels は Label の文字列式または数値式を表示します。固定文字列なら `Label: '"Data point"'` のように式の引用符を残します。
  改行、タブ、ヌル文字は使えません。LabelPosition は点を基準に Left、Center、Right のいずれかを選びます。
  LabelSize は1～200ポイント、LabelRotate は±360度、LabelOffsetX と LabelOffsetY は文字単位で±1000までです。
- FillOpacity、LabelSize、LabelRotate、LabelOffsetX、LabelOffsetY には ValueRef も使えます。
  `read_plot_data` は X、Y、bpos に加え、変位 delta_x と delta_y、もう一方の境界 y_below、表示文字列 label を形式に応じて返します。

## グラフの画像と数値を確認する

1. `run_workflow` または `describe_view` で Scene の `scene_id` と `plots` 内の `node` を確認します。
   Canvas の場合はさらに `series` に各 Plot の情報が並びます。
2. `capture_plot(scene_id=..., node="Comparison")` は、その図の原寸PNGと描画後の軸範囲、対数軸の有無を返します。
3. `read_plot_data(scene_id=..., node="Comparison", series="XY", limit=20)` で数値を確認します。
   単一系列なら series は省略できます。1回1～100行で、続きを読むには next_offset を offset に渡します。
   通常は x、y、指定した誤差や色・サイズの数値、入力位置 bpos が得られます。色はパレット適用前の値です。
   元の行は data_id と bpos で `trace_row` に問い合わせます。
4. `read_plot_data(scene_id=..., node="Distribution")` のように Histogram を指定すると、
   集計後のビンごとに bin_min、bin_max、中心 x、count、誤差指定時は y_low、y_high を返します。
   total は空ビンを含むビン数です。GUI では Plot View の Data… で同じ表を確認できます。

## 別のコンテナから数値を取得する

Filter、Extract、Draw、Plot、Canvas、StringFormat は通常入力とは別に Reference 入力を持ちます。
`get_development_guide` のノード情報では `reference_input`、`reference_output` で対応状況を確認できます。

1. 参照する Reader、Extract、Join の Id をノード直下の `ReferenceInputs` に列挙します。
   Filter の結果を集計するには、先に Extract で Tree にします。通常入力と参照入力を合わせて循環する接続はできません。
2. 同じくノード直下の `ValueCalculations` に Name、Source、Expression を記入します。
   複数出力の Reader では `Output` に出力名を指定します。式中のフィールドは Source 側だけを使います。
   −1層の数値フィールド、または −1層まで集計した有限の数値式を使います。別の参照値はこの式に使えません。
3. 通常の式やローカル定義からは `${名前}`、StringFormat の出力テンプレートからは `{名前}` で利用できます。
   同名の Variables や Parameters は登録しません。StringFormat の inputN は接続した入力用に予約されています。
4. Draw のグリッド・Actor の数値欄や Plot の BinCount、BinMin、BinMax、YBinCount、YBinMin、YBinMax、PointSize、LineWidth、ColorRange の各端には
   `{ValueRef: 名前}` を指定できます。BinCount は1～1000000の整数です。Layer や Join の規則には指定できません。
   実データの値や範囲は実行時に検査します。

## 接続と設定

- 文書は `Version: 1` と `Nodes` を持ちます。各ノードに一意な文字列の Id、Type、Inputs、Settings が必要です。
  Inputs は上流の Id を並べたリストです。ノード直下の Position は Editor 上の2次元位置で、省略できます。
  入力の選択は Open data 用の EditOnOpen、再実行時の条件変更は EditOnRerun で指定します。MCP 実行では値をあらかじめ埋めます。
- FilePath と FolderPath は文字列を出力します。Windows のパスはスラッシュか単一引用符を使います。
  StringFormat では接続順に `{input0}`、`{input1}` 等として参照し、Parameters と Outputs で名前付きの文字列を作ります。
- Reader の入力は文字列1本です。配置済み DLL は名前で、開発中は絶対パスまたは `./` で始まる相対パスで指定します。
  無名の単一出力なら Outputs は省略します。名前付きなら `Settings.Outputs` に全出力名を並べます。
  例えば `Outputs: [metadata, points]` の後者を使う下流ノードには `Inputs: [Points]` と同じ階層に `InputPorts: [1]` を書きます。
  InputPorts は各入力に対応する0始まりの出力番号で、省略時はすべて0です。
- Join は複数の Tree と入力数より1個少ない Rules を取ります。各規則は LeftLayer、LeftKey、RightLayer、RightKey を指定します。
  結合後は `r0:x` のように入力番号を付けてフィールドを参照します。
- Filter で選択し、Extract の Columns で描画に使う式を評価して Tree にします。式は文字列として引用し、フィールド名の大小文字を保ちます。
  Filter と Join から Draw や Plot には必ず Extract を挟みます。Reader の Tree は直接 Draw や Plot に接続できます。
- Draw の Settings にも `Version: 1` と Shape が必要です。Shape は 0 球、1 直方体、2 矢印、3 円柱、4 平面、5 線分、6 チューブ、7 Delaunay、8 ラベル、9 ボリュームです。
  Layer は描画する行の層、Position は3成分の式です。線分は End に終点を指定します。数値定数を含む式も引用できます。
  例えば0層にフレーム、1層に点があれば `Layer: 1, PageLayer: 0` でフレーム単位に移動できます。PageLayer の既定値 −1 は全体表示です。
- Scene は複数の Draw をまとめてページを同期します。別々の Tree の同期には各 Draw の EventField にページ層の一意な整数または文字列フィールドを指定します。
  Scene に接続していない Draw も描画されます。Save は出力候補を定義します。実行だけではファイルは作成されず、データの書き出しには Editor の Save output… を使います。
