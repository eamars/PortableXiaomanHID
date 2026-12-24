"""A stand-in for her engine (ADR-011): answers as Anthropic's Messages API does when streaming, with chunked
transfer encoding, so her harness can be tried against every way an engine answers or fails, on purpose.

usage (repo venv):  venv\\Scripts\\python.exe tools\\stand_in_engine.py [--port 8199] [--tls CERT KEY]

Point her at it: her engine URL http://<this computer>:8199/v1/messages (the computer's harness: "host", "port"
and "path" in its settings file).

Each request takes the next way of answering from a queue; with the queue empty it answers well: a short reply, or a
summary under her four headings when she is asked to sum up. Fill the queue:
    POST /next   body: a JSON list of names, e.g. ["refusal", "e429", "ok"]
    POST /rules  body: {"limit": 60000, "decline": "some text"}: like a real engine, a request over the limit is too
                 long, and one holding the text is declined, whenever the queue is empty ({} clears them)
    GET  /seen   the last requests, summed up: their size, roles, thinking blocks, system messages, output_config
Names: ok, refusal (declined before any output), refusal_mid (part way through), bad_summary (no headings),
cut (stopped at max_tokens), tool (a tool call where none is wanted), drop (the connection closed part way),
slow (answers after 30 s), {"say": "text"} (that text, whatever it is: how a screen shows awkward words; with "ms": 80,
two letters at a time, so many ms apart; with "then": "stay_silent" or "device", that tool is called after it, with
"refusal", it is declined after it),
e400, e400_signature, e400_system, e400_long, e401, e402, e403, e404, e413, e429, e500, e529.
"""
import argparse
import json
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

QUEUE, SEEN, LOCK = [], [], threading.Lock()
SYSTEM_AT = [0]
RULES = {}   # "limit": a request over this many bytes is too long; "decline": one holding this text is declined

ERRORS = {
    "e400": (400, "invalid_request_error", "output_config: Extra inputs are not permitted"),
    "e400_signature": (400, "invalid_request_error", "messages.3.content.0: Invalid signature in thinking block"),
    "e400_system": (400, "invalid_request_error", "role 'system' is not supported on this model"),
    "e400_first_system": (400, "invalid_request_error", "messages.0: use the top-level 'system' parameter for the "
                          "initial system prompt"),
    "e400_system_after": (400, "invalid_request_error", "messages.{at}: role 'system' must follow a 'user' message or "
                          "an 'assistant' message ending in a server tool result"),
    "e400_long": (400, "invalid_request_error", "prompt is too long: 312345 tokens > 200000 maximum"),
    "e401": (401, "authentication_error", "invalid x-api-key"),
    "e402": (402, "billing_error", "Your credit balance is too low to access the API."),
    "e403": (403, "permission_error", "Your API key does not have permission to use the specified resource."),
    "e404": (404, "not_found_error", "model: no-such-model"),
    "e413": (413, "request_too_large", "Request exceeds the maximum allowed number of bytes."),
    "e429": (429, "rate_limit_error", "Number of request tokens has exceeded your per-minute rate limit"),
    "e500": (500, "api_error", "Internal server error"),
    "e529": (529, "overloaded_error", "Overloaded"),
}

SUMMARY = ("## People\nThe owner, testing her with a stand-in engine.\n## What happened\nShe answered a few test "
           "messages.\n## Open threads\nNone.\n## Your state\nCalm.")


def asks_summary(body):
    """Her harness asks for a summary (as it is, or from its words); a summary she carries is not a request for one"""
    return "about to be compacted" in body[-3000:] or "has to be summed up" in body


def look(body):
    """What a request held, in short, for GET /seen"""
    try:
        req = json.loads(body)
    except ValueError:
        return {"bytes": len(body), "json": False}
    msgs = req.get("messages", [])
    blocks = [b for m in msgs for b in (m.get("content") if isinstance(m.get("content"), list) else [])]
    roles = [m.get("role") for m in msgs]
    kind = "plain words" if "has to be summed up" in body else "summing up" if asks_summary(body) else "turn"
    return {"bytes": len(body), "model": req.get("model"), "kind": kind, "messages": len(msgs), "roles": "".join(
            {"user": "u", "assistant": "a", "system": "s"}.get(r, "?") for r in roles),
            "tools": "tools" in req,
            "system_in_messages": sum(m.get("role") == "system" for m in msgs),
            "thinking_blocks": sum(b.get("type") in ("thinking", "redacted_thinking") for b in blocks),
            "thinking": req.get("thinking"), "output_config": req.get("output_config"),
            }


class Engine(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, fmt, *args):
        pass

    def reply_json(self, status, obj):
        data = json.dumps(obj).encode()
        self.send_response(status)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        if self.path == "/seen":
            with LOCK:
                return self.reply_json(200, SEEN[-10:])
        self.reply_json(404, {})

    def chunk(self, data):
        # Small chunks, cut anywhere: a line or an event split across chunks is how a real engine sends it
        for i in range(0, len(data), 37):
            part = data[i:i + 37]
            self.wfile.write(b"%x\r\n" % len(part) + part + b"\r\n")
        self.wfile.flush()

    def event(self, kind, obj):
        obj["type"] = kind
        self.chunk(f"event: {kind}\ndata: {json.dumps(obj)}\n\n".encode())

    def do_POST(self):
        body = self.rfile.read(int(self.headers.get("Content-Length", 0))).decode("utf-8", "replace")
        if self.path == "/next":
            with LOCK:
                QUEUE.extend(json.loads(body))
            return self.reply_json(200, {"queued": len(QUEUE)})
        if self.path == "/rules":
            with LOCK:
                RULES.clear()
                RULES.update(json.loads(body))
            return self.reply_json(200, RULES)
        with LOCK:
            roles = [m.get("role") for m in json.loads(body).get("messages", [])] if body.startswith("{") else []
            after = [i for i in range(1, len(roles)) if roles[i] == "system" and roles[i - 1] == "assistant"]
            if roles[:1] == ["system"]:   # as Anthropic's API: a conversation may not start with a system message ...
                how = "e400_first_system"
            elif after:                   # ... and one comes only after a user message
                how = "e400_system_after"
                SYSTEM_AT[0] = after[0]
            elif QUEUE:
                how = QUEUE.pop(0)
            elif RULES.get("limit") and len(body) > RULES["limit"]:
                how = "e400_long"
            elif RULES.get("decline") and RULES["decline"] in body:
                how = "refusal"
            else:
                how = "ok"
            SEEN.append(dict(look(body), answered=how, at=time.strftime("%H:%M:%S"),
                             key="x-api-key" in self.headers))   # whether a key came, never the key
        say, pace, then = None, 0, None
        if isinstance(how, dict):
            pace, then, how, say = how.get("ms", 0), how.get("then"), "say", how["say"]
        if how in ERRORS:
            status, kind, message = ERRORS[how]
            message = message.replace("{at}", str(SYSTEM_AT[0]))
            data = json.dumps({"type": "error", "error": {"type": kind, "message": message}}).encode()
            self.send_response(status)
            self.send_header("Content-Type", "application/json")
            if how == "e429":
                self.send_header("Retry-After", "2")
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)
            return
        summing_up = asks_summary(body)
        if how == "slow":   # a summary that takes 30 s: time to restart the unit part way
            time.sleep(30)
            how = "ok"
        self.send_response(200)
        self.send_header("Content-Type", "text/event-stream")
        self.send_header("Transfer-Encoding", "chunked")
        self.end_headers()
        self.event("message_start", {"message": {"id": "msg_stand_in", "type": "message", "role": "assistant",
                                                 "usage": {"input_tokens": len(body) // 4, "output_tokens": 1}}})
        stop, details = "end_turn", None
        if how == "refusal":
            stop, details = "refusal", {"type": "refusal", "category": "reasoning_extraction",
                                        "explanation": "It asked for the model's own reasoning."}
        else:
            text = {"bad_summary": "Here is a summary without its headings.", "refusal_mid": "Let me think about",
                    "say": say}.get(how, SUMMARY if summing_up else "Hi from the stand-in engine.")
            self.event("content_block_start", {"index": 0, "content_block": {"type": "text", "text": ""}})
            size = 2 if pace else 12
            for i in range(0, len(text), size):
                time.sleep(pace / 1000)
                self.event("content_block_delta", {"index": 0, "delta": {"type": "text_delta", "text": text[i:i + size]}})
                if how == "drop" and i > 12:
                    self.wfile.write(b"0\r\n\r\n")   # ends the body with no message_stop: the reply broke off
                    self.close_connection = True
                    return
            self.event("content_block_stop", {"index": 0})
            if how == "tool" or then in ("device", "stay_silent"):
                self.event("content_block_start", {"index": 1, "content_block": {"type": "tool_use", "id": "toolu_1",
                                                                                 "name": then or "device", "input": {}}})
                self.event("content_block_delta", {"index": 1, "delta": {"type": "input_json_delta",
                                                                         "partial_json": "{}" if then else "{\"op\":\"time\"}"}})
                self.event("content_block_stop", {"index": 1})
                stop = "tool_use"
            elif how == "cut":
                stop = "max_tokens"
            elif how == "refusal_mid" or then == "refusal":
                stop, details = "refusal", {"type": "refusal", "category": "general_harms", "explanation": None}
        delta = {"stop_reason": stop}
        if details:
            delta["stop_details"] = details
        self.event("message_delta", {"delta": delta, "usage": {"output_tokens": 20}})
        self.event("message_stop", {})
        self.wfile.write(b"0\r\n\r\n")
        self.wfile.flush()


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=8199)
    ap.add_argument("--tls", nargs=2, metavar=("CERT", "KEY"), help="answer over HTTPS with this certificate")
    args = ap.parse_args()
    server = ThreadingHTTPServer(("0.0.0.0", args.port), Engine)
    if args.tls:
        import ssl
        ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        ctx.load_cert_chain(*args.tls)
        server.socket = ctx.wrap_socket(server.socket, server_side=True)
    print(f"stand-in engine on port {args.port}{' (HTTPS)' if args.tls else ''}: POST /next to queue failures, "
          "GET /seen for what came in")
    server.serve_forever()
