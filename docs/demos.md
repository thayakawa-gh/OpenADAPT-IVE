# Demos

**English** · [日本語](demos.ja.md)　|　[Overview](../README.md) · [Build](build.md) · **Demos** · [Basic usage](usage.md)

The demo package contains three Readers, their data and workflows, and a calculation preset for the CMS example. You can run all three demos without downloading additional data.

## Install the demos

1. Choose the application and demo archives for the **same version, OS, and CPU**. Check [Releases](https://github.com/thayakawa-gh/OpenADAPT-IVE/releases) for available downloads. If the demo ZIP is missing, you can [build just the demos](build.md).
2. Extract the application ZIP and start `ADAPT-IVE.exe` on Windows or `ADAPT-IVE.app` on macOS.
3. Choose **Tools → Settings → User data location…**. Click **Open** next to **Current location**. Leave the location unchanged and close the application.
4. Extract the demo ZIP. Copy its contents into the folder you just opened, merging the matching folders. Keep any unrelated files.
5. Restart ADAPT-IVE. Ask your assistant to run a Workflow as shown below, or choose one from **File → Open**. Each demo opens its own data files automatically.

| Target | Demo archive |
| --- | --- |
| Windows x64 | `ADAPT-IVE-Demos-<version>-Windows-x64.zip` |
| macOS, Apple silicon | `ADAPT-IVE-Demos-<version>-macOS-arm64.zip` |
| macOS, Intel | `ADAPT-IVE-Demos-<version>-macOS-x86_64.zip` |

If the menu is empty, check that `workflows/Japan.yaml` is directly under **Current location**, with no extra ZIP folder in between. Keep the TSV files beside their YAML files. If a Reader is missing, check `plugins/readers` for the matching DLL or dylib.

## Try it with AI

[Connect an AI assistant](usage.md#mcp-server) and leave ADAPT-IVE open. Try asking for a new view in your own words.

> Use the saved earthquake demo (`japan_earthquakes`) to show only earthquakes at least 100 km deep with magnitude 6 or greater in a new scene. Keep the coastline and leave the original YAML unchanged. Count the earthquakes and trace one back to its input row to check its depth and magnitude.

The filter in `Select` should be `depth_km >= 100 && magnitude >= 6.0`. With the demo data, **Hypocenters** should contain **31 earthquakes**. If the original scene is still visible, hide it with its eye icon in **Workflow View**.

## What to try

To try a preset, select the `[run …]` row in **Workflow View**, choose **Workflow → Rerun with conditions…**, select the preset, and click **OK**. If the results overlap, hide the original with its eye icon.

### Earthquakes around Japan (2010-2024)

Rotate the view until you see the islands from the side. The spheres show 11,200 earthquakes of magnitude 4.5 or greater. Compare the red and blue bands with the coastline. Try the **Deep earthquakes** preset to keep only events at least 100 km deep.

### Domestic flights in Germany (2025-10-08)

Select **Aircraft** and advance one page. The arrows move by one minute while the routes stay visible. The first page shows 07:00 UTC. The 1,440 pages wrap from 23:59 to 00:00 of the same day. Positions are interpolated and altitude is exaggerated fourfold. Try **From Munich** to filter the 418 flights by departure airport.

### CMS - Four-lepton Higgs candidates (2011-2012)

Step through three collision events. Pink tracks mark muons and green tracks mark electrons and positrons. The number at the top is the invariant mass of all four leptons.

On the third event, select the two pink tracks using [multiple selection](usage.md#move-around-the-scene). Right-click and choose **CMS - Dilepton mass**. The **Output** panel should show about **75.79 GeV** for this pair. The four-lepton mass is **127.05 GeV**.

## Data sources

- [USGS ComCat](https://doi.org/10.5066/F7MS3QZH) for earthquake locations and magnitudes. [Natural Earth](https://www.naturalearthdata.com/) for coastlines and borders.
- Flight tracks from [ADSB.lol, its feeders and partners](https://github.com/adsblol/globe_history_2025/releases/tag/v2025.10.08-planes-readsb-prod-0). The derived [Germany.tsv](../examples/germany-flights/Germany.tsv) database is available under [ODbL 1.0](https://opendatacommons.org/licenses/odbl/1-0/). Airport locations come from [OurAirports](https://ourairports.com/data/).
- Thomas McCauley (2014), [Higgs candidate events for use in education and outreach](https://doi.org/10.7483/OPENDATA.CMS.N9MJ.QEEC), CERN Open Data Portal, CC0 1.0. Neither CMS nor CERN endorses this visualization.

[Continue to basic usage](usage.md)
