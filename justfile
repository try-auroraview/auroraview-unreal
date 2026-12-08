set shell := ["sh", "-cu"]
set windows-shell := ["powershell.exe", "-NoLogo", "-Command"]

default:
    @vx just@1.59.0 --list

sdk-check python_version="3.11.15" *ARGS:
    vx uv run --no-project --python "{{python_version}}" --with build==1.2.2 --with setuptools==80.9.0 --with wheel==0.45.1 python scripts/check_sdk.py --expected-python "{{python_version}}" {{ARGS}}
