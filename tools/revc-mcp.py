#!/usr/bin/env python3
"""MCP server for the running reVC test install.

The game side is src/extras/testbridge.cpp: with

    [Debug]
    TestBridge = 1

in revc.toml it reads <game dir>/opencode-cmd.txt once a frame and answers
through opencode-state.json and opencode-shot.png. Driving the game through its
own functions is what makes this reliable; synthetic keystrokes get swallowed by
the frontend and the mouse hover picks the row instead of the keyboard.

Register it with opencode:

    "mcp": {
      "revc": {
        "type": "local",
        "command": ["python", "path/to/reVC/tools/revc-mcp.py"],
        "enabled": true
      }
    }

Set REVC_DIR to the game install to drive; it has no default.
"""

import base64
import glob
import json
import os
import sys
import time

GAME_DIR = os.environ.get("REVC_DIR")
if GAME_DIR is None:
    sys.exit("revc-mcp: REVC_DIR is not set (point it at the game install)")
CMD = os.path.join(GAME_DIR, "opencode-cmd.txt")
STATE = os.path.join(GAME_DIR, "opencode-state.json")
SHOT = os.path.join(GAME_DIR, "opencode-shot.png")
LOGS = os.path.join(GAME_DIR, "logs")
DMPS = os.path.join(GAME_DIR, "dmps")

TOOLS = [
    {
        "name": "state",
        "description": "Ask the game for its state and return it: fps, paused, menu, player, pools, memory and the mod list.",
        "inputSchema": {"type": "object", "properties": {}},
    },
    {
        "name": "command",
        "description": "Send one raw bridge command. Commands: state, shot, start, reload mods|level|restart, mod <name> on|off, tp <x> <y> <z>, quit.",
        "inputSchema": {
            "type": "object",
            "properties": {"command": {"type": "string"}},
            "required": ["command"],
        },
    },
    {
        "name": "start_game",
        "description": "Start a new game from the main menu (what NEW GAME does).",
        "inputSchema": {"type": "object", "properties": {}},
    },
    {
        "name": "freemode",
        "description": "Start in free play: loads data/freeroam_miami.scm instead of main.scm, like holding R on the start menu, so there is no intro to sit through.",
        "inputSchema": {"type": "object", "properties": {}},
    },
    {
        "name": "set_mod",
        "description": "Turn one mod on or off by name, as the Mods page does.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "name": {"type": "string"},
                "on": {"type": "boolean"},
            },
            "required": ["name", "on"],
        },
    },
    {
        "name": "reload",
        "description": "Reload mods (data files and map scenes), level (also re-reads every IDE and collision, in place) or restart (full new game).",
        "inputSchema": {
            "type": "object",
            "properties": {"what": {"type": "string", "enum": ["mods", "level", "restart"]}},
            "required": ["what"],
        },
    },
    {
        "name": "spawn_car",
        "description": "Spawn a vehicle by model name (infernus, cheetah, police, ...) or id next to the player and put the player in the driver seat.",
        "inputSchema": {
            "type": "object",
            "properties": {"model": {"type": "string"}},
            "required": ["model"],
        },
    },
    {
        "name": "teleport",
        "description": "Move the player to a position, optionally facing a heading.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "x": {"type": "number"},
                "y": {"type": "number"},
                "z": {"type": "number"},
                "heading": {"type": "number"},
            },
            "required": ["x", "y", "z"],
        },
    },
    {
        "name": "set_time",
        "description": "Set the in-game clock, useful for lighting in screenshots.",
        "inputSchema": {
            "type": "object",
            "properties": {"hours": {"type": "number"}, "minutes": {"type": "number"}},
            "required": ["hours", "minutes"],
        },
    },
    {
        "name": "set_weather",
        "description": "Force a weather type (0 sunny ... 4 extrasunny).",
        "inputSchema": {
            "type": "object",
            "properties": {"weather": {"type": "number"}},
            "required": ["weather"],
        },
    },
    {
        "name": "set_wanted",
        "description": "Set the player's wanted level, 0 to 6.",
        "inputSchema": {
            "type": "object",
            "properties": {"level": {"type": "number"}},
            "required": ["level"],
        },
    },
    {
        "name": "menu",
        "description": "Read or drive the frontend, in the start menus and in the pause menu. Without a command it dumps the current page and its rows as text. Otherwise: open, close, select <n>, page <n>, key down|up|left|right|select|back|start. The result is the dump after the command.",
        "inputSchema": {
            "type": "object",
            "properties": {"command": {"type": "string"}},
        },
    },
    {
        "name": "screenshot",
        "description": "Take a screenshot from the game's own back buffer and return it as an image.",
        "inputSchema": {"type": "object", "properties": {}},
    },
    {
        "name": "log",
        "description": "Return the tail of the newest game log.",
        "inputSchema": {
            "type": "object",
            "properties": {"lines": {"type": "number", "default": 40}},
        },
    },
    {
        "name": "crashes",
        "description": "List the newest crash reports, if any.",
        "inputSchema": {"type": "object", "properties": {}},
    },
    {
        "name": "quit",
        "description": "Ask the game to exit.",
        "inputSchema": {"type": "object", "properties": {}},
    },
]


def send(command, ack_timeout=10.0):
    """Write the command file and wait for the game to consume it."""
    deadline = time.time() + ack_timeout
    # the previous command must be gone before this one is written
    while os.path.exists(CMD) and time.time() < deadline:
        time.sleep(0.05)
    with open(CMD, "w", encoding="ascii", newline="\r\n") as f:
        f.write(command + "\n")
    while os.path.exists(CMD):
        if time.time() > deadline:
            raise RuntimeError(
                "the game did not pick the command up: is it running and is "
                "[Debug] TestBridge = 1 in revc.toml?")
        time.sleep(0.05)
    return True


def read_state(timeout=10.0):
    try:
        os.remove(STATE)
    except OSError:
        pass
    send("state")
    deadline = time.time() + timeout
    while not os.path.exists(STATE):
        if time.time() > deadline:
            raise RuntimeError("no state file came back")
        time.sleep(0.05)
    # the writer may still be mid-file
    time.sleep(0.1)
    with open(STATE, "r", encoding="utf-8") as f:
        return json.load(f)


def take_shot(timeout=10.0):
    try:
        os.remove(SHOT)
    except OSError:
        pass
    send("shot")
    deadline = time.time() + timeout
    while not os.path.exists(SHOT):
        if time.time() > deadline:
            raise RuntimeError("no screenshot came back")
        time.sleep(0.05)
    time.sleep(0.1)
    with open(SHOT, "rb") as f:
        return f.read()


def newest_log():
    files = glob.glob(os.path.join(LOGS, "*.log"))
    if not files:
        return None
    return max(files, key=os.path.getmtime)


def text_result(text):
    return {"content": [{"type": "text", "text": text}]}


def call_tool(name, args):
    if name == "state":
        return text_result(json.dumps(read_state(), indent=2))

    if name == "command":
        send(args["command"])
        return text_result("sent: " + args["command"])

    if name == "start_game":
        send("start")
        return text_result("started")

    if name == "freemode":
        send("freemode")
        return text_result("free mode started")

    if name == "set_mod":
        send('mod "%s" %s' % (args["name"], "on" if args["on"] else "off"))
        return text_result("%s -> %s" % (args["name"], "on" if args["on"] else "off"))

    if name == "reload":
        send("reload " + args["what"])
        return text_result("reload " + args["what"] + " sent")

    if name == "spawn_car":
        send("car " + args["model"])
        return text_result("spawned " + args["model"])

    if name == "teleport":
        cmd = "tp %s %s %s" % (args["x"], args["y"], args["z"])
        if "heading" in args:
            cmd += " %s" % args["heading"]
        send(cmd)
        return text_result(cmd)

    if name == "set_time":
        send("time %d %d" % (int(args["hours"]), int(args["minutes"])))
        return text_result("time set")

    if name == "set_weather":
        send("weather %d" % int(args["weather"]))
        return text_result("weather set")

    if name == "set_wanted":
        send("wanted %d" % int(args["level"]))
        return text_result("wanted set")

    if name == "menu":
        sub = (args.get("command") or "").strip()
        send("menu" + (" " + sub if sub else ""))
        # the dump is written to the log; return it as the tool's answer
        path = newest_log()
        if path is None:
            return text_result("menu dump went to the log")
        with open(path, "r", encoding="utf-8", errors="replace") as f:
            parts = f.read().split("[DBG]: ")
        rows = [p for p in parts[-40:] if p.startswith("testbridge:   ")]
        head = [p for p in parts[-40:] if p.startswith("testbridge: menu ")]
        return text_result(("\n".join(head[-1:] + rows[-20:])).rstrip())

    if name == "screenshot":
        return {
            "content": [
                {"type": "image", "data": base64.b64encode(take_shot()).decode("ascii"),
                 "mimeType": "image/png"},
            ]
        }

    if name == "log":
        path = newest_log()
        if path is None:
            return text_result("no log yet")
        count = int(args.get("lines", 40))
        with open(path, "r", encoding="utf-8", errors="replace") as f:
            lines = f.read().split("[DBG]: ")
        return text_result("[DBG]: " + "\n".join(lines[-count:]))

    if name == "crashes":
        files = sorted(glob.glob(os.path.join(DMPS, "*.txt")), key=os.path.getmtime)
        if not files:
            return text_result("no crash reports")
        out = []
        for path in files[-3:]:
            with open(path, "r", encoding="utf-8", errors="replace") as f:
                out.append(os.path.basename(path) + "\n" + f.read())
        return text_result("\n".join(out))

    if name == "quit":
        send("quit")
        return text_result("quit sent")

    raise RuntimeError("unknown tool " + name)


def handle(msg):
    method = msg.get("method")
    rid = msg.get("id")

    if method == "initialize":
        return {
            "jsonrpc": "2.0", "id": rid,
            "result": {
                "protocolVersion": msg.get("params", {}).get("protocolVersion", "2024-11-05"),
                "capabilities": {"tools": {}},
                "serverInfo": {"name": "revc-test", "version": "1"},
            },
        }

    if method == "tools/list":
        return {"jsonrpc": "2.0", "id": rid, "result": {"tools": TOOLS}}

    if method == "tools/call":
        params = msg.get("params", {})
        try:
            result = call_tool(params.get("name"), params.get("arguments", {}))
        except Exception as exc:  # the client wants the error as a result
            return {"jsonrpc": "2.0", "id": rid,
                    "result": {"content": [{"type": "text", "text": str(exc)}], "isError": True}}
        return {"jsonrpc": "2.0", "id": rid, "result": result}

    if method == "ping":
        return {"jsonrpc": "2.0", "id": rid, "result": {}}

    if method is not None and rid is not None:
        return {"jsonrpc": "2.0", "id": rid,
                "error": {"code": -32601, "message": "unknown method " + str(method)}}

    return None  # notifications get no answer


def main():
    for line in sys.stdin:
        line = line.strip()
        if not line:
            continue
        try:
            msg = json.loads(line)
        except json.JSONDecodeError:
            continue
        response = handle(msg)
        if response is not None:
            sys.stdout.write(json.dumps(response) + "\n")
            sys.stdout.flush()


if __name__ == "__main__":
    main()
