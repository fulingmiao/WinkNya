"""Local-only compatible API fixture. No account, token or network service is required."""
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import json
import os
import subprocess
import sys
import threading

calls = []
queries = []
issues = []


class Mock(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_GET(self):
        queries.append(self.path)
        if (self.path != "/api/query" or self.headers.get("Authorization") or self.headers.get("Cookie")
                or int(self.headers.get("Content-Length", 0)) or self.headers.get("Referer")):
            issues.append("Unexpected GET, user data or redirect")
            self.send_error(405)
            return
        n = len(queries)
        if n == 6:
            self.send_response(302)
            self.send_header("Location", "/unexpected-target")
            self.end_headers()
            return
        if n == 8:
            self.send_error(503)
            return
        track = {"author": "演示歌手", "title": "Blue Afternoon", "isAdvertisement": n == 4,
                 "cover": f"http://127.0.0.1:{self.server.server_port}/unexpected-cover"}
        if n == 9:
            track = {"title": "新曲目"}
        if n > 9:
            track = {"title": f"Take {n}"}
        data = {"player": {"isPaused": n == 2, "hasSong": n != 3}, "track": track}
        answer = json.dumps(data, ensure_ascii=False).encode("utf-8")
        if n == 5:
            answer = b'{"player":'
        if n == 7:
            answer = b" " * 70000 + answer
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(answer)))
        self.end_headers()
        try:
            self.wfile.write(answer)
        except ConnectionError:
            pass

    def do_POST(self):
        calls.append(self.path)
        try:
            payload = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
            assert set(payload) == {"model", "messages"} and payload["model"] == "mock-local"
            system, text = payload["messages"]
            assert system["role"] == "system" and "title" in system["content"]
            assert set(system) == {"role", "content"}
            assert text == {"role": "user", "content": {
                "/v1/chat/completions": "手填内容\n测试",
                "/custom/v1/chat/completions": "custom path",
            }.get(self.path, "manual test")}
            assert not self.headers.get("Cookie")
            if self.path.startswith("/custom"):
                assert not self.headers.get("Authorization")
            else:
                assert self.headers.get("Authorization") == "Bearer test-dummy"
        except Exception as error:
            issues.append(repr(error))
            self.send_error(400)
            return
        if self.path.startswith("/redirect"):
            self.send_response(307)
            self.send_header("Location", "/unexpected-target")
            self.end_headers()
            return
        if self.path.startswith("/reject"):
            self.send_error(401)
            return
        data = "  手填的测试标题\n" if self.path == "/v1/chat/completions" else "Local result"
        answer = json.dumps({"choices": [{"message": {"content": data}}]}, ensure_ascii=False).encode("utf8")
        if self.path.startswith("/malformed"):
            answer = b'{"choices":[]}'
        if self.path.startswith("/huge"):
            answer = b" " * 300000 + answer
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(answer)))
        self.end_headers()
        try:
            self.wfile.write(answer)
        except (ConnectionError, BrokenPipeError):
            pass


def main():
    app = Path(sys.argv[1]).resolve(strict=True)
    with ThreadingHTTPServer(("127.0.0.1", 0), Mock) as server:
        worker = threading.Thread(target=server.serve_forever, daemon=True)
        worker.start()
        try:
            env = dict(os.environ, QF_TEST_TITLE_PORT=str(server.server_port))
            result = subprocess.run([str(app), "test-title"], cwd=app.parent,
                                    env=env, timeout=50, creationflags=subprocess.CREATE_NO_WINDOW)
        finally:
            server.shutdown()
            worker.join()
    print((app.parent / "test-clips/result.txt").read_text("utf-8"))
    assert not issues, issues
    assert result.returncode == 0, result.returncode
    assert calls == [p + "/chat/completions" for p in
                     ["/v1", "/custom/v1", "/reject", "/redirect", "/malformed", "/huge"]], calls
    print("PASS six expected local calls, no API token sent to custom path, no redirects")
    assert queries == ["/api/query"] * 11, queries
    print("PASS eleven local metadata calls, pause/resume, no credentials, no cover downloads")


if __name__ == "__main__":
    main()
