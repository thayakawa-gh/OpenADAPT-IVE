# ADAPT-IVE の画面操作

使い方だけを尋ねられたときは、画面を変更せずに GUI での手順を案内してください。
実際に操作するときは `list_instances` で対象を確認し、以後は同じ `instance_id` を指定します。
複数の候補を区別できない場合は、どの画面か利用者に確認します。

## データを開く

- 保存済みの Workflow は `list_workflows` から選び、`get_saved_workflow(workflow_id)` で定義と基準ディレクトリを取得します。
  既に表示中の Scene の実行内容を調べるときは `get_workflow(scene_id)` を使います。
- 未対応の形式では `get_development_guide("reader")` と `get_development_guide("workflow")` を参照します。
  ファイルの列、単位、何をどう描画したいかを確認し、Reader と合わせて描画用の Workflow を提案します。
- Workflow Editor でノードを編集して Run するのと同様に、YAML 全文を編集し、`validate_workflow`、`run_workflow` の順に呼びます。
  相対パスの基準を `base_directory` に指定します。実行ごとに新しい Scene が追加されます。

## 他のTreeの値を式や設定に使う

1. Reader、Extract、Join の Reference 出力から、使いたいノードの Reference 入力に接続します。
2. Filter、Extract、Draw、Plot の詳細設定で Expression definitions タブを開きます。StringFormat では Parameters、Canvas では Reference values タブです。
3. 上段の Reference values で Add reference を押し、名前と参照元を選び、参照元だけで評価できる−1層の数値式を入力します。
   Evaluate references で参照元を読み込み、結果を確認できます。上下の表の境界はドラッグできます。
4. 例えば上段で offset を登録したら、自身の式に `x - ${offset}` と書けます。下段への再登録は不要です。
   StringFormat では `{offset}` と書きます。Draw や Plot の対応する数値欄では Direct value から参照名に切り替えます。

## 散布図・折れ線・ヒストグラムを見る

Workflow Editor で Reader や Extract の出力を Plot につなぎ、層、X と Y の式、Style を設定して Run します。
Histogram には X だけを指定します。詳細設定の Data でビン数・範囲・度数の誤差を指定できます。
Vectors は X、Y を始点とし、ΔX、ΔY に符号付きの変位を指定します。矢印の形は Appearance で選べます。
FilledCurves は Y と Y below の間を塗ります。Close polygon を選ぶと入力順に閉じた領域を塗ります。
Labels は Label expression に文字列または数値の式を指定します。文字の位置や回転、サイズは Appearance で調整できます。
Histogram2D は X と Y で点を数えます。Data で軸ごとにビン数と範囲を指定します。
Heatmap は等間隔の格子の中心を X と Y に、各セルの値を Z に指定します。同じ座標は一度だけ使えます。
どちらも Color & size でパレットと色の範囲を選べます。
Points、Lines、LinesPoints の X error と Y error は行ごとの対称誤差の大きさです。Appearance で色や線幅、点の種類や大きさを選べます。
行ごとに色や点の大きさを変えるには Color & size で Variable color や Variable size に数値式を入力します。
例えば高さが0～10の列 pz なら、色に `pz`、サイズに `1 + pz / 10.0` を指定できます。空欄に戻すと Appearance の固定値を使います。
色の範囲は上下限を両方空欄にすると自動で決まります。複数のグラフで色を比較する場合は同じパレットと上下限を指定します。
Workflow View で Scene を展開し、目的の Plot 行のグラフアイコンを押すと、再実行せずにそのタブを開けます。
同じ列にある Scene や Draw の目のアイコンは 3D 表示だけを切り替えます。
初期配置では Plot View は独立したウィンドウで開きます。メインウィンドウにドッキングした後も、切り離すと前回フロート時の大きさに戻ります。
移動中のドッキングを防ぐには、ツールバーの Keep floating をオンにします。ドッキング中にオンにするとその場で切り離されます。再びドッキングするにはオフにしてからドラッグします。

同じ実行に複数の Plot がある場合は Plot View のタブで切り替えます。ホイールで拡大縮小、ドラッグで移動し、Fit で全体表示に戻ります。
Copy と Save PNG… で元の画像を取り出せます。実行には Gnuplot が必要です。

同じ軸に重ねるには Canvas を追加し、各 Plot の Series 出力を順に接続します。
Canvas settings… で軸名、範囲、対数目盛、グリッド、凡例、画像サイズを選べます。
範囲を自動にする場合は最小・最大の両方を空欄にします。Plot の Title が凡例に表示されます。

Plot View の Data… で数値表を開き、上のリストから系列を選びます。
セルを範囲選択して Ctrl+C または Copy selection で、列名付きの表をコピーできます。全行を選ぶには Ctrl+A を使います。
Histogram ではビンごとの度数と、指定した場合は誤差区間を表示します。
MCP では画像は `capture_plot`、表は `read_plot_data` で取得できます。

## 描画した行を調べる

条件式を作るときは `get_development_guide("expression")` を参照してください。
子の一致件数、該当する親の件数、画面に描画された行の件数は別々に確認します。

1. `describe_view` で入力の Source、実行結果の Scene、描画単位の Actor を特定します。名前は重複し得るため操作には ID を使います。
2. ページのある Actor は GUI のページ欄で移動できます。MCP の `set_page(actor_id, page)` は先頭が 0、末尾が `page_count - 1` です。
   ページの変更で選択が解除され、連動する Actor のページも変わることがあります。
3. `read_actor_rows` で現在のページを表示順に読み、目的の行の `bpos` をそのまま `pick_row` に渡します。
   `bpos` は階層ごとの添字です。行の表示順や元データ側の添字と異なる場合があります。
   通常のクリックで選び直し、Ctrl＋クリック（`append=true`）で追加・解除します。関連行も選ばれる場合は `read_selection` で確認します。
4. GUI の Find… に対応する `find_rows` はページをまたいで検索し、一致する行を選択します。
   例えば XYZ 点群の Actor で `expression="px > 0"` を指定します。元の入力で調べるなら、その `data_id` と `expression="x > 0"` を指定します。
   `describe_data` で列名、`trace_row` で元の行を確認できます。次を探すには `first_bpos` を `after` に渡します。
   前を探すには同じ `after` に加えて `backward=true` を指定します。`after` を省略すると末尾から探します。
   全件選択には `all_matches=true`、カメラを動かさない場合は `focus=false` を指定します。選択解除は Esc または `clear_selection` です。
   利用者が続きを確認するときは、同じ Actor を選んだまま Ctrl+F で検索画面を開きます。
   Find next（Ctrl+Enter）と Find previous（Ctrl+Shift+Enter）で前後の一致へ移動できます。全件検索後はそれぞれ最初と最後の一致から始めます。
   見づらい場合は検索画面の Highlights… で通常選択、単一検索、全件検索の色と線幅を個別に調整できます。
5. ツリーのチェック欄は `set_visibility(item_id, visible)` に対応します。親が非表示なら子の `checked` が真でも `visible` は偽です。
   `focus_view` は Actor または Scene なら `actor_id` を指定し、選択した一つの対象なら `scope="selection"` を指定します。
   `capture_view` で描画領域の PNG を確認できます。

選択した行から値を計算するには Tools > Calculate / output selection… を開きます。
MCP での計算例は `get_development_guide("calculation")` で取得できます。
