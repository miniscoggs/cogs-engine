#!/usr/bin/env python3
"""Play the Cog Catcher demo in headless Microsoft Edge and check what it did.

    python tools/tests/web_smoke.py [--preset web-debug]

Serves build/<preset>/apps/demo/ and tests/fixtures on a local port, opens the demo's page with
launch arguments in its query (see apps/demo/shell.html), plays tests/fixtures/demo.sim and reads
the JSON run summary the page copies into its #log element. The server and the browser are always
stopped, on failure too. Exit 0 means it passed; exit 2 means no Edge, which
tools/verify.py --full reports and skips.
"""

import argparse
import functools
import http.server
import json
import shutil
import subprocess
import sys
import tempfile
import threading
import urllib.parse
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from toolchain_env import ToolError  # noqa: E402
from verify import REPO_ROOT  # noqa: E402

FRAMES = 360
TIMEOUT_SECONDS = 120
SKIPPED = 2
EDGE_PATHS = [
    r"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe",
    r"C:\Program Files\Microsoft\Edge\Application\msedge.exe",
]
ARGUMENTS = ["--headless=new", "--disable-gpu-sandbox", "--enable-unsafe-webgpu",
             "--enable-features=Vulkan", "--use-angle=swiftshader", "--no-first-run",
             "--no-default-browser-check", "--hide-scrollbars", "--mute-audio",
             "--window-size=1280,720"]


class Handler(http.server.SimpleHTTPRequestHandler):
    extensions_map = {**http.server.SimpleHTTPRequestHandler.extensions_map,
                      ".wasm": "application/wasm", ".sim": "text/plain"}
    result = None  # the page's output, posted to /result when the program quits
    posted = None  # set once it has been

    def do_POST(self):
        length = int(self.headers.get("Content-Length", 0))
        text = self.rfile.read(length).decode("utf-8", errors="replace")
        type(self).result = text
        self.send_response(204)
        self.end_headers()
        if self.path == "/result":
            type(self).posted.set()

    def log_message(self, *_):
        pass


def find_edge():
    for path in [shutil.which("msedge")] + EDGE_PATHS:
        if path and Path(path).is_file():
            return path
    return None


def serve(directory):
    """Serves directory on a free local port from a thread; returns (server, port)."""
    handler = type("PageHandler", (Handler,), {"posted": threading.Event()})
    server = http.server.ThreadingHTTPServer(
        ("127.0.0.1", 0), functools.partial(handler, directory=str(directory)))
    server.handler = handler
    threading.Thread(target=server.serve_forever, daemon=True).start()
    return server, server.server_address[1]


def run_edge(edge, url, profile, server):
    """Opens url in headless Edge and waits for the page to post its output; returns it, and
    always stops Edge."""
    command = [edge, *ARGUMENTS, f"--user-data-dir={profile}", url]
    process = subprocess.Popen(command, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        if not server.handler.posted.wait(TIMEOUT_SECONDS):
            raise ToolError(f"the demo had not quit after {TIMEOUT_SECONDS} s and Edge was "
                            f"stopped; its output so far:\n{server.handler.result}")
        return server.handler.result
    finally:
        # taskkill /T takes Edge's child processes with it
        subprocess.run(["taskkill", "/F", "/T", "/PID", str(process.pid)],
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        process.wait()


def check(summary):
    failures = []
    if summary.get("frames") != FRAMES:
        failures.append(f"ran {summary.get('frames')} frames, expected {FRAMES}")
    for key in ("script_errors", "gpu_errors", "paused_ticks"):
        if summary.get(key) != 0:
            failures.append(f"{key} is {summary.get(key)}, expected 0")
    if summary.get("scenes") != ["gameplay"]:
        failures.append(f"ended on scenes {summary.get('scenes')}, expected ['gameplay']")
    if not summary.get("ticks"):
        failures.append("ran no ticks")
    if not summary.get("sprites"):
        failures.append("drew no sprites")
    if summary.get("paused_frames", 0) < 60:
        failures.append(f"was paused {summary.get('paused_frames')} frames, expected 60 or more")
    if failures:
        raise ToolError("web demo: " + "; ".join(failures))


def smoke(preset):
    edge = find_edge()
    if edge is None:
        print("web smoke: skipped, Microsoft Edge not found")
        return SKIPPED
    demo_dir = REPO_ROOT / "build" / preset / "apps" / "demo"
    if not (demo_dir / "demo.html").is_file():
        raise ToolError(f"{demo_dir / 'demo.html'} is not built")
    # one server root holding the page and the input script
    build = REPO_ROOT / "build"
    root = Path(tempfile.mkdtemp(prefix="web_smoke_", dir=build))
    profile = Path(tempfile.mkdtemp(prefix="web_profile_", dir=build))
    server = None
    try:
        for source in list(demo_dir.glob("demo.*")) + [REPO_ROOT / "tests" / "fixtures" / "demo.sim"]:
            shutil.copy(source, root / source.name)
        server, port = serve(root)
        query = urllib.parse.urlencode({
            "args": f"--frames {FRAMES} --exit --simulate /input.sim", "sim": "demo.sim", "report": "1"})
        url = f"http://localhost:{port}/demo.html?{query}"
        print(f"== web demo: {url}", flush=True)
        output = run_edge(edge, url, profile, server)
    finally:
        if server is not None:
            server.shutdown()
            server.server_close()
        shutil.rmtree(root, ignore_errors=True)
        shutil.rmtree(profile, ignore_errors=True)
    lines = [line for line in output.splitlines() if line.startswith('{"app"')]
    if not lines:
        raise ToolError("the web demo printed no JSON summary:\n" + output[-1500:])
    summary = json.loads(lines[-1])
    check(summary)
    print(f"== web demo: ok, {json.dumps(summary)}", flush=True)
    return 0


def main():
    parser = argparse.ArgumentParser(description="Play the demo in headless Edge.")
    parser.add_argument("--preset", default="web-debug", help="a built web preset")
    try:
        return smoke(parser.parse_args().preset)
    except ToolError as error:
        print(f"\nweb smoke: FAILED: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
