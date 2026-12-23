# 選択したデータの計算

Tools > Calculate / output selection… で設定する式と出力を YAML で指定します。
保存済みの設定は `list_calculations` から選び、`get_calculation(calculation_id)` の `calculation_yaml` を編集できます。
新しく計算する場合もプリセットの保存は不要です。
演算子と階層関数は `get_development_guide("expression")` を参照してください。
選択された行の組み合わせを評価する場合は `preview_calculation` で確認します。

## XYZ 点群の例

Workflow の手引きの例を実行し、描画した点を選択します。元の入力の x 座標と原点からの距離の二乗を求めます。

```yaml
Version: 1
Name: XYZ 座標
Mode: 0
Expressions: [x, 'x*x + y*y + z*z']
Actions: []
```

1. `validate_calculation(calculation_yaml)` は画面を起動せずに構造を検証します。列名や式の評価には実データが必要です。
2. `read_selection` で対象と順序を確認します。`preview_calculation` に上の全文を渡すと、点 (10, 0, 0) と (0, 10, 0) の場合、
   `rows` は `[[10, 100], [0, 100]]` です。列順は Expressions と同じです。出力処理と前回実行設定の更新は行いません。
3. 値の確認だけならここで完了です。出力が必要なら Actions と対象を確認して `run_calculation` を一度実行します。
   全結果に出力処理を行い、GUI の前回実行設定を更新します。プリセットファイルの保存は GUI の Save as… または Export… で行えます。

プレビューは既定で20行、最大100行です。`next_offset` があれば次の `offset` に渡します。
毎回再計算するため、途中で選択や条件を変更しないでください。実行時の応答は先頭100行までです。

## 入力と評価方法

- 既定では元の入力を使います。Extract 後の列で計算する場合は、`read_selection` の順に各行の Extract の `data_id` を
  `extract_ids` に並べます。元の入力を使う行は `null` とします。例の Extract では x の代わりに px を使います。
- Mode は 0 が各データ、1 が連続する二つずつ、2 が選択したデータを組み合わせた計算です。
  例えば Mode を 1、Expressions を `['r1:x-r0:x']` にすると、上の二点では x の差は −10 です。
- Selection を省略すると選択順で計算します。条件付きプリセットでは Workflow と Draw の種類、個数、Anchor 数を照合します。
  AnyOrder が有効なときは条件表の順に並べ替えます。RepeatType は Mode 0 または 1 で同じ種類の個数を可変にします。
- 出力しない場合は `Actions: []` を指定します。コンソールのみに出力する例は
  `Actions: [{Kind: text, Console: true, Clipboard: false, Stdout: false}]` です。
  text の Clipboard を省略するとクリップボードを上書きします。真偽値は引用符で囲みません。従来の Format 指定も文字列出力を伴います。
  検証とプレビューの `writes_clipboard_on_run` は、実行時にクリップボードへ出力する設定かどうかを示します。
  Anchor 作成や描画を含む場合は GUI で設定したプリセットを読み、対象と出力先を確認してください。
