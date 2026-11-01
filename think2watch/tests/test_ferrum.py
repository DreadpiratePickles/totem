import json
import threading
from http.server import BaseHTTPRequestHandler, HTTPServer

from think2watch.engine import Decision, Vocabulary
from think2watch.ferrum import FerrumCommand, HttpBridge, MockBridge, StdoutBridge, make_bridge


def test_command_json_roundtrip_and_from_decision():
    vocab = Vocabulary.default()
    d = Decision(1234.0, "execute", "timer", 0.91, via="system1")
    cmd = FerrumCommand.from_decision(d, vocab)
    assert cmd.action == "timer.start" and cmd.args == {"seconds": 300} and cmd.command == "timer"
    back = FerrumCommand.from_json(cmd.to_json())
    assert back == cmd
    assert json.loads(cmd.to_json())["schema"] == "ferrum.command.v1"


def test_mock_and_stdout_bridges(capsys):
    m = make_bridge("mock")
    assert isinstance(m, MockBridge)
    assert m.haptic("double").ok and m.show("hi").ok
    assert m.actions == ["haptic.pulse", "display.show"]
    s = StdoutBridge()
    assert s.send(FerrumCommand("ui.home")).ok
    assert '"action":"ui.home"' in capsys.readouterr().out


def test_http_bridge_posts_json():
    received = []

    class H(BaseHTTPRequestHandler):
        def do_POST(self):
            n = int(self.headers.get("Content-Length", 0))
            received.append(json.loads(self.rfile.read(n)))
            self.send_response(200); self.end_headers(); self.wfile.write(b"ok")

        def log_message(self, *a):
            pass

    srv = HTTPServer(("127.0.0.1", 0), H)
    t = threading.Thread(target=srv.serve_forever, daemon=True); t.start()
    try:
        b = HttpBridge(f"http://127.0.0.1:{srv.server_port}/cmd")
        ack = b.send(FerrumCommand("text.reply", {"text": "Yes"}, confidence=0.9))
        assert ack.ok and received[0]["args"] == {"text": "Yes"}
    finally:
        srv.shutdown()
    dead = HttpBridge("http://127.0.0.1:9/cmd", timeout=0.5)
    assert not dead.send(FerrumCommand("ui.home")).ok
