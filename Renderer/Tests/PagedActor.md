# Renderer の PagedActor 対応

```cpp
auto* paged = MakePagedActor<Line>(tree, 0_layer,
    start(x, y, z), end(x2, y2, z2), color(1., 0., 0.));
renderer.AddPagedActor(paged);
renderer.Render(false);

paged->ShowPage(1);
renderer.Refresh();
```

- `AddPagedActor` / `AddPagedActors` は所有権を Renderer に移します。登録元のコンテナや引数が参照する値は PagedActor より長く生存させてください。
- `RemovePagedActor` / `RemoveAllPagedActors` は本体と内部 Actor を削除します。
- `ExcludePagedActor` / `ExcludeAllPagedActors` は描画から外し、所有権を呼び出し側に戻します。
- 通常 Actor と PagedActor のインデックス・一括操作は別です。`GetActors()` は通常 Actor、`GetPagedActors()` は PagedActor、`GetAllActors()` は両方の現在の Actor を返します。
- `SetLightingAll`、`SetOpacityAll` などの全体操作とピッキングは両方を対象にします。
- コンテナの内容を変更した際は `paged->Update()` を呼びます。ページ数が減った場合は末尾に移り、空になった場合は描画データを消去します。
- 描画ごとに現在の範囲・座標軸・クリッピングを更新します。カメラ位置と描画属性はページ変更時にも保持します。
- 独自の `AbstractPagedActor` は登録中の内部 Actor と VTK prop を置換せず、データを更新してください。内部 Actor の通常 Actor としての二重登録は拒否します。

回帰テストは `RendererPagedActorTest` ターゲットをビルドし、生成された実行ファイルを VTK DLL が利用できる環境で実行します。オフスクリーン描画、ページ切り替え・縮小・空状態・再追加、所有権、座標軸、全体操作を検証します。
