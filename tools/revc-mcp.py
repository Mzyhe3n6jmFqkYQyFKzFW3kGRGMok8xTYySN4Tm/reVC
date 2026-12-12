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

The tools map onto bridge commands one for one: `camera` drives cam ..., `vehicle`
drives veh ..., `player` holds the player in the air, `player_invuln` and
`ped_walk` the safety extras, and `command` sends anything the list above does
not name yet.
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
        "name": "set_window_title",
        "description": (
            "Put a label in the game window's title bar. With several installs "
            "running at once the title is the only thing that says which window is "
            "which; the bridge already appends the install's folder name at startup, "
            "and this replaces it with whatever a script is doing right now."
        ),
        "inputSchema": {
            "type": "object",
            "properties": {"title": {"type": "string"}},
            "required": ["title"],
        },
    },
    {
        "name": "state",
        "description": "Ask the game for its state and return it: fps, paused, menu, player, pools, memory and the mod list.",
        "inputSchema": {"type": "object", "properties": {}},
    },
    {
        "name": "command",
        "description": (
            "Send one raw bridge command. Commands: state, shot, start, "
            "reload mods|level|restart, mod <name> on|off, tp <x> <y> <z>, "
            "cam pos x y z | cam look x y z | cam player x y z [yaw] [pitch] | "
            "cam angle yaw [pitch] | "
            "cam rotate dyaw [dpitch] | cam orbit yaw pitch [dist] | "
            "cam freecam on|off | cam fov deg | cam off, veh spawn "
            "<model> [x y z heading] | veh enter|exit|delete | veh repair|stop|info | "
            "veh speed <m/s> | veh drive <throttle> <steer> [brake] | "
            "veh handbrake|invuln on|off, player invuln on|off, "
            "player hover on|off, "
            "ped walk <heading> | ped stop, quit."
        ),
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
        "description": "Start in free play: runs the Free roam campaign (the converted freeroam_miami.scm world) instead of main.scm, like holding R on the start menu, so there is no intro to sit through.",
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
        "name": "camera",
        "description": (
            "Aim the camera yourself instead of the gameplay camera. The game "
            "recomputes its own camera every frame, so an override is kept and "
            "applied each frame until you drop it with off. pos, look, yaw, "
            "pitch, dYaw, dPitch and fov accumulate: pos then look then rotate "
            "aims like a person. yaw is degrees, 0 = +Y (north), clockwise; "
            "pitch is degrees up. With freecam on, yaw/pitch/dYaw/dPitch drive "
            "the free cam's orbit around the player instead, and orbit/yaw/dist "
            "place it directly (clamped to 2.0 .. 2.0 + zoom); pos/look always "
            "write the matrix override. asPlayer: true with pos is the other "
            "half of that: it moves the player to pos, turns him to yaw and "
            "lets the game's own camera look, then waits for the streamed "
            "models of the new view, because streaming, culling and traffic "
            "follow the player and not the camera matrix. The result says which "
            "path was used and what the game is actually rendering with."
        ),
        "inputSchema": {
            "type": "object",
            "properties": {
                "pos": {"type": "array", "items": {"type": "number"},
                        "minItems": 3, "maxItems": 3,
                        "description": "camera position [x, y, z], or the player's position with asPlayer"},
                "look": {"type": "array", "items": {"type": "number"},
                         "minItems": 3, "maxItems": 3,
                         "description": "point to look at [x, y, z]"},
                "yaw": {"type": "number", "description": "absolute yaw, degrees"},
                "pitch": {"type": "number", "description": "absolute pitch, degrees up"},
                "dYaw": {"type": "number", "description": "turn by this many degrees, like moving the mouse right"},
                "dPitch": {"type": "number", "description": "turn up by this many degrees"},
                "orbit": {"type": "array", "items": {"type": "number"},
                          "minItems": 2, "maxItems": 3,
                          "description": "[yaw, pitch] or [yaw, pitch, dist]: put the free cam camera "
                                         "this angle around the player and let the game keep it there"},
                "dist": {"type": "number", "description": "orbit distance in metres (2.0 .. 2.0 + zoom)"},
                "freecam": {"type": "boolean", "description": "turn the game's free cam on or off"},
                "fov": {"type": "number", "description": "vertical field of view, degrees"},
                "asPlayer": {"type": "boolean",
                             "description": "make pos the player's position and use his own view "
                                            "(pos, yaw, pitch only)"},
                "off": {"type": "boolean", "description": "drop the override and give the camera back"},
            },
        },
    },
    {
        "name": "vehicle",
        "description": (
            "Drive and inspect the car the player is in (or the last one "
            "spawned). action=spawn takes model and either nothing (next to the "
            "player) or x/y/z/heading (dropped exactly there, in the same "
            "heading convention as the camera: 0 = +Y/north, clockwise); it "
            "always leaves exactly one controlled vehicle, taking the player "
            "out of the previous one and deleting it. enter puts the player in "
            "the test vehicle, exit takes him out through the game's own car "
            "exit, delete removes the test vehicle. autopilot x y [speed] hands "
            "the car to the game's own driving AI (player out, AI driver in) and "
            "stops it within 8 m of the point; autopilot off stops it where it "
            "is. repair resets damage, fire "
            "and tyres where the car stands. stop zeroes the speed and releases "
            "the held inputs. speed holds a forward speed in metres per second "
            "until stop or another drive. drive holds analog throttle/steer "
            "[-1..1], optional brake [0..1]; 0 0 releases. handbrake and invuln "
            "take on. info returns handle, model, position, heading, the "
            "measured ground speed, health, whether it is in water, and which "
            "vehicle the player is driving."
        ),
        "inputSchema": {
            "type": "object",
            "properties": {
                "action": {"type": "string",
                           "enum": ["spawn", "enter", "exit", "delete", "autopilot",
                                    "repair", "stop", "speed", "drive", "handbrake",
                                    "invuln", "info"]},
                "model": {"type": "string"},
                "x": {"type": "number"},
                "y": {"type": "number"},
                "z": {"type": "number"},
                "heading": {"type": "number"},
                "speed": {"type": "number", "description": "metres per second"},
                "throttle": {"type": "number"},
                "steer": {"type": "number"},
                "brake": {"type": "number"},
                "on": {"type": "boolean"},
            },
            "required": ["action"],
        },
    },
    {
        "name": "player",
        "description": (
            "Hold the player in the air (hover: true) or give him back to "
            "gravity (hover: false). While hover is on his vertical speed is "
            "zeroed every frame and his z is held at the value it had when "
            "hover was switched on - or at the z a following camera call with "
            "asPlayer sets - so a camera test can sit at a height instead of "
            "falling. The result says where he is and whether he is held."
        ),
        "inputSchema": {
            "type": "object",
            "properties": {
                "hover": {"type": "boolean", "description": "hold the player's height (true) or let him fall (false)"},
            },
            "required": ["hover"],
        },
    },
    {
        "name": "player_invuln",
        "description": "Make the player take no damage (on) or normal damage again (off).",
        "inputSchema": {
            "type": "object",
            "properties": {"on": {"type": "boolean"}},
            "required": ["on"],
        },
    },
    {
        "name": "ped_walk",
        "description": (
            "Walk the player along a world heading (degrees, 0 = +Y/north, "
            "clockwise) until stopped: held, collision-aware, camera aware, so "
            "a test can move a few metres without falling in the sea. stop "
            "releases the walk."
        ),
        "inputSchema": {
            "type": "object",
            "properties": {
                "heading": {"type": "number"},
                "stop": {"type": "boolean"},
            },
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


def log_tail(prefix, count=1):
    """The last lines the bridge logged with this prefix, without the prefix."""
    path = newest_log()
    if path is None:
        return []
    with open(path, "r", encoding="utf-8", errors="replace") as f:
        parts = f.read().split("[DBG]: ")
    return [p.strip() for p in parts if p.startswith(prefix)][-count:]


def log_size():
    """Where the newest log ends, so a caller can wait for what comes next."""
    path = newest_log()
    return os.path.getsize(path) if path else 0


def log_wait(offset, prefix, timeout=8.0):
    """The first line logged after `offset` that carries this prefix.

    The writer puts a timestamp and a [DBG]: marker in front of the message, so
    the prefix is looked for inside the line rather than at its start.
    """
    deadline = time.time() + timeout
    while True:
        path = newest_log()
        text = ""
        if path is not None and os.path.getsize(path) > offset:
            with open(path, "r", encoding="utf-8", errors="replace") as f:
                f.seek(offset)
                text = f.read()
        for line in text.splitlines():
            if prefix in line:
                return line[line.index(prefix):].strip()
        if time.time() > deadline:
            return ""
        time.sleep(0.1)


def camera_summary(camera):
    if not camera:
        return "camera: the state file has none"
    text = ("camera at (%.2f, %.2f, %.2f) yaw %.1f pitch %.1f "
            "forward (%.3f, %.3f, %.3f) fov %.1f override %s"
            % (camera["x"], camera["y"], camera["z"], camera["yaw"],
               camera["pitch"], camera["fx"], camera["fy"], camera["fz"],
               camera["fov"], "on" if camera["override"] else "off"))
    if camera.get("playerView"):
        text += "\nthe view is the player's own (his position, the game's camera)"
    if camera.get("freeCam"):
        text += ("\nfree cam on, orbit %s: yaw %.1f pitch %.1f dist %.2f"
                 % ("held" if camera.get("orbit") else "not set",
                    camera.get("orbitYaw", 0.0), camera.get("orbitPitch", 0.0),
                    camera.get("orbitDist", 0.0)))
    return text


def vehicle_summary(vehicle):
    if not vehicle:
        return "vehicle: none (spawn one, or get the player into one)"
    return ("vehicle %(handle)d %(model)s at (%(x).2f, %(y).2f, %(z).2f) "
            "heading %(heading).1f groundSpeed %(groundSpeed).2f m/s "
            "(body velocity %(speed).2f, forward %(forwardSpeed).2f) "
            "health %(health).0f inWater %(inWater)s upZ %(upZ).2f "
            "status %(status)d invuln %(invuln)s" % vehicle)


def player_vehicle_text(state):
    """What the player is driving, and any second vehicle that claims him."""
    player = state.get("player") or {}
    if not player.get("inVehicle"):
        return "player on foot"
    text = "player drives %s (%s)" % (player.get("inVehicleHandle"),
                                      player.get("inVehicleModel"))
    driven = player.get("drivenVehicles") or []
    if len(driven) > 1:
        text += "  WARNING: %d vehicles have the player as driver: %s" % (
            len(driven), driven)
    return text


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
        send("veh spawn " + args["model"])
        return text_result("spawned " + args["model"] + "\n"
                           + vehicle_summary(read_state().get("testVehicle")))

    if name == "camera":
        if args.get("off"):
            send("cam off")
            return text_result("camera override dropped\n"
                               + camera_summary(read_state().get("camera")))
        if args.get("asPlayer"):
            # The player's own view: his position and the game's own camera,
            # then the bridge's settle wait for the streamed models of it.
            if "pos" not in args:
                raise RuntimeError("asPlayer needs pos [x, y, z]: it moves the player")
            if args.get("look") or args.get("orbit") or args.get("freecam") \
                    or args.get("dYaw") is not None or args.get("dPitch") is not None \
                    or "fov" in args:
                raise RuntimeError("asPlayer takes pos, yaw and pitch only")
            pos = args["pos"]
            if len(pos) != 3:
                raise RuntimeError("pos must be [x, y, z]")
            command = "cam player %g %g %g" % tuple(pos)
            yaw = args.get("yaw")
            if "pitch" in args and yaw is None:
                # the command takes yaw before pitch: keep the yaw the view has
                yaw = read_state().get("camera", {}).get("yaw", 0.0)
            if yaw is not None:
                command += " %g" % yaw
            if "pitch" in args:
                command += " %g" % args["pitch"]
            offset = log_size()
            send(command)
            # the settle report comes a few frames later, once the streamed
            # models of the new view are in
            report = log_wait(offset, "testbridge: cam player:")
            state = read_state()
            return text_result("\n".join([command] + ([report] if report else [])
                                         + [camera_summary(state.get("camera"))]))
        sent = []
        if "freecam" in args:
            sent.append("cam freecam %s" % ("on" if args["freecam"] else "off"))
        if "orbit" in args:
            orbit = args["orbit"]
            if len(orbit) < 2:
                raise RuntimeError("orbit must be [yaw, pitch] or [yaw, pitch, dist]")
            command = "cam orbit " + " ".join("%g" % v for v in orbit[:3])
            if "dist" in args and len(orbit) < 3:
                command += " %g" % args["dist"]
            sent.append(command)
        elif "dist" in args and not any(k in args for k in ("yaw", "pitch", "dYaw", "dPitch")):
            # nothing to orbit the distance to: report rather than guess
            pass
        if "pos" in args:
            pos = args["pos"]
            if len(pos) != 3:
                raise RuntimeError("pos must be [x, y, z]")
            sent.append("cam pos %g %g %g" % tuple(pos))
        if "look" in args:
            look = args["look"]
            if len(look) != 3:
                raise RuntimeError("look must be [x, y, z]")
            sent.append("cam look %g %g %g" % tuple(look))
        if "yaw" in args or "pitch" in args:
            angles = [args.get("yaw"), args.get("pitch")]
            if "dist" in args:
                angles.append(args["dist"])
                sent.append("cam orbit " + " ".join("%g" % a for a in angles))
            else:
                sent.append("cam angle "
                            + " ".join("%g" % a for a in angles if a is not None))
        if "dYaw" in args or "dPitch" in args:
            deltas = [args.get("dYaw"), args.get("dPitch")]
            sent.append("cam rotate "
                        + " ".join("%g" % d for d in deltas if d is not None))
        if "fov" in args:
            sent.append("cam fov %g" % args["fov"])
        for command in sent:
            send(command)
        # the state file carries the camera matrix the game is rendering with,
        # which is how the caller sees what it actually got
        summary = camera_summary(read_state().get("camera"))
        return text_result("\n".join(sent + [summary]) if sent else summary)

    if name == "vehicle":
        action = args.get("action")
        if action == "spawn":
            model = args.get("model")
            if not model:
                raise RuntimeError("vehicle spawn needs a model")
            if "x" in args and "y" in args and "z" in args:
                command = "veh spawn %s %g %g %g %g" % (
                    model, args["x"], args["y"], args["z"], args.get("heading", 0.0))
            else:
                command = "veh spawn " + model
        elif action == "repair":
            command = "veh repair"
        elif action in ("enter", "exit", "delete"):
            command = "veh " + action
        elif action == "autopilot":
            if args.get("off"):
                command = "veh autopilot off"
            elif "x" in args and "y" in args:
                command = "veh autopilot %g %g" % (args["x"], args["y"])
                if "speed" in args:
                    command += " %g" % args["speed"]
            else:
                raise RuntimeError("vehicle autopilot needs x and y, or off")
        elif action == "stop":
            command = "veh stop"
        elif action == "speed":
            if "speed" not in args:
                raise RuntimeError("vehicle speed needs speed (metres per second)")
            command = "veh speed %g" % args["speed"]
        elif action == "drive":
            if "throttle" not in args or "steer" not in args:
                raise RuntimeError("vehicle drive needs throttle and steer")
            command = "veh drive %g %g" % (args["throttle"], args["steer"])
            if "brake" in args:
                command += " %g" % args["brake"]
        elif action in ("handbrake", "invuln"):
            command = "veh %s %s" % (action, "on" if args.get("on", True) else "off")
        elif action == "info":
            send("veh info")
            lines = log_tail("testbridge: veh info", 3)
            state = read_state()
            auto = state.get("autopilot") or {}
            extra = ("autopilot %s: target (%.1f, %.1f) distance %.1f m mission %d cruise %d"
                     % ("active" if auto.get("active") else ("arrived" if auto.get("arrived") else "idle"),
                        auto.get("targetX", 0.0), auto.get("targetY", 0.0),
                        auto.get("distance", 0.0), auto.get("mission", 0),
                        auto.get("cruiseSpeed", 0)))
            return text_result("\n".join(lines + [vehicle_summary(state.get("testVehicle")),
                                                  player_vehicle_text(state), extra]))
        else:
            raise RuntimeError("unknown vehicle action " + str(action))
        send(command)
        state = read_state()
        return text_result(command + "\n"
                           + vehicle_summary(state.get("testVehicle")) + "\n"
                           + player_vehicle_text(state))

    if name == "player":
        if "hover" not in args:
            raise RuntimeError("player needs hover: true or false")
        state = "on" if args["hover"] else "off"
        send("player hover " + state)
        player = read_state().get("player")
        if not player:
            return text_result("player hover %s\nno player" % state)
        text = ("player hover %s\nplayer at (%.2f, %.2f, %.2f)" %
                (state, player["x"], player["y"], player["z"]))
        if player.get("hover"):
            text += ", held at z %.2f" % player.get("hoverZ", player["z"])
        return text_result(text)

    if name == "player_invuln":
        state = "on" if args["on"] else "off"
        send("player invuln " + state)
        return text_result("player invuln " + state)

    if name == "ped_walk":
        if args.get("stop"):
            send("ped stop")
            return text_result("ped stop")
        if "heading" not in args:
            raise RuntimeError("ped_walk needs heading, or stop")
        send("ped walk %g" % args["heading"])
        player = read_state().get("player")
        where = ("%.2f, %.2f, %.2f" % (player["x"], player["y"], player["z"])
                 if player else "unknown")
        return text_result("walking on heading %g, player at (%s)"
                           % (args["heading"], where))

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

    if name == "set_window_title":
        title = str(args.get("title", "")).strip()
        if not title:
            return text_result("set_window_title needs a title")
        send("title " + title)
        return text_result("window title: " + title)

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
