set shell := ["sh", "-cu"]
set windows-shell := ["powershell.exe", "-NoLogo", "-Command"]

default:
    @vx just@1.59.0 --list

sdk-check $UV_PYTHON="3.11.15" *ARGS:
    vx uv run --no-project --with build==1.2.2 --with setuptools==80.9.0 --with wheel==0.45.1 python scripts/check_sdk.py --expected-python "{{UV_PYTHON}}" {{ARGS}}

web-sdk-sync source esbuild="":
    vx uv run --no-project python scripts/sync_web_sdk.py --sdk-root "{{source}}" --esbuild "{{esbuild}}"

web-sdk-check:
    vx uv run --no-project python scripts/sync_web_sdk.py

web-sdk-test: web-sdk-check
    vx node@22 --test tests/bridge.test.cjs tests/native_showcase_ui.test.cjs tests/live_demo_ui.test.cjs

# A developer-supplied shared contract wheel, isolated from the pinned preview.
test-core-source wheel:
    vx uv run --no-project --python 3.11 --with "{{wheel}}" --with dcc-mcp-core==0.22.7 -m unittest discover -s tests -p "shared*_test.py" -v
