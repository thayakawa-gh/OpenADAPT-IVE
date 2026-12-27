# ADAPT-IVE

**English** · [日本語](README.ja.md)　|　**Overview** · [Build](docs/build.md) · [Demos](docs/demos.md) · [Basic usage](docs/usage.md)

ADAPT-IVE is a desktop application for exploring hierarchical data in 3D.
Select a segment of a particle track to inspect the particle and the collision it came from, or step through a day of flights while keeping the full routes in view.

For your own data, we recommend creating Readers and Workflows with an AI assistant. Give the assistant a sample file and describe what you want to see. Through the bundled **MCP server**, it can consult the Reader SDK, run a Workflow in ADAPT-IVE, and trace a displayed object back to the input data.

[**Try the demos**](docs/demos.md) · [Connect an AI assistant](docs/usage.md#mcp-server) · [Releases](https://github.com/thayakawa-gh/OpenADAPT-IVE/releases)

<img src="examples/japan-earthquakes/JapanEarthquakes.png" width="560" alt="Earthquake locations around Japan. A band of shallow earthquakes follows the Pacific coast, with deeper events farther inland.">

*Earthquakes around Japan, 2010–2024. Larger spheres indicate greater magnitudes. Colors range from red for shallow events to blue for deep ones. Data from [USGS ComCat](https://doi.org/10.5066/F7MS3QZH) and [Natural Earth](https://www.naturalearthdata.com/).*

## How it works

A **Reader** loads a file into an [OpenADAPT](https://github.com/thayakawa-gh/OpenADAPT) data tree (`DTree`). A **Workflow** specifies which rows to keep, which values to calculate, and how to draw them. You can edit the Workflow visually and save it as YAML.

In the flight demo, each flight has a series of track segments. Filter by departure airport once at the flight level to keep all the segments for the matching flights. You can then compare the new view with the original.

You can also plot the same data as a scatter plot or histogram. These 2D plots use Gnuplot. All three demos run without it.

## Where to start

- [Demos](docs/demos.md) — Install the earthquake, flight, and particle collision examples.
- [Basic usage](docs/usage.md) — Navigate a scene, inspect a record, and compare filters.
- [Build](docs/build.md) — Build the application or just the demos. For a new file format, see the [Reader SDK](PluginSDK/README.md).

The application is released under the [MIT License](LICENSE). The [demo datasets](docs/demos.md#data-sources) have separate terms.
