"""Plays SpaceMMO without a player (task 210).

Brings up a whole private game -- its own database, API, dedicated server and clients that draw to no window -- and
drives the clients through USpaceMMOPlaytestDriver, which presses the keys a person would.

    python tools/playtest/playtest.py up [--players 2] [--keep]
    python tools/playtest/playtest.py do A state
    python tools/playtest/playtest.py do A key key=K
    python tools/playtest/playtest.py do A goto target=deposit within=3
    python tools/playtest/playtest.py do A click text=Industry
    python tools/playtest/playtest.py do A shot name=overlay
    python tools/playtest/playtest.py rejoin A 60 0 20.2
    python tools/playtest/playtest.py run smoke
    python tools/playtest/playtest.py solo 59.4 0 20.2      a standalone game too, as player S (once, after `up`)
    python tools/playtest/playtest.py sql "select name from characters"
    python tools/playtest/playtest.py down

NOTHING HERE TOUCHES JOE'S GAME. The database is spacemmo_playtest, the API is on 5091 and the server on 7799, where
his are spacemmo, 5080 and 7777; its accounts are made for the run. Both programs run from the editor's build, so
there is nothing to cook: compile, then `up`. That also means it says nothing about a cook -- only
scripts/host-dedicated.bat and a re-cook do.

Everything a run leaves is under client/Saved/Playtest, which git ignores.
"""

import argparse
import contextlib
import importlib.util
import json
import os
import pathlib
import re
import secrets
import shutil
import subprocess
import sys
import time
import urllib.error
import urllib.request

ROOT = pathlib.Path(__file__).resolve().parents[2]
EDITOR = pathlib.Path("D:/Programming/UnrealEngineSource/Engine/Binaries/Win64/UnrealEditor-Cmd.exe")
PSQL = pathlib.Path("C:/Program Files/PostgreSQL/17/bin/psql.exe")
PROJECT = ROOT / "client" / "SpaceMMO.uproject"
RUN = ROOT / "client" / "Saved" / "Playtest"
LOGS = ROOT / "client" / "Saved" / "Logs"
SESSION = RUN / "session.json"

# Joe's remembered sign-in, which every client shares.
REMEMBERED = ROOT / "client" / "Saved" / "session.txt"

API = "http://localhost:5091"
SERVER_PORT = 7799
DATABASE = "spacemmo_playtest"

# Long, because a cold start loads the engine off a hard disk: five minutes has been measured (task 208).
START_SECONDS = 600

# No editor Python: it holds the game up for minutes loading add-ons no game uses.
COMMON = ["-unattended", "-nopause", "-nosplash", "-DisablePython", f"-BackendUrl={API}"]

HIDDEN = subprocess.CREATE_NO_WINDOW | subprocess.CREATE_NEW_PROCESS_GROUP


class PlaytestError(Exception):
    """Something the run cannot go on without."""


# ---------------------------------------------------------------------------------------------------------------------
# The game


def connection(database):
    """The local development connection, pointed at another database. Never printed."""
    text = (ROOT / "services/SpaceMMO.Api/appsettings.json").read_text(encoding="utf-8")
    found = re.search(r'"SpaceMmo"\s*:\s*"([^"]+)"', text)
    if not found:
        raise PlaytestError("appsettings.json has no SpaceMmo connection string")
    parts = dict(part.split("=", 1) for part in found.group(1).split(";") if part)
    parts["Database"] = database
    return parts


def sql(query, database=DATABASE):
    if database != DATABASE and database != "postgres":
        raise PlaytestError(f"a playtest has no business in {database}")
    parts = connection(database)
    done = subprocess.run(
        [str(PSQL), "-h", parts["Host"], "-p", parts["Port"], "-U", parts["Username"], "-d", database,
         "-v", "ON_ERROR_STOP=1", "-A", "-t", "-F", "\t", "-c", query],
        env={**os.environ, "PGPASSWORD": parts["Password"]}, capture_output=True, text=True, encoding="utf-8")
    if done.returncode != 0:
        raise PlaytestError(f"psql: {done.stderr.strip()}")
    return [line.split("\t") for line in done.stdout.splitlines() if line]


def post(path, body, token=None):
    headers = {"Content-Type": "application/json"}
    if token:
        headers["Authorization"] = f"Bearer {token}"
    request = urllib.request.Request(API + path, json.dumps(body).encode(), headers)
    with urllib.request.urlopen(request, timeout=30) as answer:
        return json.load(answer)


def answering():
    with contextlib.suppress(urllib.error.URLError, OSError):
        with urllib.request.urlopen(API + "/health", timeout=3):
            return True
    return False


def start(args, cwd=ROOT, env=None, out=None):
    sink = open(out, "w", encoding="utf-8") if out else subprocess.DEVNULL
    return subprocess.Popen([str(a) for a in args], cwd=str(cwd), env={**os.environ, **(env or {})},
                            stdin=subprocess.DEVNULL, stdout=sink, stderr=subprocess.STDOUT, creationflags=HIDDEN)


def running(pid, image):
    """This process, and not another that has been given its number since."""
    listed = subprocess.run(["tasklist", "/FI", f"PID eq {pid}", "/FO", "CSV", "/NH"], capture_output=True, text=True)
    return f'"{image.lower()}"' in listed.stdout.lower()


def read_log(path):
    try:
        with open(path, encoding="utf-8", errors="replace") as handle:
            return handle.read()
    except OSError:
        return ""


def wait_for(what, ready, process=None, seconds=START_SECONDS):
    began = time.time()
    while time.time() - began < seconds:
        found = ready()
        if found:
            print(f"  {what}: {time.time() - began:.0f} s", flush=True)
            return found
        if process is not None and process.poll() is not None:
            raise PlaytestError(f"{what}: it exited with {process.returncode}")
        time.sleep(1)
    raise PlaytestError(f"{what}: not in {seconds} s")


def session():
    if not SESSION.exists():
        raise PlaytestError("no playtest is up; run: python tools/playtest/playtest.py up")
    return json.loads(SESSION.read_text(encoding="utf-8"))


def save(state):
    RUN.mkdir(parents=True, exist_ok=True)
    SESSION.write_text(json.dumps(state, indent=1), encoding="utf-8")


def down():
    if not SESSION.exists():
        print("nothing is up")
        return
    # By process id and never by name: Joe's own editor, clients and API may be running.
    for what, (pid, image) in reversed(list(session()["processes"].items())):
        if running(pid, image):
            subprocess.run(["taskkill", "/PID", str(pid), "/T", "/F"], capture_output=True)
            print(f"stopped {what}")
    SESSION.unlink()


def up(players, keep, races):
    if SESSION.exists():
        down()
    if answering():
        raise PlaytestError(f"something is already answering at {API}")

    for old in RUN.glob("client-*"):
        shutil.rmtree(old)
    RUN.mkdir(parents=True, exist_ok=True)

    state = {"processes": {}, "players": {}}
    save(state)

    print("the API:", flush=True)
    built = subprocess.run(
        ["dotnet", "build", "services/SpaceMMO.Api", "-v", "q", "--nologo", f"-p:BaseOutputPath={RUN / 'api'}/"],
        cwd=ROOT, capture_output=True, text=True)
    if built.returncode != 0:
        raise PlaytestError("the API does not build:\n" + built.stdout[-3000:])
    binary = next((RUN / "api").rglob("SpaceMMO.Api.dll"))

    secret = RUN / "service-secret.txt"
    secret.write_text(secrets.token_urlsafe(32), encoding="ascii")

    env = {
        "ASPNETCORE_ENVIRONMENT": "Development",
        "ASPNETCORE_URLS": API,
        "ConnectionStrings__SpaceMmo": ";".join(f"{k}={v}" for k, v in connection(DATABASE).items()),
        # Joe's own is in user secrets, which outrank a file; this outranks those.
        "SpaceMMO__ServiceSecret": secret.read_text(encoding="ascii"),
        # Its own, because a sign-in is only a signature: on Joe's key, a token made here would open his game as
        # whoever has the same account number there.
        "Auth__SigningKey": secrets.token_urlsafe(48),
        "Logging__File__Path": str(RUN / "Api.log"),
        # The running server reads this one; naming both keeps the two ends on one credential.
        "SPACEMMO_SERVICE_SECRET_FILE": str(secret),
    }
    home = ROOT / "services/SpaceMMO.Api"

    if not keep:
        sql(f"drop database if exists {DATABASE} with (force)", database="postgres")
    seeded = subprocess.run(["dotnet", str(binary), "--seed"], cwd=home, env={**os.environ, **env},
                            capture_output=True, text=True)
    if seeded.returncode != 0:
        raise PlaytestError("seeding failed:\n" + (seeded.stdout + seeded.stderr)[-3000:])

    (RUN / "Api.log").unlink(missing_ok=True)
    api = launched(state, "api", start(["dotnet", binary], home, env, RUN / "api-console.log"), "dotnet.exe")
    wait_for("answering", answering, api, 60)

    for number in range(players):
        name = "AB"[number] if number < 2 else chr(ord("A") + number)
        folder = RUN / f"client-{name}"
        folder.mkdir()
        # One account per player, which is also one character in the world per account (199).
        email = f"playtest-{name.lower()}-{secrets.token_hex(4)}@local.test"
        password = secrets.token_urlsafe(18)
        token = post("/accounts/register", {"email": email, "password": password})["token"]
        race = races[number] if number < len(races) else 0
        made = post("/characters", {"name": f"Tester {name}{secrets.token_hex(2)}", "race": race}, token)
        (folder / "login.txt").write_text(f"{email}\n{password}\n", encoding="ascii")
        state["players"][name] = {"character": made["id"], "name": made["name"], "folder": str(folder)}
    save(state)

    print("the server:", flush=True)
    log = LOGS / "PlaytestServer.log"
    log.unlink(missing_ok=True)
    server = launched(state, "server", start(
        [EDITOR, PROJECT, "-server", f"-port={SERVER_PORT}", *COMMON, "-log=PlaytestServer.log"], env=env), EDITOR.name)
    # The frame watch's own summary: the world is ticking, rather than a socket being open in a server still loading.
    wait_for("ticking", lambda: "FRAMES: " in read_log(log), server)

    join(state, list(state["players"]))
    print("up:", ", ".join(f"{n} is {p['name']}" for n, p in state["players"].items()))


def solo(place):
    """Starts a standalone game -- no server; it is its own, as scripts/play.bat is -- as a new playtest player, S.

    It spawns and thinks for the creatures itself, which a client never does. Same API, accounts and secret as `up`, so
    it needs a playtest to be up, and `down` stops it with the rest. Started standing at place (system km)."""
    state = session()
    name = "S"
    if f"client {name}" in state["processes"]:
        pid, image = state["processes"][f"client {name}"]
        if running(pid, image):
            raise PlaytestError("a standalone game is already running; `down` stops it")

    folder = RUN / f"client-{name}"
    shutil.rmtree(folder, ignore_errors=True)
    folder.mkdir(parents=True)
    email = f"playtest-{name.lower()}-{secrets.token_hex(4)}@local.test"
    password = secrets.token_urlsafe(18)
    token = post("/accounts/register", {"email": email, "password": password})["token"]
    made = post("/characters", {"name": f"Tester {name}{secrets.token_hex(2)}", "race": 0}, token)
    (folder / "login.txt").write_text(f"{email}\n{password}\n", encoding="ascii")
    state["players"][name] = {"character": made["id"], "name": made["name"], "folder": str(folder)}
    save(state)

    x, y, z = place
    sql(f"update characters set last_system_x={x}, last_system_y={y}, last_system_z={z}, last_seen_flying=false, "
        f"docked_station_id=null where id={made['id']}")

    remembered = REMEMBERED.read_bytes() if REMEMBERED.exists() else None
    log = LOGS / f"Playtest{name}.log"
    log.unlink(missing_ok=True)
    secret = RUN / "service-secret.txt"
    process = launched(state, f"client {name}", start([
        EDITOR, PROJECT, "-game", "-RenderOffscreen", "-windowed", "-ResX=1280", "-ResY=720", "-nosound", *COMMON,
        f"-BackendLoginFile={folder}/login.txt", f"-PlaytestDir={folder}", f"-log=Playtest{name}.log"],
        env={"SPACEMMO_SERVICE_SECRET_FILE": str(secret)}), EDITOR.name)

    # Before anything else: that it is talking to the playtest's API as the playtest's player, and nobody else.
    line = wait_for("the command line", lambda: re.search(r"LogInit: Command Line:.*", read_log(log)), process, 300)
    if f"-BackendUrl={API}" not in line.group(0) or "-BackendLoginFile=" not in line.group(0):
        down()
        raise PlaytestError("the standalone game's command line lost the playtest's API or login; stopped it")

    client = Client(name)
    wait_for(f"{name} standing in the world",
             lambda: (lambda got: got["me"].get("name") == made["name"])(client.state(seconds=START_SECONDS)), process)
    client.console("t.MaxFPS 60")
    if remembered != (REMEMBERED.read_bytes() if REMEMBERED.exists() else None):
        raise PlaytestError(f"a playtest account has been remembered in {REMEMBERED}: Joe's game would start as it")
    print(f"standalone: {name} is {made['name']}")


def launched(state, what, process, image):
    state["processes"][what] = [process.pid, image]
    save(state)
    return process


def rejoin(name, place=None):
    """Quits this player's game and starts it again, at another place (system km) if one is given."""
    state = session()
    pid, image = state["processes"][f"client {name}"]
    with contextlib.suppress(PlaytestError):
        # Quit and not killed, so the server hears at once and has written where they were before that is changed.
        Client(name).send("console", 5, command="quit")
    wait_for(f"{name} has quit", lambda: not running(pid, image), seconds=60)
    time.sleep(3)

    if place is not None:
        x, y, z = place
        sql(f"update characters set last_system_x={x}, last_system_y={y}, last_system_z={z}, last_seen_flying=false, "
            f"docked_station_id=null where id={state['players'][name]['character']}")

    # Commands are counted from one by each run of the game, which would otherwise play the last one's back.
    for box in ("in", "out"):
        shutil.rmtree(RUN / f"client-{name}" / box, ignore_errors=True)
    join(state, [name])


def join(state, names):
    """Starts these clients together, then waits for each to be standing in the world as its own character."""
    print("the clients:", flush=True)
    processes = {}
    remembered = REMEMBERED.read_bytes() if REMEMBERED.exists() else None
    for name in names:
        player = state["players"][name]
        (LOGS / f"Playtest{name}.log").unlink(missing_ok=True)
        processes[name] = launched(state, f"client {name}", start([
            EDITOR, PROJECT, f"127.0.0.1:{SERVER_PORT}", "-game", "-RenderOffscreen", "-windowed", "-ResX=1280",
            "-ResY=720", "-nosound", *COMMON, f"-BackendLoginFile={player['folder']}/login.txt",
            f"-PlaytestDir={player['folder']}", f"-log=Playtest{name}.log"]), EDITOR.name)

    for name in names:
        player = state["players"][name]
        client = Client(name)

        def standing():
            got = client.state(seconds=START_SECONDS)
            # By name: the id stays on the server, which tells a client only what other players may see.
            return got["on_server"] and got["me"].get("name") == player["name"]

        wait_for(f"{name} standing in the world", standing, processes[name])
        # Nobody is watching, so it need not race: two clients, a server and a build share this machine.
        client.console("t.MaxFPS 30")

    if remembered != (REMEMBERED.read_bytes() if REMEMBERED.exists() else None):
        raise PlaytestError(f"a playtest account has been remembered in {REMEMBERED}: Joe's game would start as it")


# ---------------------------------------------------------------------------------------------------------------------
# A player


class Client:
    """One player at the keys."""

    def __init__(self, name):
        self.name = name
        self.folder = RUN / f"client-{name}"
        self.log = LOGS / f"Playtest{name}.log"

    def send(self, verb, patience=60, **fields):
        """One command, and its answer whether or not it worked."""
        inbox, outbox = self.folder / "in", self.folder / "out"
        inbox.mkdir(exist_ok=True)
        number = 1 + max((int(p.stem) for p in inbox.glob("*.json")), default=0)
        part = inbox / f"{number:06d}.part"
        part.write_text(json.dumps({"verb": verb, **fields}), encoding="utf-8")
        part.rename(inbox / f"{number:06d}.json")

        answer = outbox / f"{number:06d}.json"
        began = time.time()
        while not answer.exists():
            if time.time() - began > patience:
                raise PlaytestError(f"{self.name} never answered '{verb}'; see {self.log}")
            time.sleep(0.03)
        return json.loads(answer.read_text(encoding="utf-8-sig"))

    def do(self, verb, patience=60, **fields):
        """One command that has to work."""
        got = self.send(verb, patience, **fields)
        if not got["ok"]:
            raise PlaytestError(f"{self.name}: {verb} {fields}: {got['why']}")
        return got

    def state(self, seconds=60):
        return self.do("state", seconds)

    @property
    def me(self):
        return self.state()["me"]

    def rejoin(self, place=None):
        rejoin(self.name, place)

    def key(self, key, held=0.1):
        return self.do("key", held + 60, key=key, seconds=held)

    def press(self, key):
        return self.do("key", key=key, edge="down")

    def release(self, key):
        return self.do("key", key=key, edge="up")

    def goto(self, target, within=3.0, limit=120, sprint=False):
        return self.do("goto", limit + 60, target=target, within=within, seconds=limit, sprint=sprint)

    def face(self, target):
        return self.do("face", target=target)

    def click(self, text, nth=1):
        return self.do("click", text=text, nth=nth)

    def fire(self, hold=0.0):
        return self.do("fire", hold + 60, hold=hold)

    def console(self, command):
        return self.do("console", command=command)["output"]

    def shot(self, name, over=None):
        """A picture, with the mouse over something if it is named."""
        return self.do("shot", name=name, **({"text": over} if over else {}))["path"]

    def words(self):
        """Everything written on the screen."""
        return [t["text"] for t in self.state()["texts"]]

    def sees(self, text):
        return any(text.lower() in w.lower() for w in self.words())

    def near(self, kind):
        return [n for n in self.state()["near"] if n["kind"] == kind]

    def until(self, ready, seconds=15, every=0.25):
        """What ready(state) came to, once it is true; or None, after that long."""
        began = time.time()
        while time.time() - began < seconds:
            found = ready(self.state())
            if found:
                return found
            time.sleep(every)
        return None

    def until_seen(self, text, seconds=15):
        return self.until(lambda s: any(text.lower() in t["text"].lower() for t in s["texts"]), seconds)

    def logged(self, pattern):
        return re.findall(pattern, read_log(self.log))


class Playtest:
    """What a scenario is handed: the players, and somewhere to say how it went."""

    def __init__(self, name):
        self.name = name
        self.players = {n: Client(n) for n in session()["players"]}
        self.checks = []
        self.shots = []

    def __getattr__(self, name):
        with contextlib.suppress(KeyError):
            return self.__dict__["players"][name]
        raise AttributeError(name)

    def server_logged(self, pattern):
        return re.findall(pattern, read_log(LOGS / "PlaytestServer.log"))

    def check(self, what, passed, detail=""):
        self.checks.append({"what": what, "passed": bool(passed), "detail": str(detail)})
        print(f"  {'PASS' if passed else 'FAIL'}  {what}{f'  ({detail})' if detail != '' else ''}", flush=True)
        return bool(passed)

    def shot(self, player, name, over=None):
        path = getattr(self, player).shot(f"{self.name}-{name}", over)
        self.shots.append(path)
        return path


def run(names):
    failed = 0
    folder = pathlib.Path(__file__).parent / "scenarios"
    for name in names or sorted(p.stem for p in folder.glob("*.py")):
        spec = importlib.util.spec_from_file_location(name, folder / f"{name}.py")
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        test = Playtest(name)
        print(f"{name}: {(module.__doc__ or '').strip().splitlines()[0]}", flush=True)
        try:
            module.run(test)
        except PlaytestError as stopped:
            test.check("ran to the end", False, stopped)
            with contextlib.suppress(PlaytestError):
                test.shot(next(iter(test.players)), "stopped")
        # A scenario that checked nothing has said nothing, whatever it looked like doing it.
        if not test.checks:
            test.check("checked anything", False)
        failed += sum(not c["passed"] for c in test.checks)
        (RUN / f"report-{name}.json").write_text(
            json.dumps({"checks": test.checks, "shots": test.shots}, indent=1), encoding="utf-8")
        for path in test.shots:
            print(f"  picture: {path}")
    print("PASS" if failed == 0 else f"FAIL: {failed} check(s)")
    return failed


# ---------------------------------------------------------------------------------------------------------------------


def value(text):
    with contextlib.suppress(ValueError):
        return json.loads(text)
    return text


def brief(state):
    """A state as a person would take it in."""
    print(json.dumps(state["me"]))
    print("cursor" if state["cursor"] else "no cursor", "| on the server" if state["on_server"] else "| NOT on a server")
    for text in state["texts"]:
        kind = "" if not text.get("button") else " [button]" if text["enabled"] else " [button, greyed]"
        print(f"  {text['x']:5} {text['y']:5}  {text['text']!r}{kind}")
    for near in state["near"]:
        print(f"  {near['metres']:9.1f} m  {near['turn']:+4d} deg  {near['kind']} {near['key']} {near['name']}")


def main():
    # The character names and the HUD hold more than this console's own code page does.
    sys.stdout.reconfigure(encoding="utf-8")
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    verbs = parser.add_subparsers(dest="verb", required=True)
    start_it = verbs.add_parser("up")
    start_it.add_argument("--players", type=int, default=1)
    start_it.add_argument("--keep", action="store_true", help="keep the database of the last run")
    start_it.add_argument("--races", type=int, nargs="*", default=[], help="0 human, 1 Martian, 2 elf, 3 orc")
    verbs.add_parser("down")
    act = verbs.add_parser("do")
    act.add_argument("player")
    act.add_argument("what")
    act.add_argument("fields", nargs="*", help="name=value")
    again = verbs.add_parser("rejoin", help="quit and start again, at x y z in system km if given")
    again.add_argument("player")
    again.add_argument("place", type=float, nargs="*")
    alone = verbs.add_parser("solo", help="a standalone game as player S, standing at x y z in system km")
    alone.add_argument("place", type=float, nargs=3)
    verbs.add_parser("run").add_argument("names", nargs="*")
    verbs.add_parser("sql").add_argument("query")
    args = parser.parse_args()

    try:
        if args.verb == "up":
            up(args.players, args.keep, args.races)
        elif args.verb == "down":
            down()
        elif args.verb == "rejoin":
            rejoin(args.player, args.place or None)
        elif args.verb == "solo":
            solo(args.place)
        elif args.verb == "run":
            return 1 if run(args.names) else 0
        elif args.verb == "sql":
            for row in sql(args.query):
                print("\t".join(row))
        else:
            session()
            fields = {k: value(v) for k, v in (f.split("=", 1) for f in args.fields)}
            limit = float(fields.get("seconds", 0) or 0) + 180
            got = Client(args.player).send(args.what, limit, **fields)
            if args.what == "state" and got["ok"]:
                brief(got)
            else:
                print(json.dumps(got))
            return 0 if got["ok"] else 1
    except PlaytestError as stopped:
        print(f"FAIL: {stopped}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
