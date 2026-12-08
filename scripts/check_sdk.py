"""Build and exercise the independent Python SDK without an Unreal install."""

import argparse
import ast
import hashlib
import json
import os
import subprocess
import sys
import tarfile
import tempfile
import venv
import zipfile
from email import message_from_bytes
from pathlib import Path, PurePosixPath

ROOT = Path(__file__).resolve().parents[1]
PACKAGE = ROOT / "python" / "auroraview_unreal"


def run(*command, **kwargs):
    subprocess.run(command, check=True, timeout=240, **kwargs)


def audit(wheel, sdist):
    expected = {
        "auroraview_unreal/" + path.name: path.read_bytes()
        for path in PACKAGE.iterdir()
        if path.is_file() and (path.suffix == ".py" or path.name == "LICENSE")
    }
    for name, data in expected.items():
        if name.endswith(".py"):
            ast.parse(data, feature_version=(3, 9))
    with zipfile.ZipFile(wheel) as archive:
        names = archive.namelist()
        if len(names) != len(set(names)):
            raise RuntimeError("Wheel contains duplicate members")
        for name in names:
            path = PurePosixPath(name)
            if path.is_absolute() or ".." in path.parts or "\\" in name:
                raise RuntimeError("Unsafe wheel member: " + name)
            if ".dist-info/" not in name:
                if name not in expected or archive.read(name) != expected[name]:
                    raise RuntimeError("Unexpected or changed SDK payload: " + name)
        for name, data in expected.items():
            if archive.read(name) != data:
                raise RuntimeError("SDK payload differs from source: " + name)
        metadata_names = [name for name in names if name.endswith(".dist-info/METADATA")]
        if len(metadata_names) != 1:
            raise RuntimeError("Expected one wheel metadata record")
        metadata = message_from_bytes(archive.read(metadata_names[0]))
        if metadata["Name"] != "auroraview-unreal" or metadata["Requires-Python"] != ">=3.9":
            raise RuntimeError("SDK metadata changed its public contract")
        if any('; extra == "dcc-mcp"' not in requirement
               for requirement in metadata.get_all("Requires-Dist", [])):
            raise RuntimeError("The base SDK must have no runtime dependencies")
        license_names = [name for name in names if ".dist-info/licenses/" in name]
        if not any(b"MIT License" in archive.read(name) for name in license_names):
            raise RuntimeError("Wheel must retain the MIT notice")
    with tarfile.open(sdist) as archive:
        members = archive.getmembers()
        for member in members:
            path = PurePosixPath(member.name)
            if path.is_absolute() or ".." in path.parts or "\\" in member.name:
                raise RuntimeError("Unsafe sdist member: " + member.name)
            if not (member.isfile() or member.isdir()):
                raise RuntimeError("Unexpected sdist member type: " + member.name)
        prefix = members[0].name.split("/")[0] + "/"
        for name, data in expected.items():
            with archive.extractfile(prefix + name) as stream:
                if stream.read() != data:
                    raise RuntimeError("Source distribution is missing SDK source: " + name)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--expected-python")
    parser.add_argument("--output", type=Path)
    parser.add_argument("--report", type=Path)
    args = parser.parse_args()
    actual = ".".join(map(str, sys.version_info[:3]))
    if args.expected_python:
        expected = tuple(map(int, args.expected_python.split(".")))
        if sys.version_info[:len(expected)] != expected:
            raise RuntimeError("Unexpected test interpreter: " + actual)
    print("Python SDK checks: " + actual, flush=True)
    run(sys.executable, str(ROOT / "tests/python_client_test.py"), "-v")
    with tempfile.TemporaryDirectory(prefix="auroraview-unreal-sdk-") as temporary:
        workspace = Path(temporary)
        output = args.output.resolve() if args.output else workspace / "dist"
        output.mkdir(parents=True, exist_ok=True)
        if list(output.iterdir()):
            raise RuntimeError("Package output must be empty: " + str(output))
        # The default build creates the wheel from the sdist, exercising both.
        run(sys.executable, "-m", "build", "--no-isolation", "--outdir", str(output),
            str(ROOT / "python"))
        wheels, sdists = list(output.glob("*.whl")), list(output.glob("*.tar.gz"))
        if len(wheels) != 1 or len(sdists) != 1:
            raise RuntimeError("Expected one wheel and one source distribution")
        wheel, sdist = wheels[0], sdists[0]
        audit(wheel, sdist)
        environment = workspace / "installed"
        # Unix standalone interpreters must retain their original stdlib location.
        venv.EnvBuilder(with_pip=False, symlinks=os.name != "nt").create(environment)
        python = environment / ("Scripts/python.exe" if os.name == "nt" else "bin/python")
        run("vx", "uv", "pip", "install", "--python", str(python), "--no-index",
            "--no-deps", str(wheel))
        env = dict(os.environ, AURORAVIEW_UNREAL_TEST_INSTALLED="1")
        run(str(python), "-I", str(ROOT / "tests/python_client_test.py"), "-v",
            cwd=workspace, env=env)
        probe = subprocess.check_output(
            [str(python), "-I", "-c", "import importlib.metadata as m; "
             "import json; print(json.dumps(sorted(d.metadata['Name'] "
             "for d in m.distributions())))"], cwd=workspace, text=True, timeout=30)
        distributions = json.loads(probe)
        if distributions != ["auroraview-unreal"]:
            raise RuntimeError("Unexpected installed runtime dependencies: " + probe)
        report = {"status": "pass", "python": actual,
                  "source_contracts": True, "installed_contracts": True,
                  "isolated": True, "real_unreal": False,
                  "installed_distributions": distributions,
                  "artifacts": {path.name: hashlib.sha256(path.read_bytes()).hexdigest()
                                for path in (wheel, sdist)}}
        if args.report:
            args.report.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
        print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
