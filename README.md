# AuroraView Unreal

Native AuroraView integration for Win64 **Unreal Editor and packaged games**: show web tools inside Unreal, call external Python, and control loaded Unreal objects through native tools.

For trusted Editor integrations, the packaged dock API mounts verified
JavaScript, CSS and image bytes into a dock-owned asset route. Use
`UAuroraViewDockLibrary::OpenPackagedDock` with the required per-view methods and
retain the handler until the dock closes. The document reads its mount URL
from `window.auroraviewAssetBaseUrl`. The dock has its own method allowlist; its
native host resolves any session and tool authorization independently.
Consumers can query `GetPackagedDockMessageLimit` before advertising attachment
support. Packaged docks accept up to 2 MiB of UTF-8 JSON per call, subject to the
session's queued byte and message limits.

## Run the visible demo

Clone this repository, use Python 3.9+ and an installed Unreal engine with its supported Visual Studio/Windows SDK, then run from the checkout:

```powershell
python scripts/run_demo.py --engine-root "C:\Program Files\Epic Games\UE_5.7" --mode editor --output "C:\AuroraViewDemo\Editor"
```

Use a fresh output directory outside the checkout and engine. The launcher builds the plugin and a sample project, opens a real Unreal scene with two colored cubes, and starts an AuroraView dashboard connected to an external Python tool provider. Use the dashboard to inspect the actual host, run Python `6 × 7`, lift/reset a cube, and verify a browser → Python → browser event round trip. Native state readback reports the scene change.

For a cooked Development game, change `--mode editor` to `--mode game` and choose a new output directory. Keep the launcher running while using its Python tools. Press Ctrl+C for a graceful shutdown.

See the [complete demo guide](docs/live-demo.md) for packaged offline launches, safe output reuse, expected results and actual validation evidence. The [demo architecture](docs/demo-architecture.md) explains how to replace the sample scene and tools.

## Integrate your tools

The Win64 build matrix covers **4.18, 4.26, 5.5, 5.7, 5.8 and 5.9**. Each version needs separate build, runtime and rendered browser results. The integration reuses Unreal's WebBrowser and CEF. DCC Buddy's native MCP and Canvas tools have their own availability checks.

The Runtime module owns WebBrowser/CEF views, the unchanged AuroraView Core `call` / `invoke` / result / event bridge, GameThread dispatch and optional authenticated loopback communication. The Editor module adds native docking, inspector and drag/drop integrations. Existing per-view C++ APIs remain available through the Editor facade.

### Shared frontend SDK

Every owned document receives the public `@auroraview/sdk` browser build before
the application fragment. Use `window.AuroraViewSDK.createAuroraView()` in static
HTML, or import `createAuroraView` from `@auroraview/sdk` in an existing frontend.
Both use the same client and event emitter per document.
Use the version in `Resources/sdk/manifest.json` for bundled frontends. Frontend
fragments remain self-contained and must obey the host's existing content policy.

```javascript
var client = window.AuroraViewSDK.createAuroraView();
var selection = client.signal('showcase.state');
selection.connect(function (state) { console.log(state); });
client.whenReady().then(function () { return client.call('showcase.subscribe', {}); });
window.addEventListener('beforeunload', function () { selection.disconnect(); });
```

The bundled SDK is pinned with its source revision, version, hashes and MIT
notice in `Resources/sdk/manifest.json`. Check out the matching `sdk-vVERSION` tag
from [auroraview-web-sdk](https://github.com/try-auroraview/auroraview-web-sdk)
and run `vx just web-sdk-sync /path/to/auroraview-web-sdk /path/to/esbuild-0.27.2`.
The sync builds the browser client and injection scripts together. This updates
the public SDK, pinned Core and reproducible UE4 derivatives together.
UE contains only the native transport;
RPC state, bounded readiness and owned signals stay in the shared SDK/Core.
The browser artifact targets Chromium59; application/framework compatibility
and actual CEF rendering still require their own host verification.

External Python scripts can register tools, receive browser calls, call native Unreal tools and exchange events in both Editor and games. No embedded Python dependency is needed. Where the engine provides and enables PythonScriptPlugin, Editor additionally offers `unreal.python.execute`. UE 4.18 and packaged games use external Python and native/project tools.

For the consolidated tool contracts, build a wheel with `vx uv build --wheel`
from the [pinned auroraview-mcp source](https://github.com/try-auroraview/auroraview-mcp/tree/1a409fae4c3033d9e099a519fad580528d684505).
Record its SHA-256 and run `vx just test-core-source PATH_TO_WHEEL` here. This
tests the new package with DCC Buddy Core 0.22.7 in a separate environment.
The older PyPI server shares its name but has a different API. The existing
`[dcc-mcp]` extra retains the published preview for current installations.

For a repeatable tool check, install `./python[dcc-mcp]` and add `--shared-tools --validate-tools --validation-timeout 30` to the demo command. The launcher borrows the existing public ToolSession, checks the native scene state before and after a reversible change, verifies socket calls and event callbacks, and saves `tool-validation.json` in the session directory. Run it separately with `--mode editor` and `--mode game`; each receipt identifies its actual host and source. Tool validation does not certify rendered UI or Shipping runtime behavior.

```python
from auroraview_unreal import Client

with Client(port=18770, token=token, expected_pid=pid,
            expected_engine="5.7.", expected_context="game") as host:
    host.bind_call("tools.multiply", lambda a, b: a * b)
    print(host.call("unreal.engine.info"))
    host.emit("tools:status", {"ready": True})
```

Install the stdlib-only client with `uv pip install ./python`, or use `PYTHONPATH=python`. See [Python and native tools](docs/python-tools.md) and [the script example](examples/python_tools.py).

Start an owned host with `-AuroraViewHostPort=<port> -AuroraViewHostToken=<32+ character token>`. Native reflection, console execution and shutdown additionally require `-AuroraViewAllowControl`. Keep tokens private; the listener binds only `127.0.0.1`. The plugin must be enabled in the target Editor project or compiled into the game.

The shared control surface discovers loaded worlds, actors, objects, properties and reflected UFunctions. Project tools extend it with nonblocking operations and explicit application semantics. Editor APIs, latent UFunctions and arbitrary native functions do not become Runtime APIs automatically.

## Build and validate

[Local builds and CI](docs/building.md) use the same scripts. A complete validation has independent gates:

1. Portable C++, JavaScript and Python contracts: `pwsh -File scripts/check.ps1` or `bash scripts/check.sh`.
2. Actual UHT/UBT Editor and Development/Shipping Game compilation plus package integrity: `scripts/build_plugin.py`.
3. Nine real graphical Editor Automation tests: `scripts/validate_editor.ps1`.
4. Actual BuildCookRun, staged Game identity, native reflection, external Python tools, events and normal process exit: `scripts/validate_game.ps1`.

The Game validator runs headlessly with NullRHI, except UE 5.5 uses offscreen D3D11 to avoid an engine Nanite shutdown fault. Rendered Game CEF acceptance is a separate gate. Manual docking/drag destination behavior also remains separate. See [version policy](docs/version-validation.md), [architecture](docs/architecture.md), [acceptance history](docs/acceptance.md) and [native showcase](docs/native-showcase.md).

The independent external Python SDK has its own gate: `vx just@1.59.0 sdk-check`.
It builds a wheel from the sdist, audits the package and MIT notice, and runs the
same loopback Sync/RPC, Signal/event, bounded-worker and shutdown contracts from
both source and a fresh isolated wheel installation. The base installation has no
third-party dependencies. CI runs this gate on Windows and Linux with Python
3.9, 3.11 and 3.13. These peer-based tests do not prove Unreal GameThread delivery,
CEF rendering, or Editor/Runtime compilation; the native gates above remain required.

The AuroraView Core assets are byte-for-byte copies of the shared source revision recorded in `ThirdParty/AuroraViewCore/manifest.json`, with MIT notice and SHA-256 hashes. UE4's Chromium 59 uses reproducibly generated legacy bundles; UE5 uses the original assets. The engine supplies its own CEF binaries. DLLs cannot be shared across engine minors, BuildIds or architectures. Dynamic module reload remains disabled.

[Upstream integration and splitting](docs/upstream-integration.md) records the existing AuroraView contract/adapter extraction and the remaining concrete factory and UE integration work. This repository keeps Unreal lifecycle, native widgets, thread affinity and packaging in the Unreal adapter.
