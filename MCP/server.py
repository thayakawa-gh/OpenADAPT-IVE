import json
import subprocess
import sys
from pathlib import Path
from typing import Any, Literal

from mcp.server import MCPServer
from mcp.server.mcpserver.exceptions import ToolError
from mcp.types import CallToolResult, ImageContent, ToolAnnotations


server = MCPServer("ADAPT-IVE")


def ive_executable() -> Path:
	# Windowsのonedir版は専用フォルダ、macOSの単体版は本体と同じContents/MacOSに置く。
	if getattr(sys, "frozen", False):
		directory = Path(sys.executable).parent
		if sys.platform == "win32":
			return directory.parent / "ADAPT-IVE.exe"
		return directory / "ADAPT-IVE"
	if len(sys.argv) == 2:
		return Path(sys.argv[1]).resolve()
	raise ToolError("Pass the path to ADAPT-IVE when running server.py directly.")


def query_ive(*arguments: str, payload: dict[str, Any] | None = None) -> dict[str, Any]:
	# IVE自身に起動中のウィンドウを探させる。問い合わせのたびに現在の状態を取得する。
	ive = ive_executable()
	# YAML中の改行をJSONの文字列内に閉じ込め、1要求を標準入力の1行で渡す。
	request = None
	if payload is not None:
		request = (json.dumps(payload, ensure_ascii=False) + "\n").encode("utf-8")
	# 実行中はGUIでの描画確認とキャンセルを待つ。短い問い合わせの制限時間とは区別する。
	timeout = {"--run-workflow": None, "--control-view": None, "--inspect-view": 25}.get(arguments[0], 10)
	if payload and payload.get("operation") == "preview_calculation":
		timeout = None
	try:
		result = subprocess.run(
			[ive, *arguments], input=request, capture_output=True, timeout=timeout,
			creationflags=subprocess.CREATE_NO_WINDOW if sys.platform == "win32" else 0,
		)
	except OSError as error:
		raise ToolError("Cannot launch ADAPT-IVE. Check the installation.") from error
	except subprocess.TimeoutExpired as error:
		raise ToolError("ADAPT-IVE did not respond in time.") from error
	# 未起動などの既知の失敗は、利用者が対処できるようMCPの結果に理由を残す。
	if result.returncode:
		message = result.stderr.decode("utf-8", errors="replace").strip()
		raise ToolError(message or "Cannot query ADAPT-IVE.")
	return json.loads(result.stdout)


@server.tool(annotations=ToolAnnotations(read_only_hint=True, open_world_hint=False))
def get_development_guide(topic: Literal["reader", "workflow", "plot", "calculation", "usage", "expression"] = "reader") -> dict[str, Any]:
	"""Get the Reader SDK, Workflow, Plot, Calculation, GUI usage or OpenADAPT expression guide.

	Check the data and discuss the intended visualization and companion Workflow
	with the user. Use topic="workflow" before generating YAML or topic="plot"
	for Plot and Canvas settings, overlays and reading back data. For filtering,
	grouping or counting, read topic="expression" first. See list_expression_functions
	for names, argument counts and examples. Use exist(condition)
	to keep parents with matching children instead of enumerating row IDs.
	No GUI is needed.
	"""
	# 文書名は固定し、クライアントから渡された文字列をファイルパスに使わない。
	root = ive_executable().parent
	# .appでは実行コードと開発資料の配置先を分ける。
	resources = root.parent / "Resources" if sys.platform == "darwin" and root.name == "MacOS" else root
	sdk = resources / "SDK" / ("Reader" if topic == "reader" else "Workflow")
	document = {
		"calculation": "Calculation.md", "usage": "Usage.md", "expression": "Expression.md",
	}.get(topic, "DevelopmentGuide.md")
	try:
		guide = (sdk / document).read_text(encoding="utf-8")
	except (OSError, UnicodeError) as error:
		raise ToolError(f"Cannot read the guide in {sdk}. Install the complete IVE package.") from error

	if topic in ("calculation", "usage", "expression"):
		return {"topic": topic, "guide": guide}
	if topic in ("workflow", "plot"):
		# Plotの例は同じ手引きのReader・Extractを使う。本文は共通にし、設定例を該当ノードに絞る。
		nodes = query_ive("--workflow-spec")
		if topic == "plot":
			nodes = {name: nodes[name] for name in ("Plot", "Canvas")}
		return {
			"topic": topic,
			"sdk": str(sdk),
			"guide": guide,
			"nodes": nodes,
		}

	return {
		"topic": topic,
		"sdk": str(sdk),
		"include": str(sdk / "include"),
		"reference": str(sdk / "README.md"),
		"examples": str(sdk / "examples" / "reader-plugin"),
		"checker": str(root / ("ADAPT-IVE-ReaderCheck.exe" if sys.platform == "win32" else "ADAPT-IVE-ReaderCheck")),
		"guide": guide,
	}


@server.tool(annotations=ToolAnnotations(read_only_hint=True, open_world_hint=False))
def list_instances() -> dict[str, Any]:
	"""List running ADAPT-IVE windows in the current user data directory.

	Check user_resource_root if a window is missing. IVE and this server must
	resolve the same user data folder (local settings or IVE_USER_DATA_DIR). Match the window title PID to the returned
	pid. Use instance_id for follow-up calls. The first window is primary.
	"""
	return query_ive("--list-instances")


@server.tool(annotations=ToolAnnotations(read_only_hint=True, open_world_hint=False))
def describe_view(instance_id: str | None = None) -> dict[str, Any]:
	"""Read an ADAPT-IVE Workflow View and the number of selected objects.

	Use list_instances to choose an instance_id. Omit it only for a single window.
	Use the returned instance_id again to keep targeting the same window.
	Sources contain scenes (workflow runs), each with its actors. 'current' marks the
	focused tree item. Actor visibility and zero-based pages reflect the GUI.
	Use data_id with describe_data/read_rows, actor_id with read_actor_rows and
	scene_id with get_workflow, or scene_id and plots[].node with capture_plot
	and read_plot_data. IDs expire when the corresponding item is removed.
	"""
	# 指定した画面の終了後に他の画面へ切り替わらないよう、省略と空のIDを区別する。
	if instance_id is None:
		return query_ive("--describe-view")
	return query_ive("--describe-view", instance_id)


@server.tool(annotations=ToolAnnotations(read_only_hint=True, open_world_hint=False))
def validate_workflow(workflow_yaml: str) -> dict[str, Any]:
	"""Check a complete Workflow YAML string before running it. No GUI is needed.

	Checks the document, node settings, connections and cycles without loading
	Reader DLLs or data. Field names and data-dependent expressions require a run.
	When the original Tree suffices, filter it before Extract. Avoid building
	a full intermediate Tree just to name expressions or copy columns.
	"""
	return query_ive("--validate-workflow", payload={"workflow_yaml": workflow_yaml})


@server.tool(annotations=ToolAnnotations(read_only_hint=False, destructive_hint=False, idempotent_hint=False, open_world_hint=True))
def run_workflow(workflow_yaml: str, base_directory: str, instance_id: str | None = None) -> dict[str, Any]:
	"""Run a complete Workflow YAML string in IVE and return the new Scene, actors and plots.

	For hierarchical filters see get_development_guide("expression"). Prefer a
	reusable condition over fixed row IDs. Check its layer with validate_expression.
	Use only trusted Reader DLLs. The absolute base_directory resolves relative paths.
	Choose the window with list_instances. Omit instance_id only for a single window.
	Each call adds a Scene. Wait for any GUI confirmation. No YAML or Save output is
	written. If interrupted, check describe_view before trying again.
	"""
	# 空のIDも明示的な指定として渡す。指定画面を閉じた後に別の画面へ送らない。
	arguments = ["--run-workflow"]
	if instance_id is not None:
		arguments.append(instance_id)
	return query_ive(*arguments, payload={"workflow_yaml": workflow_yaml, "base_directory": base_directory})


def inspect_view(operation: str, instance_id: str | None, **params: Any) -> dict[str, Any]:
	# 操作名は各ツールで固定する。IDを省略した場合の多重起動の判定もIVE側で統一する。
	arguments = ["--inspect-view"]
	if instance_id is not None:
		arguments.append(instance_id)
	return query_ive(*arguments, payload={"operation": operation, **params})


@server.tool(annotations=ToolAnnotations(read_only_hint=True, open_world_hint=False))
def describe_data(data_id: str, instance_id: str | None = None, include_counts: bool = True) -> dict[str, Any]:
	"""Get a Tree's layers, fields, types, Reader information and immediate input Trees.

	Use an Actor or Source input data_id from describe_view. Layer -1 is the top
	element. Set include_counts=false to skip scanning parent rows of large Trees.
	"""
	return inspect_view("describe_data", instance_id, data_id=data_id, include_counts=include_counts)


@server.tool(annotations=ToolAnnotations(read_only_hint=True, open_world_hint=False))
def list_expression_functions(
	category: Literal["all", "regular", "layer", "field", "container", "join", "operator"] = "all",
) -> dict[str, Any]:
	"""List built-in OpenADAPT expression names and accepted argument counts in this IVE build.

	No running window is required. Use category="layer" for aggregation and row
	selection. Results are grouped by category and name. Each arities array lists
	accepted argument counts. Descriptions and examples are optional. Examples
	use a numeric field named value at layer 1. Field methods use field.method(...).
	Layer functions are listed by base name. See get_development_guide("expression")
	for usage. Verify types and result layers on your Tree with validate_expression.
	"""
	# サーバー側には関数表を複製せず、同梱されている本体が使うパーサーの登録内容を返す。
	catalog = query_ive("--expression-spec")
	if category == "all":
		return catalog
	return {category: catalog[category]}


@server.tool(annotations=ToolAnnotations(read_only_hint=True, open_world_hint=False))
def validate_expression(data_id: str, expression: str, instance_id: str | None = None) -> dict[str, Any]:
	"""Parse one OpenADAPT expression on a loaded Tree. Return its type, layer and numeric flag.

	Use describe_data on the Tree used by the expression. See list_expression_functions
	for supported names and argument counts, and get_development_guide("expression")
	for exist, count_if and other layer functions. A child condition at layer 1
	becomes a parent condition at layer 0 with exist(...). Layer -1 is the whole Tree.
	No rows are evaluated. Supply resolved expressions without Workflow variables,
	Join ranks or Calculation-specific inputs. Filter and Find require numeric results.
	"""
	return inspect_view("validate_expression", instance_id, data_id=data_id, expression=expression)


@server.tool(annotations=ToolAnnotations(read_only_hint=True, open_world_hint=False))
def read_rows(data_id: str, parent: list[int] | None = None, offset: int = 0, limit: int = 20,
		fields: list[str] | None = None, instance_id: str | None = None) -> dict[str, Any]:
	"""Read a parent and up to 100 of its child rows, without changing the GUI.

	Omit parent for the top element and layer 0. Pass a returned zero-based bpos
	as parent to descend. Optional fields select columns of children. Follow
	next_offset to continue. Values NaN, Infinity and -Infinity are strings.
	"""
	return inspect_view("read_rows", instance_id, data_id=data_id, parent=parent or [], offset=offset,
		limit=limit, fields=fields or [])


@server.tool(annotations=ToolAnnotations(read_only_hint=True, open_world_hint=False))
def read_actor_rows(actor_id: str, offset: int = 0, limit: int = 20, fields: list[str] | None = None,
		instance_id: str | None = None) -> dict[str, Any]:
	"""Read up to 100 current-page rows in Actor pick order, after sorting and exclusions.

	Returns data_id and bpos for trace_row. For volumes use read_rows instead.
	"""
	return inspect_view("read_actor_rows", instance_id, actor_id=actor_id, offset=offset, limit=limit, fields=fields or [])


@server.tool(annotations=ToolAnnotations(read_only_hint=True, open_world_hint=False))
def read_selection(instance_id: str | None = None, offset: int = 0, limit: int = 20) -> dict[str, Any]:
	"""Read the user's current selections in selection order, up to 100 per call."""
	return inspect_view("read_selection", instance_id, offset=offset, limit=limit)


@server.tool(annotations=ToolAnnotations(read_only_hint=True, open_world_hint=False))
def trace_row(data_id: str, bpos: list[int], instance_id: str | None = None) -> dict[str, Any]:
	"""Trace one row through intermediate Extracts and Joins to the Reader inputs.

	rows[0] is the requested row. Each row's inputs are zero-based indexes into
	rows in input rank order. An empty inputs list marks an original input.
	"""
	return inspect_view("trace_row", instance_id, data_id=data_id, bpos=bpos)


@server.tool(annotations=ToolAnnotations(read_only_hint=True, open_world_hint=False))
def get_workflow(scene_id: str, instance_id: str | None = None) -> dict[str, Any]:
	"""Read the Workflow YAML and base directory used to produce a Scene, without saving.

	Use the scene_id from run_workflow or describe_view. Later GUI edits to
	Actor properties are not part of this definition.
	"""
	return inspect_view("get_workflow", instance_id, scene_id=scene_id)


@server.tool(annotations=ToolAnnotations(read_only_hint=True, open_world_hint=False))
def capture_view(instance_id: str | None = None) -> CallToolResult:
	"""Capture the current IVE rendering area as a PNG image, without writing a file.

	Shows the entire current view, including other visible Actors and highlights.
	Use after run_workflow to check framing, visibility and the rendered result.
	"""
	return image_result(inspect_view("capture_view", instance_id))


def image_result(result: dict[str, Any]) -> CallToolResult:
	# 画像はMCPの画像ブロックへ直接渡し、本文や構造化データにBase64を重複させない。
	image = ImageContent(type="image", mime_type="image/png", data=result.pop("png"))
	return CallToolResult(content=[image], structured_content=result)


@server.tool(annotations=ToolAnnotations(read_only_hint=True, open_world_hint=False))
def capture_plot(scene_id: str, node: str, instance_id: str | None = None) -> CallToolResult:
	"""Get a full-resolution Plot or Canvas PNG and axis ranges without changing tabs.

	Use a scene_id and a plots[].node from run_workflow or describe_view.
	For an overlay, use the Canvas node, not an individual series.
	"""
	return image_result(inspect_view("capture_plot", instance_id, scene_id=scene_id, node=node))


@server.tool(annotations=ToolAnnotations(read_only_hint=True, open_world_hint=False))
def read_plot_data(scene_id: str, node: str, series: str | None = None, offset: int = 0, limit: int = 20,
				   instance_id: str | None = None) -> dict[str, Any]:
	"""Read Plot View data, up to 100 rows per call. Follow next_offset for more.

	Use plots[].node from describe_view. For overlays specify series by its
	Plot node ID in plots[].series. Points include input bpos for trace_row
	with the returned data_id. Histograms return bins, counts and optional
	y_low/y_high. Histogram2D returns cell bounds, centers and counts
	(X varies fastest). Heatmap returns x, y, z and bpos in input order.
	Vectors add delta_x and delta_y. FilledCurves add y_below unless closed.
	Labels include the displayed label string.
	"""
	return inspect_view("read_plot_data", instance_id, scene_id=scene_id, node=node, series=series,
						offset=offset, limit=limit)


def control_view(operation: str, instance_id: str | None, **params: Any) -> dict[str, Any]:
	# 読取専用の問い合わせに操作名が混入しても、GUIを変更する経路には到達させない。
	arguments = ["--control-view"]
	if instance_id is not None:
		arguments.append(instance_id)
	return query_ive(*arguments, payload={"operation": operation, **params})


@server.tool(annotations=ToolAnnotations(read_only_hint=True, open_world_hint=False))
def list_workflows(instance_id: str | None = None) -> dict[str, Any]:
	"""List saved Workflows available to this window, including user files."""
	return inspect_view("list_workflows", instance_id)


@server.tool(annotations=ToolAnnotations(read_only_hint=True, open_world_hint=False))
def get_saved_workflow(workflow_id: str, instance_id: str | None = None) -> dict[str, Any]:
	"""Read a saved Workflow and its base_directory by ID from list_workflows."""
	return inspect_view("get_saved_workflow", instance_id, workflow_id=workflow_id)


@server.tool(annotations=ToolAnnotations(read_only_hint=False, destructive_hint=False, idempotent_hint=True, open_world_hint=False))
def set_page(actor_id: str, page: int, instance_id: str | None = None) -> dict[str, Any]:
	"""Activate an Actor and go to a zero-based page. A page change clears selection.

	Use page_count from describe_view. Actors linked by a Scene node follow
	the GUI's page synchronization. Check returned pages before picking rows.
	"""
	return control_view("set_page", instance_id, actor_id=actor_id, page=page)


@server.tool(annotations=ToolAnnotations(read_only_hint=False, destructive_hint=False, idempotent_hint=False, open_world_hint=False))
def pick_row(actor_id: str, bpos: list[int], instance_id: str | None = None,
			 append: bool = False, relation_layer: int = -1) -> dict[str, Any]:
	"""Pick one drawn row on the current page using bpos from read_actor_rows.

	By default replace selection. append=true is Ctrl-click (toggle), so do not
	retry blindly. A nonnegative relation_layer adds related rows from that
	branch. Linked Actors can add selections. Verify order with read_selection.
	"""
	return control_view("pick_row", instance_id, actor_id=actor_id, bpos=bpos, append=append, relation_layer=relation_layer)


@server.tool(annotations=ToolAnnotations(read_only_hint=False, destructive_hint=False, idempotent_hint=True, open_world_hint=False))
def clear_selection(instance_id: str | None = None) -> dict[str, Any]:
	"""Deselect all objects in the specified window, like Escape."""
	return control_view("clear_selection", instance_id)


@server.tool(annotations=ToolAnnotations(read_only_hint=False, destructive_hint=False, idempotent_hint=False, open_world_hint=False))
def find_rows(actor_id: str, expression: str, instance_id: str | None = None, data_id: str | None = None,
			  all_matches: bool = False, after: list[int] | None = None, advance_layer: int = -1,
			  focus: bool = True, backward: bool = False) -> dict[str, Any]:
	"""Find and select across pages. This changes selection and can move the camera.

	Matches count drawn rows, not distinct parents. For hierarchical conditions
	see get_development_guide("expression") and check the layer with validate_expression.
	Use a numeric OpenADAPT condition on the drawing Tree, or supply an input
	data_id. Use first_bpos as after for the next match, or use the same
	after with backward=true for the previous match. Without after, backward
	starts at the end. advance_layer skips the rest of the current branch.
	At either boundary, continuing keeps the selection and does not wrap.
	all_matches=true selects every match and returns the total match_count.
	Use read_selection for values. Initial searches without hits deselect.
	The user can press Ctrl+F in IVE to inspect the condition and continue
	with Find next or Find previous. After Find all these start at the first
	or last individual match respectively. Do not combine backward and all_matches.
	Keep the same Actor active when handing the search back to the user.
	"""
	params: dict[str, Any] = {"actor_id": actor_id, "expression": expression, "all_matches": all_matches,
							  "advance_layer": advance_layer, "focus": focus, "backward": backward}
	if data_id is not None:
		params["data_id"] = data_id
	if after is not None:
		params["after"] = after
	return control_view("find_rows", instance_id, **params)


@server.tool(annotations=ToolAnnotations(read_only_hint=False, destructive_hint=False, idempotent_hint=True, open_world_hint=False))
def set_visibility(item_id: str, visible: bool, instance_id: str | None = None) -> dict[str, Any]:
	"""Set a Source, Scene or Actor checkbox by ID. Hidden parents stay hidden.

	Compare checked and visible in the result. Hiding a picked Actor can
	clear selection. Use capture_view to verify the effect.
	"""
	return control_view("set_visibility", instance_id, item_id=item_id, visible=visible)


@server.tool(annotations=ToolAnnotations(read_only_hint=False, destructive_hint=False, idempotent_hint=True, open_world_hint=False))
def focus_view(scope: Literal["actor", "scene", "selection"], actor_id: str | None = None,
			   instance_id: str | None = None) -> dict[str, Any]:
	"""Center on an Actor, its Scene, or one visible selected row.

	Specify actor_id for actor or scene. Activating a different Actor clears
	selection. For selection omit actor_id and select exactly one row first.
	"""
	return control_view("focus_view", instance_id, actor_id=actor_id, scope=scope)


@server.tool(annotations=ToolAnnotations(read_only_hint=True, open_world_hint=False))
def list_calculations(instance_id: str | None = None) -> dict[str, Any]:
	"""List saved Calculation presets and whether GUI selection rules match."""
	return inspect_view("list_calculations", instance_id)


@server.tool(annotations=ToolAnnotations(read_only_hint=True, open_world_hint=False))
def get_calculation(calculation_id: str, instance_id: str | None = None) -> dict[str, Any]:
	"""Read saved Calculation YAML from list_calculations for editing or preview."""
	return inspect_view("get_calculation", instance_id, calculation_id=calculation_id)


@server.tool(annotations=ToolAnnotations(read_only_hint=True, open_world_hint=False))
def validate_calculation(calculation_yaml: str) -> dict[str, Any]:
	"""Validate the Calculation structure without a window. See get_development_guide('calculation').

	Use preview_calculation to check expressions against selected objects.
	"""
	return query_ive("--validate-calculation", payload={"calculation_yaml": calculation_yaml})


def calculation_request(calculation_yaml: str, extract_ids: list[str | None] | None) -> dict[str, Any]:
	params: dict[str, Any] = {"calculation_yaml": calculation_yaml}
	if extract_ids is not None:
		params["extract_ids"] = extract_ids
	return params


@server.tool(annotations=ToolAnnotations(read_only_hint=True, open_world_hint=False))
def preview_calculation(calculation_yaml: str, instance_id: str | None = None, extract_ids: list[str | None] | None = None,
						offset: int = 0, limit: int = 20) -> dict[str, Any]:
	"""Evaluate on the current selection without actions, history updates or saving.

	Uses original inputs by default. To use Extract fields instead, provide
	one Extract data_id or null per object in read_selection order. Results
	are arrays in expression order. Limit 1..100. Each call evaluates again.
	"""
	return inspect_view("preview_calculation", instance_id, offset=offset, limit=limit,
						**calculation_request(calculation_yaml, extract_ids))


@server.tool(annotations=ToolAnnotations(read_only_hint=False, destructive_hint=True, idempotent_hint=False, open_world_hint=True))
def run_calculation(calculation_yaml: str, instance_id: str | None = None,
					extract_ids: list[str | None] | None = None) -> dict[str, Any]:
	"""Run a Calculation and its GUI actions, recording the last successful run.

	Review YAML and selection first. Actions can overwrite the clipboard,
	write text, create anchors or run drawings with GUI prompts. No preset
	file is saved. Returns up to 100 rows. For values only, or more rows, use
	preview_calculation. Do not repeat actions just to read another page.
	"""
	return control_view("run_calculation", instance_id, limit=100, **calculation_request(calculation_yaml, extract_ids))


if __name__ == "__main__":
	# 標準出力はMCPの通信専用。診断メッセージは標準エラー出力へ送る。
	server.run(transport="stdio")
