# Basic usage

**English** · [日本語](usage.ja.md)　|　[Overview](../README.md) · [Build](build.md) · [Demos](demos.md) · **Basic usage**

[Using AI](#mcp-server) · [Controls](#move-around-the-scene) · [Find an earthquake](#find-the-2011-tohoku-earthquake) · [Compare filters](#compare-two-filters) · [Edit and export](#edit-or-share-the-result)

## MCP server

The bundled Model Context Protocol (MCP) server connects an AI assistant to ADAPT-IVE. Describe what you want to see and the assistant can create a Workflow, run it, and display the result in your window. You can also select a point or line and ask the assistant to look up the original values.

### Connect an AI assistant

Use an AI client that can launch a local MCP server. The distributed application includes the Python runtime.

1. Add a server in the client's MCP settings. Give it a name such as `openadapt-ive`, choose `stdio` as the transport, and leave the arguments empty.
2. Set `command` to the absolute path of the server executable. Adjust the example below to your installation. Keep the server in its original location relative to the application and let the client launch it.
3. Start ADAPT-IVE from the same package. Ask the assistant “Use ADAPT-IVE's `list_instances` to find my window and `list_workflows` to show the available Workflows.” If several windows are open, specify the window title.

| OS | Example command |
| --- | --- |
| Windows | `C:\Tools\ADAPT-IVE\ADAPT-IVE-MCP\ADAPT-IVE-MCP.exe` |
| macOS | `/Applications/ADAPT-IVE.app/Contents/MacOS/ADAPT-IVE-MCP` |

If the assistant cannot find your window, compare `user_resource_root` from `list_instances` with **Current location** under **Tools → Settings → User data location…** in the application.

Tool results can include data rows, file paths, and screenshots. Check how your client and AI service handle these results before using private data.

### Create and run a Workflow

Try [filtering the earthquake demo](demos.md#try-it-with-ai) first. To adapt an existing Workflow, give the assistant its name, the conditions to change, and the result you want to check. The assistant can then follow these steps.

1. Use `get_saved_workflow` to read the YAML and the base directory for relative paths. Consult `get_development_guide` for Workflow and expression syntax matching the installed version. For a new Workflow, specify the input file and Reader to use.
2. Check the edited YAML structure with `validate_workflow`. Use `validate_expression` separately to test an expression against loaded data.
3. Call `run_workflow` with the original base directory. The drawing appears in a new scene. Use `read_actor_rows` to inspect the rows drawn and `trace_row` to trace one back to the input.

If ADAPT-IVE asks you to confirm a drawing, respond in the application. Running a Workflow does not save the YAML. To keep it, select the scene, choose **Workflow → Edit source workflow…**, and save it in the editor.

### Create a Reader for a new format

Provide a sample file, field descriptions, units, parent-child relationships, and the view you want. For a CSV of points along particle tracks, you could ask the following.

> My CSV has one point per row with columns `event_id,track_id,x_mm,y_mm,z_mm`. Connect consecutive points in file order within each event and track ID pair. Show one event per page with coordinates in mm. Use the bundled SDK to write and build a Reader. Use ReaderCheck to compare the event count and the coordinates of the first track with the CSV. Then create and run a Workflow and show the first page.

The MCP tool `get_development_guide("reader")` locates the SDK, examples, and `ADAPT-IVE-ReaderCheck` utility. To write and build the plugin, use an assistant that can edit files and run local commands, with a C++20 compiler targeting the same CPU as the application. You do not need to rebuild ADAPT-IVE.

To reuse the files, put the Reader (DLL or dylib) in `plugins/readers/` and the Workflow (YAML) in `workflows/` under the [user data folder](demos.md#install-the-demos). To choose a new input file each time, set `EditOnOpen: true` on the Workflow's `FilePath` node.

Readers run native code, so load only plugins you trust. See the development guides for [Readers](../PluginSDK/DevelopmentGuide.md) and [Workflows](../IVE/Workflow/DevelopmentGuide.md) (in Japanese).

## Move around the scene

Open [the earthquake demo](demos.md) from **File → Open → Earthquakes around Japan (2010-2024)**. The steps below use the default controls.

| Action | Control |
| --- | --- |
| Rotate | Drag with the left mouse button |
| Pan | Shift + left drag |
| Zoom | Scroll the wheel |
| Bring everything back into view | **Camera → Fit all** or **Home** |
| Select one object | Left-click |
| Add or remove an object from the selection | Ctrl + left-click |
| Clear the selection | **Esc** |
| Switch pages in a time series or event display | Select a paged drawing, then use the arrows beside **Page** or **PgUp** / **PgDn** |

For custom bindings, see **Tools → Settings → Mouse bindings…** and **Keyboard shortcuts…**.

## Find the 2011 Tohoku earthquake

1. In **Workflow View**, expand the earthquake result and select **Hypocenters**. Each sphere represents one earthquake.
2. Open **Actor → Find…**, enter `magnitude >= 9.0` in **Condition**, and click **Find next**.
3. Look in **Raw Value View** while the search is open. The matching event occurred on 11 March 2011 at 05:46 UTC, with magnitude **9.1** and depth **29 km**. The drop-down lets you switch between the input and the values computed for drawing.
4. Close the search and choose **Camera → Fit all**. Click a different sphere to inspect it. Double-click a value to see the full text.

## Compare two filters

**Workflow View** groups runs by input (**Source**). Each run creates a **Scene**. An **Actor** is one drawing in that scene, such as the coastline or the set of earthquake locations.

1. Select the **Scene** row marked `[run …]` so the rerun includes both the coastline and the earthquakes.
2. Choose **Workflow → Rerun with conditions…**, select **Deep earthquakes**, and click **OK**.
3. Toggle the eye icons to view one scene at a time. The new scene shows only earthquakes at least 100 km deep. The original scene still contains all 11,200 events.

## Edit or share the result

Select a scene and choose **Workflow → Edit source workflow…**. In this demo, `Select` filters earthquakes, `Symbols` calculates the diameter and color of each sphere, and `Hypocenters` draws them. Choose **Run** to see the result of an edit.

- **Tools → Calculate / output selection…** evaluates expressions on the selected rows.
- **File → Export view → Save screenshot…** saves the current view as a PNG.
- **Workflow → New workflow…** opens an empty editor. For a starting point, see the [earthquake workflow](../examples/japan-earthquakes/Japan.yaml) and the [Reader example](../examples/reader-plugin/Reader.cpp).
