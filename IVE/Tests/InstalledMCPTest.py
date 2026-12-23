import asyncio
import base64
import json
import os
import shutil
import struct
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

from mcp import Client, StdioServerParameters


def query_ive(ive: Path, directory: Path, *arguments: str):
	# テストごとに保存先を子プロセスだけに渡す。親の環境や利用者の設定には触れない。
	return subprocess.run(
		[ive, *arguments], env={**os.environ, "IVE_USER_DATA_DIR": str(directory)},
		capture_output=True, encoding="utf-8", timeout=10, creationflags=subprocess.CREATE_NO_WINDOW if sys.platform == "win32" else 0,
	)


async def check_inspection(client: Client, request: dict, run: dict, root: Path, calculation: str, reader: Path):
	async def inspect(operation: str, **params):
		result = await client.call_tool(operation, {"instance_id": request["instance_id"], **params})
		assert not result.is_error, result
		return result.structured_content

	# 実行結果のIDで同じSource、Scene、Actorに戻れることを確認する。
	view = await inspect("describe_view")
	source = view["sources"][0]
	scene = source["scenes"][0]
	actor = scene["actors"][0]
	assert source["source_id"] == run["source_id"] and scene["scene_id"] == run["scene_id"]
	assert actor == run["actors"][0] and actor["layer"] == 0 and actor["page_layer"] == -1
	definition = await inspect("get_workflow", scene_id=scene["scene_id"])
	assert Path(definition["base_directory"]) == Path(request["base_directory"])
	validation = await client.call_tool("validate_workflow", {"workflow_yaml": definition["workflow_yaml"]})
	assert not validation.is_error and validation.structured_content["name"] == "XYZ 点群", validation

	# 元の4行と抽出後の3行を区別する。内部の来歴フィールドは列一覧にも値にも出さない。
	original = source["inputs"][0]["data_id"]
	data_id = actor["data_id"]
	assert original != data_id
	input_tree = await inspect("describe_data", data_id=original)
	assert input_tree["layers"][1]["count"] == 4 and Path(input_tree["reader_library"]).name == reader.name
	extracted = await inspect("describe_data", data_id=data_id)
	assert extracted["inputs"][0]["data_id"] == original and extracted["layers"][1]["count"] == 3
	assert [f["name"] for f in extracted["layers"][1]["fields"]] == ["px", "py", "pz"]
	# 同じ式を一段ずつ集約し、元のTreeとExtract後の列名を取り違えないことも確認する。
	point = await inspect("validate_expression", data_id=data_id, expression="px > 0")
	assert point["numeric"] and point["layer"] == 0 and point["type"] == "I08", point
	group = await inspect("validate_expression", data_id=original, expression="exist(x > 0)")
	assert group["valid"] and group["scope"] == "schema" and group["layer"] == -1, group
	rows = await inspect("read_rows", data_id=original, offset=1, limit=1, fields=["x"])
	assert rows["total"] == 4 and rows["next_offset"] == 2 and rows["parent"]["values"]["source"] == "points.xyz"
	assert rows["rows"][0]["values"] == {"x": 10}
	display = await inspect("read_actor_rows", actor_id=actor["actor_id"], limit=1)
	assert display["total"] == 3 and display["rows"][0]["values"] == {"px": 10, "py": 0, "pz": 0}
	trace = await inspect("trace_row", data_id=data_id, bpos=display["rows"][0]["bpos"])
	assert trace["rows"][0]["inputs"] == [1] and trace["rows"][0]["bpos"] == [0]
	assert trace["rows"][1]["data_id"] == original and trace["rows"][1]["bpos"] == [1]
	assert trace["rows"][1]["values"]["x"] == 10 and trace["rows"][1]["inputs"] == []
	assert (await inspect("read_selection"))["rows"] == []

	# 画像はテキスト中のパスではなくPNGそのもの。IHDRの実寸とMCPの応答を照合する。
	capture = await client.call_tool("capture_view", {"instance_id": request["instance_id"]})
	assert not capture.is_error and len(capture.content) == 1, capture.is_error
	image = capture.content[0]
	assert image.type == "image" and image.mime_type == "image/png"
	png = base64.b64decode(image.data, validate=True)
	assert png.startswith(b"\x89PNG\r\n\x1a\n") and len(png) > 1024
	width, height = struct.unpack(">II", png[16:24])
	assert (width, height) == (capture.structured_content["width"], capture.structured_content["height"])
	assert width > 0 and height > 0 and capture.structured_content["instance_id"] == request["instance_id"]

	# 不正な位置をTreeへ渡す前に検出し、選択やページを変更しない。
	for operation, params in (
		("read_rows", {"data_id": original, "parent": [4]}),
		("read_rows", {"data_id": data_id, "limit": 101}),
		("trace_row", {"data_id": data_id, "bpos": [-1]}),
		("read_actor_rows", {"actor_id": "missing"}),
		("describe_data", {"data_id": "missing"}),
		("validate_expression", {"data_id": data_id, "expression": "x > 0"}),
		("validate_expression", {"data_id": original, "expression": "exist("}),
		("validate_expression", {"data_id": original, "expression": " "}),
		("set_page", {"actor_id": actor["actor_id"], "page": 0}),
		("pick_row", {"actor_id": actor["actor_id"], "bpos": [4]}),
		("find_rows", {"actor_id": actor["actor_id"], "expression": "unknown_column > 0"}),
		("find_rows", {"actor_id": actor["actor_id"], "expression": "1", "all_matches": True, "backward": True}),
		("set_visibility", {"item_id": "missing", "visible": False}),
		("run_calculation", {"calculation_yaml": calculation}),
	):
		result = await client.call_tool(operation, {"instance_id": request["instance_id"], **params})
		assert result.is_error, result
	assert await inspect("describe_view") == view

	# GUIで読み込むフォルダーへ置いた定義も、再起動せず一覧から取得して編集できる。
	(root / "workflows/test-xyz.yaml").write_text(request["workflow_yaml"], encoding="utf-8")
	assert any(item["workflow_id"] == "test-xyz" for item in (await inspect("list_workflows"))["workflows"])
	saved = await inspect("get_saved_workflow", workflow_id="test-xyz")
	assert Path(saved["base_directory"]) == root / "workflows" and saved["name"] == "XYZ 点群"
	result = await client.call_tool("validate_workflow", {"workflow_yaml": saved["workflow_yaml"]})
	assert not result.is_error, result

	# 最初の二点を順に選ぶ。Ctrl付きの再選択は解除になる。
	target = actor["actor_id"]
	first = display["rows"][0]["bpos"]
	await inspect("pick_row", actor_id=target, bpos=first)
	await inspect("focus_view", scope="selection")
	for count in (2, 1, 2):
		picked = await inspect("pick_row", actor_id=target, bpos=[1], append=True)
		assert picked["selection_count"] == count, picked
	assert [row["bpos"] for row in (await inspect("read_selection"))["rows"]] == [[0], [1]]

	# 例の式を元入力とExtractで別々に評価する。応答の行数制限は計算対象を減らさない。
	preview = await inspect("preview_calculation", calculation_yaml=calculation, limit=1)
	assert preview["total"] == 2 and preview["rows"] == [[10, 100]] and preview["next_offset"] == 1, preview
	rest = await inspect("preview_calculation", calculation_yaml=calculation, offset=preview["next_offset"])
	assert rest["rows"] == [[0, 100]] and "next_offset" not in rest, rest
	extracted = "Name: Extract\nMode: 0\nExpressions: [px, py]"
	preview = await inspect("preview_calculation", calculation_yaml=extracted, extract_ids=[data_id, data_id])
	assert preview["rows"] == [[10, 0], [0, 10]], preview
	for mode in (1, 2):
		pair = f"Name: 差\nMode: {mode}\nExpressions: ['r1:x-r0:x']"
		preview = await inspect("preview_calculation", calculation_yaml=pair)
		assert preview["rows"] == [[-10]], preview

	# 保存した条件を満たす場合だけ直接実行できる。実行してもプリセットの追加や上書きはしない。
	condition = "Selection: {Objects: [{Workflow: XYZ 点群, Draw: Spheres}], RepeatType: true}"
	path = root / "calculations/test-xyz.yaml"
	definition = "Id: test-xyz\n" + condition + "\n" + calculation
	path.write_text(definition, encoding="utf-8")
	presets = (await inspect("list_calculations"))["calculations"]
	assert any(p["calculation_id"] == "test-xyz" and p["matches_selection"] for p in presets), presets
	saved = await inspect("get_calculation", calculation_id="test-xyz")
	ran = await inspect("run_calculation", calculation_yaml=saved["calculation_yaml"])
	assert ran["rows"] == [[10, 100], [0, 100]] and ran["view"]["selection_count"] == 2, ran
	assert list(path.parent.glob("*.yaml")) == [path] and path.read_text(encoding="utf-8") == definition
	for invalid in (
		{"calculation_yaml": definition.replace("Spheres", "Other")},
		{"calculation_yaml": extracted, "extract_ids": [original, original]},
		{"calculation_yaml": extracted, "extract_ids": [data_id]},
		{"calculation_yaml": calculation, "limit": 101},
	):
		result = await client.call_tool("preview_calculation", {"instance_id": request["instance_id"], **invalid})
		assert result.is_error, result

	# 検索条件が元入力に対する場合でも返る位置は描画Treeのもの。末尾で先頭には戻らない。
	assert (await inspect("clear_selection"))["selection_count"] == 0
	found = await inspect("find_rows", actor_id=target, expression="px == 10")
	assert found["match_count"] == 1 and found["first_bpos"] == first, found
	found = await inspect("find_rows", actor_id=target, data_id=original, expression="y > 0", focus=False)
	assert found["first_bpos"] == [1], found
	found = await inspect("find_rows", actor_id=target, expression="px >= 0", after=found["first_bpos"])
	assert found["first_bpos"] == [2], found
	end = await inspect("find_rows", actor_id=target, expression="px >= 0", after=found["first_bpos"])
	assert end["match_count"] == 0 and (await inspect("read_selection"))["rows"][0]["bpos"] == [2]
	# 前回の描画位置を起点に、元の入力の条件でも逆方向へ検索できる。先頭では選択を保つ。
	previous = await inspect("find_rows", actor_id=target, data_id=original, expression="y > 0",
							 after=found["first_bpos"], backward=True, focus=False)
	assert previous["first_bpos"] == [1], previous
	begin = await inspect("find_rows", actor_id=target, expression="px >= 0", after=first, backward=True)
	assert begin["match_count"] == 0 and (await inspect("read_selection"))["rows"][0]["bpos"] == [1]
	last = await inspect("find_rows", actor_id=target, expression="px >= 0", backward=True)
	assert last["first_bpos"] == [2], last
	all_rows = await inspect("find_rows", actor_id=target, expression="px >= 0", all_matches=True)
	assert all_rows["match_count"] == 3 and all_rows["selection_count"] == 3, all_rows
	await inspect("clear_selection")
	hidden = await inspect("set_visibility", item_id=scene["scene_id"], visible=False)
	child = hidden["sources"][0]["scenes"][0]["actors"][0]
	assert child["checked"] and not child["visible"], child
	await inspect("set_visibility", item_id=scene["scene_id"], visible=True)
	for scope in ("actor", "scene"):
		await inspect("focus_view", scope=scope, actor_id=target)

	# 同名で再実行しても、入力の共有と実行ごとの出力をIDで区別できる。
	repeated = await client.call_tool("run_workflow", request)
	assert not repeated.is_error, repeated
	second = repeated.structured_content
	assert second["source_id"] == source["source_id"] and second["scene_id"] != scene["scene_id"]
	assert second["actors"][0]["actor_id"] != actor["actor_id"] and second["actors"][0]["data_id"] != data_id
	assert (await inspect("describe_view"))["sources"][0]["scenes"][0]["actors"][0]["actor_id"] == actor["actor_id"]

	# 計算結果から作ったAnchorの位置も通常のActorと同じ手順で取得できる。
	await inspect("pick_row", actor_id=target, bpos=first)
	anchor = calculation.replace("Actions: []", """
Actions:
  - Kind: anchor
    Name: Calculated point
    Anchor: {Version: 1, Shape: 0, Position: [rows_v0, '0', '0']}""")
	assert (await inspect("preview_calculation", calculation_yaml=anchor))["action_count"] == 1
	assert not (await inspect("describe_view"))["anchors"]
	rendered = await inspect("run_calculation", calculation_yaml=anchor)
	anchors = rendered["view"]["anchors"]
	assert len(anchors) == 1, anchors
	points = await inspect("read_actor_rows", actor_id=anchors[0]["actor_id"])
	assert points["rows"][0]["values"] == {"rows_v0": 10, "rows_v1": 100}, points


async def check_drawing(client: Client, ive: Path, directory: Path, reader: Path, resources: Path, yaml: str, plot: str, maps: str, annotations: str, calculation: str):
	if sys.platform == "win32":
		# 試験側がコンソールを隠していても、通常起動で開く設定に戻っていないことを確認する。
		# PE署名とCOFFヘッダーの直後にあるオプションヘッダーのSubsystemを読む。
		with ive.open("rb") as executable:
			executable.seek(0x3c)
			pe_offset, = struct.unpack("<I", executable.read(4))
			executable.seek(pe_offset + 4 + 20 + 68)
			subsystem, = struct.unpack("<H", executable.read(2))
			assert subsystem == 2, "ADAPT-IVE.exe requires IMAGE_SUBSYSTEM_WINDOWS_GUI"

	root = directory / "ADAPT-IVE"
	# 実際にGUIを起動する前に、通常設定の保存先と不正な指定に対する動作を確認する。
	result = query_ive(ive, directory, "--check-settings")
	assert result.returncode == 0, result.stderr
	settings = root / "ADAPT-IVE.user.yaml"
	assert Path(result.stdout.strip()) == settings and settings.is_file()
	for invalid in (Path("relative"), settings):
		result = query_ive(ive, invalid, "--check-settings")
		assert result.returncode == 1 and "IVE_USER_DATA_DIR" in result.stderr, result

	# MCPと同じ領域に試験用のウィンドウを起動する。起動完了前の実行は再試行する。
	with subprocess.Popen(
		[ive], env={**os.environ, "IVE_USER_DATA_DIR": str(directory)}, creationflags=subprocess.CREATE_NO_WINDOW if sys.platform == "win32" else 0,
	) as window:
		try:
			for _ in range(100):
				assert window.poll() is None, window.returncode
				result = await client.call_tool("list_instances", {})
				assert not result.is_error, result
				instances = result.structured_content["instances"]
				if instances:
					break
				await asyncio.sleep(0.1)
			assert len(instances) == 1 and instances[0]["pid"] == window.pid, instances
			instance_id = instances[0]["instance_id"]

			# 同じ配布物でも保存先が異なれば、IDを明示しても別環境のウィンドウに届かない。
			other = directory.parent / "別環境"
			result = query_ive(ive, other, "--list-instances")
			assert result.returncode == 0 and not json.loads(result.stdout)["instances"], result
			result = query_ive(ive, other, "--describe-view", instance_id)
			assert result.returncode == 1 and "not running" in result.stderr, result

			# ファイル名だけで追加Readerを発見し、手引きと同じ3点を描画できることを確認する。
			for folder in ("plugins/readers", "workflows", "calculations"):
				assert (root / folder).is_dir()
			shutil.copyfile(reader, root / "plugins/readers" / reader.name)
			request = {
				"workflow_yaml": yaml.replace("./ExampleIVEReader.dll", reader.name),
				"base_directory": str(resources / "SDK/Reader/examples/reader-plugin"),
				"instance_id": instance_id,
			}
			for _ in range(30):
				result = await client.call_tool("run_workflow", request)
				if not result.is_error or "busy or starting" not in str(result.content):
					break
				await asyncio.sleep(0.1)
			assert not result.is_error, result
			assert result.structured_content["actors"][0]["page_rows"] == 3, result
			await check_inspection(client, request, result.structured_content, root, calculation, reader)

			# 配布した手引きの散布図とヒストグラムを同時に描く。ビン数とは独立に集計対象の行数を返す。
			if os.environ.get("ADAPT_GNUPLOT_PATH"):
				request["workflow_yaml"] = request["workflow_yaml"].split("  - Id: Spheres")[0] + plot
				result = await client.call_tool("run_workflow", request)
				assert not result.is_error, result
				run = result.structured_content
				assert not run["actors"] and run["plots"] == [
					{"node": "Distribution", "style": "Histogram", "layer": 0, "rows": 3},
					{"node": "XY", "style": "Points", "layer": 0, "rows": 3},
				], run
				result = await client.call_tool("describe_view", {"instance_id": instance_id})
				assert not result.is_error, result
				scenes = (scene for source in result.structured_content["sources"] for scene in source["scenes"])
				assert next(scene for scene in scenes if scene["scene_id"] == run["scene_id"])["plots"] == run["plots"]

				# 実行済みSceneからも色・サイズの式とカラーバーの設定を取得できる。
				result = await client.call_tool("get_workflow", {"instance_id": instance_id, "scene_id": run["scene_id"]})
				assert not result.is_error, result
				definition = result.structured_content["workflow_yaml"]
				for key in ("VariableColor", "VariableSize", "Palette", "ColorRange", "ColorBox", "ColorLabel",
							"ReferenceInputs", "ValueCalculations", "total_z", "ValueRef"):
					assert key in definition, definition

				# Plot単独では系列を省略できる。度数表の範囲と空ビンの信頼区間を確認する。
				target = {"instance_id": instance_id, "scene_id": run["scene_id"], "node": "Distribution"}
				result = await client.call_tool("read_plot_data", target)
				assert not result.is_error, result
				bins = result.structured_content["rows"]
				assert [row["count"] for row in bins] == [2, 0, 1], bins
				assert bins[0]["bin_min"] == -2.5 and bins[-1]["bin_max"] == 12.5, bins
				assert bins[1]["y_low"] == 0 and bins[1]["y_high"] > 0, bins

				# Canvasにまとめた後も、元の系列からExtractとReaderまで位置を辿れる。
				request["workflow_yaml"] += (
					"\n  - Id: Overlay\n    Type: Canvas\n    Inputs: [XY, Distribution]\n"
					"    Settings: {Width: 800, Height: 600, XRange: [-3, 13], YRange: [0.1, 20], YLog: true}\n"
				)
				result = await client.call_tool("run_workflow", request)
				assert not result.is_error, result
				run = result.structured_content
				assert len(run["plots"]) == 1 and run["plots"][0]["node"] == "Overlay", run
				assert [item["node"] for item in run["plots"][0]["series"]] == ["XY", "Distribution"]
				target = {"instance_id": instance_id, "scene_id": run["scene_id"], "node": "Overlay"}
				capture = await client.call_tool("capture_plot", target)
				assert not capture.is_error and len(capture.content) == 1, capture.is_error
				image = capture.content[0]
				assert image.type == "image" and image.mime_type == "image/png"
				png = base64.b64decode(image.data, validate=True)
				assert struct.unpack(">II", png[16:24]) == (800, 600)
				axes = capture.structured_content
				assert axes["x_range"] == [-3, 13] and axes["y_range"] == [0.1, 20] and axes["y_log"], axes
				for invalid in ({}, {"series": "missing"}, {"series": "XY", "limit": 101}, {"node": "XY"}):
					result = await client.call_tool("read_plot_data", {**target, **invalid})
					assert result.is_error, invalid
				result = await client.call_tool("read_plot_data", {**target, "series": "XY", "offset": 1, "limit": 1})
				assert not result.is_error, result
				page = result.structured_content
				assert page["next_offset"] == 2 and page["total"] == 3 and page["rows"][0]["bpos"] == [1], page
				assert page["columns"] == ["x", "y", "color", "size", "bpos"], page
				result = await client.call_tool("trace_row", {
					"instance_id": instance_id, "data_id": page["data_id"], "bpos": page["rows"][0]["bpos"],
				})
				assert not result.is_error and result.structured_content["rows"][1]["bpos"] == [2], result

				# 同じ4点をReaderから直接描く。度数表はXから進み、格子は入力位置を保持する。
				request["workflow_yaml"] = request["workflow_yaml"].split("  - Id: Selected")[0] + maps
				result = await client.call_tool("run_workflow", request)
				assert not result.is_error, result
				target = {"instance_id": instance_id, "scene_id": result.structured_content["scene_id"]}
				result = await client.call_tool("read_plot_data", {**target, "node": "Density"})
				assert not result.is_error, result
				cells = result.structured_content["rows"]
				assert [cell["count"] for cell in cells] == [2, 1, 1, 0, 0, 0], cells
				assert cells[5]["x_min"] == 5 and cells[5]["y_max"] == 25, cells
				result = await client.call_tool("read_plot_data", {**target, "node": "Field"})
				assert not result.is_error, result
				cells = result.structured_content["rows"]
				assert [cell["z"] for cell in cells] == [0, 10, -10, 0] and cells[3]["bpos"] == [3], cells
				for node in ("Density", "Field"):
					capture = await client.call_tool("capture_plot", {**target, "node": node})
					assert not capture.is_error and capture.content[0].mime_type == "image/png"

				# 同じセルを暗黙に上書きしない。
				request["workflow_yaml"] = request["workflow_yaml"].replace("'x + z'", "x").replace("'y + z'", "y")
				result = await client.call_tool("run_workflow", request)
				assert result.is_error and "duplicate" in str(result.content), result

				# 帯、矢印、ラベルを同じCanvasに重ね、表示した各系列の式の値を確認する。
				request["workflow_yaml"] = request["workflow_yaml"].split("  - Id: Density")[0] + annotations
				result = await client.call_tool("run_workflow", request)
				assert not result.is_error, result
				target = {"instance_id": instance_id, "scene_id": result.structured_content["scene_id"], "node": "Annotated"}
				capture = await client.call_tool("capture_plot", target)
				assert not capture.is_error and capture.content[0].mime_type == "image/png"
				for series, values in (
					("Band", {"y_below": 4}),
					("Arrows", {"delta_x": -1, "delta_y": 2, "color": 0}),
					("Names", {"label": "points.xyz", "color": 0}),
				):
					result = await client.call_tool("read_plot_data", {**target, "series": series, "offset": 2, "limit": 1})
					assert not result.is_error, result
					assert result.structured_content["rows"] == [{"x": 20, "y": 7, "bpos": [2], **values}], result
		finally:
			# 自分で起動した試験用プロセスだけを終了し、一時領域の解放を待つ。
			if window.poll() is None:
				window.terminate()


async def check_server(executable: Path, reader: Path, directory: Path):
	# 開発用のPythonやQtをPATHから外し、配布フォルダーの外からstdioで接続する。
	system_path = os.environ["SystemRoot"] + r"\System32" if sys.platform == "win32" else "/usr/bin:/bin"
	params = StdioServerParameters(
		command=str(executable),
		env={"PATH": system_path, "IVE_USER_DATA_DIR": str(directory)},
	)
	async with Client(params, read_timeout_seconds=15) as client:
		tools = (await client.list_tools()).tools
		changes = {
			"run_workflow", "set_page", "pick_row", "clear_selection", "find_rows", "set_visibility", "focus_view",
			"run_calculation",
		}
		assert {tool.name for tool in tools} == {
			*changes, "list_instances", "describe_view", "get_development_guide", "validate_workflow",
			"describe_data", "read_rows", "read_actor_rows", "read_selection", "trace_row", "get_workflow", "capture_view",
			"capture_plot", "read_plot_data",
			"list_workflows", "get_saved_workflow", "list_calculations", "get_calculation",
			"validate_calculation", "preview_calculation", "validate_expression", "list_expression_functions",
		}
		for tool in tools:
			assert tool.annotations.read_only_hint == (tool.name not in changes)

		# 本体の起動前でも、同名の関数・演算子が持つ引数の数や個別構文を調べられる。
		result = await client.call_tool("list_expression_functions", {})
		assert not result.is_error, result
		catalog = result.structured_content
		assert catalog["regular"]["make_bpos"]["arities"] == [1, 2, 3]
		assert catalog["operator"]["-"]["arities"] == [1, 2]
		assert catalog["field"]["at"]["arities"] == [1, 2, 3]
		assert catalog["field"]["outer"]["arities"] == [1] and catalog["join"]["tryjoin"]["arities"] == [1]
		assert catalog["container"]["pos0"]["arities"] == [0] and catalog["container"]["size"]["arities"] == [1, 2]
		assert catalog["layer"]["exist"]["example"] == "exist(value > 0)"
		assert catalog["layer"]["count_if"]["arities"] == [1] and catalog["layer"]["mean_if"]["arities"] == [2]
		result = await client.call_tool("list_expression_functions", {"category": "layer"})
		assert not result.is_error and result.structured_content == {"layer": catalog["layer"]}, result

		# 実行中のIVEやソースツリーに依存せず、同じ配布先の開発資料が取得できることを調べる。
		result = await client.call_tool("get_development_guide", {"topic": "reader"})
		assert not result.is_error, result
		data = result.structured_content
		# 配布物のレイアウトをサーバーの回答とは独立に検査する。
		windows = sys.platform == "win32"
		binary = executable.parent.parent if windows else executable.parent
		root = binary.parent / "Resources" if sys.platform == "darwin" else binary
		sdk = root / "SDK" / "Reader"
		assert Path(data["sdk"]) == sdk
		assert data["guide"] == (sdk / "DevelopmentGuide.md").read_text(encoding="utf-8")
		assert Path(data["reference"]).is_file()
		assert Path(data["checker"]) == binary / ("ADAPT-IVE-ReaderCheck.exe" if windows else "ADAPT-IVE-ReaderCheck") and Path(data["checker"]).is_file()
		for header in ("Reader.h", "ReaderABI.h", "Writer.h", "WriterABI.h"):
			assert (Path(data["include"]) / header).is_file()
		for sample in ("CMakeLists.txt", "Reader.cpp", "MultiReader.cpp", "points.xyz"):
			assert (Path(data["examples"]) / sample).is_file()

		# 本体から取得した型と設定名を照合する。手引きの例は相対パスのDLLがなくても構造検証できる。
		result = await client.call_tool("get_development_guide", {"topic": "workflow"})
		assert not result.is_error, result
		data = result.structured_content
		assert Path(data["sdk"]) == root / "SDK" / "Workflow"
		assert data["nodes"]["Draw"]["input_types"] == ["Tree"]
		assert data["nodes"]["Plot"]["input_types"] == ["Tree"]
		assert data["nodes"]["Plot"]["output_type"] == "Series"
		assert data["nodes"]["Canvas"]["input_types"] == ["Series"]
		for node in ("Filter", "Extract", "Draw", "Plot", "Canvas", "StringFormat"):
			assert data["nodes"][node]["reference_input"]
		assert data["nodes"]["Join"]["reference_output"] and not data["nodes"]["Join"]["reference_input"]
		assert "VariableColor" in data["nodes"]["Plot"]["initial_settings_yaml"]
		assert "VariableSize" in data["nodes"]["Plot"]["initial_settings_yaml"]
		assert "PageLayer" in data["nodes"]["Draw"]["initial_settings_yaml"]
		assert data["nodes"]["Scene"]["max_inputs"] is None
		assert data["nodes"]["Reader"]["output_type"] == "Tree"
		yaml = data["guide"].split("```yaml\n")[1].split("\n```")[0]
		# Windowsのコマンドライン長を超える文書と日本語の名前も標準入力で渡す。
		yaml = "# " + "x" * 70000 + "\n" + yaml
		result = await client.call_tool("validate_workflow", {"workflow_yaml": yaml})
		assert not result.is_error, result
		assert result.structured_content == {
			"valid": True, "scope": "structure", "name": "XYZ 点群", "node_count": 6,
			"readers": ["Points"], "drawings": ["Spheres"], "plots": [],
		}
		plot = "\n".join(block.split("\n```")[0] for block in data["guide"].split("```yaml\n")[2:4])
		result = await client.call_tool("validate_workflow", {"workflow_yaml": yaml + "\n" + plot})
		assert not result.is_error and result.structured_content["plots"] == ["Distribution", "XY"], result

		# Plot向けにも同じ手引きを配布し、掲載している重ね描きの例をそのまま検証する。
		result = await client.call_tool("get_development_guide", {"topic": "plot"})
		assert not result.is_error, result
		charts = result.structured_content
		assert set(charts["nodes"]) == {"Plot", "Canvas"}
		assert "capture_plot" in charts["guide"] and "read_plot_data" in charts["guide"]
		maps = charts["guide"].split("```yaml\n")[5].split("\n```")[0]
		annotations = charts["guide"].split("```yaml\n")[6].split("\n```")[0]
		overlay = charts["guide"].split("```yaml\n")[4].split("\n```")[0]
		result = await client.call_tool("validate_workflow", {"workflow_yaml": yaml + "\n" + plot + "\n" + overlay})
		assert not result.is_error and result.structured_content["plots"] == ["Comparison", "Distribution"], result

		# 未定義の参照名は実データを開く前に検出する。
		invalid = plot.replace("ValueRef: total_z", "ValueRef: missing")
		result = await client.call_tool("validate_workflow", {"workflow_yaml": yaml + "\n" + invalid})
		assert result.is_error and "missing" in str(result.content), result

		# 可変サイズに対応しない形式は、Gnuplotの有無にかかわらず構造検証で拒否する。
		invalid = plot.replace("Style: Points", "Style: Lines")
		result = await client.call_tool("validate_workflow", {"workflow_yaml": yaml + "\n" + invalid})
		assert result.is_error and "VariableSize" in str(result.content), result

		# Filterから直接Drawへは接続できない。修正箇所を特定できるエラーをクライアントへ戻す。
		invalid = yaml.replace("Inputs: [Coordinates]", "Inputs: [Selected]")
		result = await client.call_tool("validate_workflow", {"workflow_yaml": invalid})
		assert result.is_error and "Spheres" in str(result.content) and "Extract" in str(result.content), result
		for malformed in ("Version: [", "Version: 1\nNodes: []"):
			result = await client.call_tool("validate_workflow", {"workflow_yaml": malformed})
			assert result.is_error, result

		# 使い方の説明と計算の構造検証にはウィンドウも選択も必要ない。
		result = await client.call_tool("get_development_guide", {"topic": "usage"})
		assert not result.is_error and "pick_row" in result.structured_content["guide"], result
		result = await client.call_tool("get_development_guide", {"topic": "expression"})
		assert not result.is_error and "count_if(exist(" in result.structured_content["guide"], result
		assert result.structured_content["guide"] == (root / "SDK/Workflow/Expression.md").read_text(encoding="utf-8")
		result = await client.call_tool("get_development_guide", {"topic": "calculation"})
		assert not result.is_error, result
		calculation = result.structured_content["guide"].split("```yaml\n")[1].split("\n```")[0]
		result = await client.call_tool("validate_calculation", {"calculation_yaml": calculation})
		assert not result.is_error and result.structured_content["action_count"] == 0, result
		assert not result.structured_content["writes_clipboard_on_run"]
		text_action = calculation.replace("Actions: []", "Actions: [{Kind: text}]")
		result = await client.call_tool("validate_calculation", {"calculation_yaml": text_action})
		assert not result.is_error and result.structured_content["writes_clipboard_on_run"], result
		for invalid in (
			"", calculation.replace("Mode: 0", "Mode: 3"), calculation.replace("Actions: []", "Actions: {}"),
			text_action.replace("Kind: text", "Kind: text, Clipboard: 'false'"),
			calculation + "\nSelection: {Objects: invalid}",
		):
			result = await client.call_tool("validate_calculation", {"calculation_yaml": invalid})
			assert result.is_error, result

		# 初回の問い合わせでは空の一覧と、GUI起動時に使われるユーザー用ルートを返す。
		result = await client.call_tool("list_instances", {})
		assert not result.is_error, result
		assert Path(result.structured_content["user_resource_root"]) == directory / "ADAPT-IVE"
		assert result.structured_content["instances"] == []

		# 実際の作業中の画面には接続せず、存在しないIDに対するIVE側のエラーを確認する。
		result = await client.call_tool("describe_view", {"instance_id": "missing-instance"})
		assert result.is_error and "not running" in str(result.content), result
		result = await client.call_tool("run_workflow", {
			"workflow_yaml": yaml, "base_directory": str(root), "instance_id": "missing-instance",
		})
		assert result.is_error and "not running" in str(result.content), result
		await check_drawing(client, binary / ("ADAPT-IVE.exe" if windows else "ADAPT-IVE"), directory, reader, root, yaml, plot, maps, annotations, calculation)


if __name__ == "__main__":
	with TemporaryDirectory() as temporary:
		asyncio.run(check_server(Path(sys.argv[1]), Path(sys.argv[2]), Path(temporary).resolve() / "試験 用"))
