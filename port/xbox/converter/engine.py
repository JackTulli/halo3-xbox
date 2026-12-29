"""The converter's work: from the player's Halo 3 for Xbox 360 to a disc (and/or a hard-disk folder) for the
original Xbox.

    1. the salt from the disc's default.xex (xex_salt.py)
    2. the shared maps out of the disc (shared, campaign, mainmenu)
    3. each map converted (port/xbox/tools/h3x_resources.py, the recipes of recipes.py) and its sound bank made
       (h3x_sound.py) beside it, each in a process of its own, several maps at once (lanes.py: one for every two
       processors, as far as the memory and the disk go); a finished map is kept in the work folder with a stamp, so a
       run that stops can be started again and goes on where it was
    4. the disc: the console program (default.xbe), its settings (halo3-xbox.txt), the retail files every disc
       carries and the converted maps, written as an XISO (xiso_write.py) and/or copied into a folder
"""

import hashlib
import io
import json
import os
import shutil
import signal
import struct
import subprocess
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))


def payload_root():
    """Where the converter's files are: port/xbox of the repository, or of the package's own folder when frozen
    (the tools read port/data/cache_swap_tables.inc beside it; programs/ and lib/ are the package's)."""
    if getattr(sys, "frozen", False):
        return os.path.join(getattr(sys, "_MEIPASS", os.path.dirname(sys.executable)), "port", "xbox")
    return os.path.dirname(HERE)


ROOT = payload_root()
TOOLS = os.path.join(ROOT, "tools")
TOOLS64 = os.path.join(ROOT, "tools64")     # (recipes.map_tool: the 64 MB maps' own h3x_resources.py and modules)
sys.path.insert(0, TOOLS)
sys.path.insert(0, HERE)

import disc_source  # noqa: E402
import lanes        # noqa: E402
import recipes      # noqa: E402
import xex_salt     # noqa: E402
import xiso_write   # noqa: E402

KNOWN_XEX = {"927a8c49062a55179d84116e33f8a5a0b3db13c1"}   # (SHA-1 of the retail disc's default.xex)
RETAIL_DIGEST_AT = 0x2FBC   # xbox_disc.py: "H3XD" and the retail map's digest in a converted map's header
RETAIL_DIGEST_MAGIC = b"H3XD"
# Halo 3's title ID in the program's certificate, as port/xbox/build/link-xbox.sh writes it (xbe_flags.py); the
# programs in programs/ were built before that and carry nxdk's FFFF0002, which every nxdk program shares. The
# game's save drives do not depend on it (nx_kernel.c mounts T: and U: at E:\TDATA\4d5307e6 and E:\UDATA\4d5307e6).
TITLE_ID = 0x4D5307E6
MB = 1 << 20

# about how long each step takes with two processes for the map (seconds, on a laptop's Core i7-7500U), for the time left
# before a run has measured its own
REFERENCE_SECONDS = {
    "mainmenu": 30, "riverworld": 75, "chill": 150, "snowbound": 90, "isolation": 155, "construct": 115,
    "salvation": 120, "guardian": 140, "cyberdyne": 130, "shrine": 175, "deadlock": 125, "zanzibar": 145,
    "005_intro": 240, "010_jungle": 850, "020_base": 520, "030_outskirts": 480, "040_voi": 560, "050_floodvoi": 600,
    "070_waste": 800, "100_citadel": 900, "110_hc": 700, "120_halo": 650, "130_epilogue": 300,
}
BANK_SECONDS_PER_RETAIL_MB = 0.35
PACK_SECONDS = {"lossy": 50, "lossless": 10}    # h3x_animpack.py after each map (codec 10 / codec 9)
CAMPAIGN_PACK_SECONDS = 130                     # ... after a 64 MB console's campaign level (codec 10, long cutscenes)
PLANT_SECONDS = 10                              # h3x_plants.py after that
# the most memory (MB) that making a map takes with its sound bank beside it, and what each process of its pools adds:
# measured with two processes, multiplayer maps took up to 1490 and campaign levels up to 2150; a level's skies take 640 each
MAP_MEMORY_MB = {"multiplayer": (1000, 250), "campaign": (1400, 650)}
WORKER_PRIORITY = 0x00004000                    # Windows: BELOW_NORMAL_PRIORITY_CLASS (the PC stays usable meanwhile)


class ConvertError(Exception):
    pass


class Cancelled(Exception):
    pass


class Job:
    """What to make."""

    def __init__(self, source, console=128, cpu=733, campaign=True, multiplayer=True, iso=None, folder=None,
                 work=None, keep_work=True, jobs=None, hd=False, at_once=None):
        self.source = source
        self.console = console
        self.hd = hd and console == 128     # 720p: HALO3_XBOX_720P=1 in halo3-xbox.txt
        self.cpu = cpu if console == 128 else 733
        self.campaign = campaign
        self.multiplayer = multiplayer
        self.iso = iso
        self.folder = folder
        self.work = work
        self.keep_work = keep_work
        self.jobs = jobs            # processes for each map's pools; None: the processors shared between the maps
        self.at_once = at_once      # maps at once; None: as many as this computer has room for

    def maps(self):
        return recipes.maps_for(self.console, self.campaign, self.multiplayer)


def default_work_folder(job):
    base = os.path.dirname(os.path.abspath(job.iso or job.folder or job.source))
    return os.path.join(base, "halo3-xbox-work")


def free_bytes(path):
    path = os.path.abspath(path)
    while not os.path.exists(path):
        parent = os.path.dirname(path)
        if parent == path:
            break
        path = parent
    try:
        return shutil.disk_usage(path).free
    except OSError:
        return None


def drive_of(path):
    path = os.path.abspath(path)
    while not os.path.exists(path):
        parent = os.path.dirname(path)
        if parent == path:
            break
        path = parent
    try:
        return os.stat(path).st_dev
    except OSError:
        return path


def map_memory(name, processes=lanes.CORES_PER_MAP):
    tool, each = MAP_MEMORY_MB["campaign" if name in dict(recipes.CAMPAIGN) else "multiplayer"]
    return tool + each * processes


def maps_at_once(job):
    """How many maps this computer makes at once: the job's own number, else what lanes.py works out."""
    maps = job.maps()
    return max(1, min(job.at_once, len(maps))) if job.at_once else lanes.maps_at_once([map_memory(m) for m in maps])


def lane_bytes(job, disc, count):
    """The disk space of `count` maps in work: each one's retail map and the copies of the new one between the steps."""
    each = [(disc.size(f"maps/{m}.map") if disc is not None and disc.has(f"maps/{m}.map") else 520 * MB)
            * (m not in recipes.SHARED_MAPS) + 2 * recipes.SIZES_MB[m][0] * MB for m in job.maps()]
    return sum(sorted(each, reverse=True)[:count])


def space_needed(job, disc=None, count=1):
    """{folder: bytes} that a run needs free (work folder, disc image's folder, hard-disk folder), with `count` maps
    in work at once."""
    maps = job.maps()
    converted = sum(sum(recipes.SIZES_MB[m]) for m in maps) * MB
    retail_files = 300 * MB + (8 * 1024 * 1024 + 2 * MB)   # default.xex, shared.map, fonts, pictures; the program
    shared = 800 * MB
    if disc is not None:
        shared = sum(disc.size(f"maps/{m}.map") for m in recipes.SHARED_MAPS if disc.has(f"maps/{m}.map"))
    work = job.work or default_work_folder(job)
    need = {}

    def add(folder, amount):
        key = drive_of(folder)
        need.setdefault(key, [folder, 0])
        need[key][1] += amount

    add(work, converted + shared + lane_bytes(job, disc, count) + 100 * MB)
    if job.iso:
        add(os.path.dirname(os.path.abspath(job.iso)), converted + retail_files)
    if job.folder:
        add(job.folder, converted + retail_files)
    return {folder: amount for folder, amount in need.values()}


def worker_command(tool, args):
    """The command that runs port/xbox/tools/<tool>.py with args in a process of its own."""
    if getattr(sys, "frozen", False):
        return [sys.executable, "--worker", tool] + list(args)
    return [sys.executable, os.path.join(HERE, "converter_main.py"), "--worker", tool] + list(args)


def painter_ready():
    """Whether numpy and Pillow are there, which paint the campaign's skies (tools/h3x_skybake.py)."""
    import importlib.util
    return all(importlib.util.find_spec(name) is not None for name in ("numpy", "PIL"))


LIBRARY_SUFFIX = {"win32": ".dll", "darwin": ".dylib"}.get(sys.platform, ".so")


def prebuilt_library(name):
    """A library the package carries (port/xbox/lib) that loads on this computer, or None."""
    path = os.path.join(ROOT, "lib", name + LIBRARY_SUFFIX)
    if not os.path.exists(path):
        return None
    try:
        import ctypes
        ctypes.CDLL(path)
        return path
    except OSError:     # (built for another system: the converter builds its own)
        return None


def sound_library(folder):
    """The sound decoder library: the package's, else built into folder with the C compiler (as h3x_sound.py does, but
    once, before several maps want it at the same time). None if neither (h3x_sound.py then says why)."""
    path = prebuilt_library("h3x_sound_dsp")
    if path:
        return path
    audio = os.path.join(ROOT, "..", "sdk", "audio")
    sources = [os.path.join(TOOLS, "h3x_sound_dsp.c"), os.path.join(audio, "xma_decoder.c")]
    out = os.path.join(folder, "h3x_sound_dsp" + LIBRARY_SUFFIX)
    try:
        if not os.path.exists(out) or any(os.path.getmtime(s) > os.path.getmtime(out) for s in sources):
            subprocess.run(["cc", "-O2", "-shared", "-fPIC", "-DPORT_MS_ABI=", "-I", audio, "-o", out] + sources + ["-lm"],
                           check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        return out
    except (OSError, subprocess.CalledProcessError):
        return None


def deflate_library(folder):
    """The page compressor (h3x_deflate.c with zlib 1.3, so that every computer writes the same bytes): the
    package's, else built into folder with the C compiler (cc). None if neither (then Python's own zlib)."""
    path = prebuilt_library("h3x_deflate")
    if path:
        return path
    zlib_dir = os.path.join(TOOLS, "zlib")
    sources = [os.path.join(TOOLS, "h3x_deflate.c")] + \
        [os.path.join(zlib_dir, f + ".c") for f in ("adler32", "crc32", "deflate", "trees", "zutil")]
    out = os.path.join(folder, "h3x_deflate" + LIBRARY_SUFFIX)
    try:
        if not os.path.exists(out) or any(os.path.getmtime(s) > os.path.getmtime(out) for s in sources):
            subprocess.run(["cc", "-O2", "-ffp-contract=off", "-shared", "-fPIC", "-I", zlib_dir, "-o", out] + sources
                           + ["-lm"], check=True,
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        return out
    except (OSError, subprocess.CalledProcessError):
        return None


def format_seconds(seconds):
    seconds = int(max(0, seconds))
    if seconds >= 3600:
        return f"{seconds // 3600} h {seconds % 3600 // 60:02d} min"
    if seconds >= 60:
        return f"{seconds // 60} min"
    return f"{seconds} s"


class Converter:
    """Runs a Job; report(event, **fields) is called from the converter's thread:
        log(text), step(text, index, count): what goes on now, index of the count maps done;
        progress(fraction, seconds_left), done(outputs), failed(message)."""

    def __init__(self, job, report=None):
        self.job = job
        self.report = report or (lambda event, **fields: None)
        self._cancel = threading.Event()
        self._processes = set()     # the tools that run now
        self._lock = threading.Lock()
        self.work = os.path.abspath(job.work or default_work_folder(job))
        self.retail_dir = os.path.join(self.work, "retail")
        self.maps_dir = os.path.join(self.work, f"maps-{job.console}mb")
        self.banks_dir = os.path.join(self.work, "banks")
        self.logs_dir = os.path.join(self.work, "logs")
        self.started = None
        self.total_weight = 0.0  # seconds expected, all steps
        self.done_weight = 0.0
        self.disc_weight = 0.0   # (writing the disc and the folder, after the maps)
        self.measured = []       # (expected, actual) of finished steps
        self.step_started = None
        self.step_weight = 0.0
        self.runner = None       # lanes.Runner while the maps are made
        self.count = 1           # maps at once
        self.shown = 0.0         # the fraction shown last
        self.cores = lanes.processors()
        self.deflate_lib = self.sound_lib = None

    # --- control ------------------------------------------------------------------------------------------

    def cancel(self):
        self._cancel.set()
        with self._lock:
            running = list(self._processes)
        for process in running:
            if process.poll() is None:
                _kill_tree(process)

    def cancelled(self):
        return self._cancel.is_set()

    def check(self):
        if self._cancel.is_set():
            raise Cancelled()

    def log(self, text):
        self.report("log", text=text)

    # --- progress ----------------------------------------------------------------------------------------

    def _rate(self):
        """Actual / expected seconds so far (this PC against the reference)."""
        expected = sum(e for e, _ in self.measured)
        actual = sum(a for _, a in self.measured)
        rate = actual / expected if expected >= 60 else lanes.slowdown(self.count)
        runner = self.runner
        if runner is not None:      # (a map that takes longer than that shows it before it is done)
            rate = max([rate] + [(time.time() - t.started) / t.weight for t in list(runner.running)
                                 if t.started and t.weight])
        return max(0.2, min(10.0, rate))

    def _progress(self):
        total, rate, now = self.total_weight or 1.0, self._rate(), time.time()
        inside = 0.0
        if self.step_started is not None and self.step_weight:
            inside = min(0.95, (now - self.step_started) / (self.step_weight * rate)) * self.step_weight
        runner = self.runner
        if runner is None:
            left = (total - self.done_weight - inside) * rate
        else:
            for task in list(runner.running):
                if task.started and task.weight:
                    inside += min(0.95, (now - task.started) / (task.weight * rate)) * task.weight
            left = runner.seconds_left(rate) + self.disc_weight * rate
        self.shown = max(self.shown, min(1.0, (self.done_weight + inside) / total))    # (the bar never goes back)
        self.report("progress", fraction=self.shown, seconds_left=left)

    def _ticker(self):
        while not self._finished.wait(1.0):
            self._progress()

    def _begin(self, weight):
        self.step_started = time.time()
        self.step_weight = weight

    def _end(self, weight):
        self.done_weight += weight
        self.step_started = None
        self.step_weight = 0.0
        self._progress()

    def _step(self, text, index=0, count=0):
        self.report("step", text=text, index=index, count=count)

    # --- the run -----------------------------------------------------------------------------------------

    def run(self):
        self._finished = threading.Event()
        ticker = threading.Thread(target=self._ticker, daemon=True)
        try:
            self.started = time.time()
            ticker.start()
            outputs = self._run()
            self.report("done", outputs=outputs, seconds=time.time() - self.started)
            return outputs
        except Cancelled:
            self.report("failed", message="Stopped. The maps already converted are kept: start again to go on.")
        except Exception as e:   # (shown to the player; the log has the details)
            if self._cancel.is_set():
                self.report("failed", message="Stopped. The maps already converted are kept: start again to go on.")
                return None
            import traceback
            self.log(traceback.format_exc())
            self.report("failed", message=str(e) or e.__class__.__name__)
        finally:
            self._finished.set()
        return None

    def _run(self):
        job = self.job
        if not job.iso and not job.folder:
            raise ConvertError("Choose where the disc image or the hard-disk folder goes.")
        program = os.path.join(ROOT, recipes.PROGRAMS[(job.console, job.cpu)])
        if not os.path.exists(program):
            raise ConvertError(f"The console program is missing from the converter's files: {program}")
        if any(recipes.needs_painter(job.console, m) for m in job.maps()) and not painter_ready():
            raise ConvertError("The campaign's skies and some maps' ground are painted with numpy and Pillow, which this Python does not have. "
                               "Debian and Ubuntu: sudo apt install python3-numpy python3-pil. Elsewhere: "
                               f"{os.path.basename(sys.executable)} -m pip install numpy pillow. Or leave those maps out.")
        for folder in (self.retail_dir, self.maps_dir, self.banks_dir, self.logs_dir):
            os.makedirs(folder, exist_ok=True)
        self.prepare_libraries()

        self._step("Reading your Halo 3 disc")
        disc = disc_source.Disc(job.source)
        maps = job.maps()
        missing = [m for m in maps + recipes.SHARED_MAPS if not disc.has(f"maps/{m}.map")]
        if missing:
            raise ConvertError("These maps are not on your Halo 3 disc: " + ", ".join(missing))
        self.count = maps_at_once(job)
        while self.count > 1 and not all(free is None or free >= amount for free, amount in (
                (free_bytes(folder), amount) for folder, amount in space_needed(job, disc, self.count).items())):
            self.count -= 1     # (fewer maps at once need less room for the files between the steps)
        for folder, amount in space_needed(job, disc, self.count).items():
            free = free_bytes(folder)
            if free is not None and free < amount:
                raise ConvertError(f"Not enough free space: {amount / 2**30:.1f} GB is needed on the drive of {folder} "
                                   f"and it has {free / 2**30:.1f} GB.")
        xex = disc.read("default.xex")
        if hashlib.sha1(xex).hexdigest() not in KNOWN_XEX:
            self.log("note: this disc's default.xex is not the one the converter was tested with (Halo 3 for Xbox 360, "
                     "the 2007 disc); the conversion goes on, and checks every map as it reads it")
        salt = xex_salt.read_salt(xex)
        salt_path = os.path.join(self.work, "salt.bin")
        with open(salt_path, "wb") as f:
            f.write(salt)
        self.log(f"Halo 3 disc: {job.source} ({disc.kind}, {len(disc.index)} files)")
        self.log(f"Console: {job.console} MB, program {recipes.PROGRAMS[(job.console, job.cpu)]}; "
                 f"{len(maps)} maps, up to {self.count} at once")
        found = lanes.memory()
        self.log(f"This computer: {self.cores} processors" +
                 (f", {found[0] / 1024:.0f} GB of memory, {found[1] / 1024:.0f} GB of it free" if found else ""))

        # 1. the shared maps
        shutil.rmtree(os.path.join(self.work, "tmp"), ignore_errors=True)
        tasks = [lanes.Task(m, self._expected(disc, m), map_memory(m), lambda t: self._make(disc, t, salt_path)) for m in maps]
        shared = 30.0
        self.disc_weight = 60.0 * ((1 if job.iso else 0) + (1 if job.folder else 0))
        self.total_weight = shared + sum(t.weight for t in tasks) + self.disc_weight
        self._step("Copying the shared maps off your disc", 0, len(maps))
        self._begin(shared)
        for m in recipes.SHARED_MAPS:
            self.check()
            self._extract(disc, m)
        self._end(shared)

        # 2. every map and its bank, several at once
        def changed():
            names = [recipes.NAMES.get(t.name, t.name) for t in runner.running if t.weight]
            if names and names != self._shown:
                self._shown = names
                some = names if len(names) < 5 else names[:3] + [f"{len(names) - 3} more"]
                text = ", ".join(some[:-1]) + " and " + some[-1] if len(some) > 1 else some[0]
                self._step(f"Converting {text}", len([t for t in runner.finished if t.error is None]), len(maps))

        self._shown = None
        room = None if job.at_once else lanes.memory_for_maps()
        self.runner = runner = lanes.Runner(tasks, self.count, room, self.cancelled, changed, self.log)
        try:
            runner.run()
        finally:
            self.runner = None
        self.check()

        # 3. the disc
        files = self._disc_files(disc, program, maps)
        outputs = []
        self._begin(self.disc_weight)
        if job.folder:
            self._step("Writing the hard-disk folder", len(maps), len(maps))
            self._write_folder(files, job.folder)
            outputs.append(job.folder)
        if job.iso:
            self._step("Writing the disc image", len(maps), len(maps))
            os.makedirs(os.path.dirname(os.path.abspath(job.iso)), exist_ok=True)
            part = job.iso + ".part"
            size = xiso_write.write_xiso(part, files, cancelled=self.cancelled)
            os.replace(part, job.iso)
            self.log(f"disc image: {job.iso} ({size / 2**30:.2f} GB)")
            outputs.append(job.iso)
        self._end(self.disc_weight)

        # 4. what is left of the work
        shutil.rmtree(self.retail_dir, ignore_errors=True)
        if not job.keep_work:
            shutil.rmtree(self.work, ignore_errors=True)
        return outputs

    # --- the steps ---------------------------------------------------------------------------------------

    def _seconds(self, name):
        """The seconds expected of a map's steps: (the conversion, the packing after it)."""
        pack = PACK_SECONDS["lossy" if recipes.animation_options(self.job.console, name) else "lossless"]
        if self.job.console == 64 and name in dict(recipes.CAMPAIGN):
            pack = CAMPAIGN_PACK_SECONDS
        pack += PLANT_SECONDS if recipes.plant_options(self.job.console, name) else 0
        return float(REFERENCE_SECONDS.get(name, 400)), float(pack)

    def _bank_seconds(self, disc, name):
        return max(10.0, disc.size(f"maps/{name}.map") / MB * BANK_SECONDS_PER_RETAIL_MB)

    def _expected(self, disc, name):
        """The seconds expected of a map and its bank; 0 for what the last run left finished."""
        out, stamp = self._map_stamp(name)
        convert = 0.0 if self._is_done(out, stamp) else sum(self._seconds(name))
        bank = 0.0 if self._is_done(*self._bank_stamp(name)) else self._bank_seconds(disc, name)
        return max(convert, bank) if self.cores >= lanes.CORES_PER_MAP else convert + bank

    def _make(self, disc, task, salt_path):
        """A map and, beside it, its sound bank (with one processor: after it). In a thread of its own."""
        m, beside = task.name, self.cores >= lanes.CORES_PER_MAP
        self.check()
        if task.weight and m not in recipes.SHARED_MAPS:
            self._extract(disc, m)      # (once, before both want it)
        trouble = []

        def bank():
            try:
                self._make_bank(disc, m)
            except BaseException as e:
                trouble.append(e)

        thread = threading.Thread(target=bank, daemon=True)
        if beside:
            thread.start()
        try:
            made = self._convert_map(disc, m, salt_path)
        finally:
            if beside:
                thread.join()
        if not beside:
            bank()
        if trouble:
            raise trouble[0]
        if m not in recipes.SHARED_MAPS:
            _remove(os.path.join(self.retail_dir, f"{m}.map"))
        if made:
            self._keep_retail_digest(disc, m)
        with self._lock:
            self.done_weight += task.weight

    def _processes_each(self, name):
        """The processes for a map's pools: its share of the processors, more when fewer maps are left, as far as its share of
        the free memory goes."""
        runner = self.runner
        if self.job.jobs:
            return self.job.jobs
        maps = max(1, len([t for t in runner.running if t.weight])) if runner is not None else 1
        count, free = min(lanes.MOST_PROCESSES, self.cores // maps), lanes.memory_for_maps()
        while free is not None and count > 1 and map_memory(name, count) > free // maps:
            count -= 1
        return max(1, count)

    def _temp(self, name):
        return os.path.join(self.work, "tmp", name)

    def prepare_libraries(self):
        self.sound_lib = sound_library(self.work)
        self.deflate_lib = deflate_library(self.work)
        if not self.deflate_lib:
            self.log("note: no C compiler for the page compressor: Python's own zlib compresses the pages (the maps "
                     "are as good, but their bytes may differ from other copies of the converter)")

    def _extract(self, disc, name):
        dest = os.path.join(self.retail_dir, f"{name}.map")
        if os.path.exists(dest) and os.path.getsize(dest) == disc.size(f"maps/{name}.map"):
            return dest
        self.log(f"copying maps/{name}.map off the disc ({disc.size(f'maps/{name}.map') / MB:.0f} MB)")
        disc.extract(f"maps/{name}.map", dest, cancelled=self.cancelled)
        return dest

    def _stamp(self, kind, name, options):
        stamp = {"kind": kind, "map": name, "console": self.job.console, "recipe": recipes.RECIPE_VERSION,
                 "options": options}
        if kind == "map" and self.job.console == 64:
            stamp["tool"] = recipes.map_tool(64, name)  # (1.0.0 made a 64 MB main menu with the wrong tools)
        if kind == "map":
            stamp["environment"] = recipes.map_environment(self.job.console, name)
            stamp["animations"] = recipes.animation_options(self.job.console, name)
            if recipes.plant_options(self.job.console, name):
                stamp["plants"] = recipes.plant_options(self.job.console, name)
            if recipes.paint_options(name):
                stamp["paint"] = recipes.paint_options(name)
            if recipes.has_meters(name):
                stamp["meters"] = recipes.METERS_VERSION
            if recipes.mask_options(self.job.console, name):
                stamp["masks"] = recipes.mask_options(self.job.console, name)
            if recipes.has_tiles(name):
                stamp["far"] = recipes.FAR_VERSION
        return stamp

    def _is_done(self, path, stamp):
        try:
            with open(path + ".json", encoding="utf-8") as f:
                return json.load(f) == stamp and os.path.getsize(path) > 0
        except (OSError, ValueError):
            return False

    def _mark_done(self, path, stamp):
        with open(path + ".json", "w", encoding="utf-8") as f:
            json.dump(stamp, f)

    def _map_stamp(self, name):
        return (os.path.join(self.maps_dir, f"{name}.map"),
                self._stamp("map", name, recipes.map_options(self.job.console, name)))

    def _bank_stamp(self, name):
        stamp = self._stamp("bank", name, recipes.sound_options(name))
        stamp.pop("console")
        return os.path.join(self.banks_dir, f"{name}.h3s"), stamp

    def _convert_map(self, disc, name, salt_path):
        options = recipes.map_options(self.job.console, name)
        out, stamp = self._map_stamp(name)
        if self._is_done(out, stamp):
            self.log(f"{name}: kept from the last run")
            return False
        temp = self._temp(name)
        shutil.rmtree(temp, ignore_errors=True)
        os.makedirs(temp)
        for missing in (("meters",), ("paint", "meters"), ("plants", "meters"), ("plants", "paint", "meters"),
                        ("paint",), ("plants",), ("plants", "paint")):
            # a map that 1.13.0 (no round counters), 1.11.0 (no paint) or 1.10.0 or earlier (its plants whole too) made,
            # today's but for that: only that is done to it
            if not all(k in stamp for k in missing) or not self._is_done(
                    out, {k: v for k, v in stamp.items() if k not in missing}):
                continue
            changed = self._thin_plants(name, out, salt_path) if "plants" in missing else out
            changed = self._paint(name, changed) if "paint" in missing else changed
            changed = self._meters(disc, name, changed, salt_path) if "meters" in missing else changed
            _remove(out + ".json")      # (stopped between these lines, the map is made again, not thinned out twice)
            os.replace(changed, out)
            shutil.rmtree(temp, ignore_errors=True)
            self._mark_done(out, stamp)
            self.log(f"{name}: kept from the last run, " + " and ".join(
                {"plants": "its small plants thinned out", "paint": "its Wraiths painted",
                 "meters": "its round counters put in"}[k] for k in missing))
            return False
        begun = time.time()
        expected = self._seconds(name)
        retail = self._extract(disc, name)
        made = os.path.join(temp, f"{name}.map")
        processes = self._processes_each(name)
        self.log(f"{name}: started ({processes} process{'es' if processes > 1 else ''})")
        args = [retail, made, "--jobs", str(processes), "--maps-dir", self.retail_dir, "--salt-file", salt_path]
        args += options + ["--report", os.path.join(self.logs_dir, f"{name}.{self.job.console}mb.report.txt")]
        self._run_tool(recipes.map_tool(self.job.console, name), args,
                       os.path.join(self.logs_dir, f"{name}.{self.job.console}mb.log"),
                       recipes.map_environment(self.job.console, name))
        if not os.path.exists(made):
            raise ConvertError(f"{recipes.NAMES.get(name, name)}: the converter made no map (see the log)")
        # the animations packed smaller (codec 9 without loss, codec 10 within 0.1 degree: builds 88 and 89)
        packed = os.path.join(temp, f"{name}.packed.map")
        self.measured.append((expected[0], time.time() - begun))
        packing = time.time()
        args = [made, packed, "--salt-file", salt_path, "--jobs", str(self._processes_each(name))]
        args += recipes.animation_options(self.job.console, name) + [
            "--report", os.path.join(self.logs_dir, f"{name}.{self.job.console}mb.animations.txt")]
        self._run_tool("h3x_animpack", args, os.path.join(self.logs_dir, f"{name}.{self.job.console}mb.animations.log"))
        if not os.path.exists(packed):
            raise ConvertError(f"{recipes.NAMES.get(name, name)}: the animation packer made no map (see the log)")
        _remove(made)       # (each step's map goes when the next one has it: several maps in work take room)
        # the small plants thinned out (build 103)
        if recipes.plant_options(self.job.console, name):
            packed = self._thin_plants(name, packed, salt_path)
        # the Wraiths painted (build 104)
        if recipes.paint_options(name):
            packed = self._paint(name, packed)
        # the HUD's round counters (build 108)
        if recipes.has_meters(name):
            packed = self._meters(disc, name, packed, salt_path)
        # base textures without the alpha that only the sheen reads (build 108)
        if recipes.mask_options(self.job.console, name):
            packed = self._masks(name, packed, salt_path)
        # the ground's repeating pictures calmer from afar (build 108)
        if recipes.has_tiles(name):
            packed = self._calm(name, packed, salt_path)
        os.replace(packed, out)
        shutil.rmtree(temp, ignore_errors=True)
        self._mark_done(out, stamp)
        self.measured.append((expected[1], time.time() - packing))
        self.log(f"{name}: {os.path.getsize(out) / MB:.1f} MB, made in {format_seconds(time.time() - begun)}")
        return True

    def _thin_plants(self, name, source, salt_path):
        """The map with its small plants thinned out (recipes.plant_options), a new file in the work folder's tmp."""
        thinned = os.path.join(self._temp(name), f"{name}.thinned.map")
        _remove(thinned)
        args = [source, thinned, "--salt-file", salt_path] + recipes.plant_options(self.job.console, name) + [
            "--report", os.path.join(self.logs_dir, f"{name}.{self.job.console}mb.plants.txt")]
        self._run_tool("h3x_plants", args, os.path.join(self.logs_dir, f"{name}.{self.job.console}mb.plants.log"))
        if not os.path.exists(thinned):
            raise ConvertError(f"{recipes.NAMES.get(name, name)}: thinning the plants made no map (see the log)")
        return self._instead(thinned, source)

    def _instead(self, new, source):
        """new, with the map it was made from gone if that was a step's in tmp (never a finished map)."""
        if os.path.dirname(os.path.abspath(source)) == os.path.dirname(os.path.abspath(new)):
            _remove(source)
        return new

    def _paint(self, name, source):
        """The map with a colour on the materials that are black but for reflections (recipes.paint_options), a new file
        in the work folder's tmp."""
        painted = os.path.join(self._temp(name), f"{name}.painted.map")
        _remove(painted)
        self._run_tool("h3x_paint", [source, painted] + recipes.paint_options(name),
                       os.path.join(self.logs_dir, f"{name}.{self.job.console}mb.paint.log"))
        if not os.path.exists(painted):
            raise ConvertError(f"{recipes.NAMES.get(name, name)}: painting the Wraiths made no map (see the log)")
        return self._instead(painted, source)

    def _masks(self, name, source, salt_path):
        """The map with half as many bytes for the base textures whose alpha only the sheen reads (recipes.mask_options), a
        new file in the work folder's tmp."""
        halved = os.path.join(self._temp(name), f"{name}.halved.map")
        _remove(halved)
        self._run_tool("h3x_masks", [source, halved, "--salt-file", salt_path] +
                       recipes.mask_options(self.job.console, name),
                       os.path.join(self.logs_dir, f"{name}.{self.job.console}mb.masks.log"))
        if not os.path.exists(halved):
            raise ConvertError(f"{recipes.NAMES.get(name, name)}: the textures' masks step made no map (see the log)")
        return self._instead(halved, source)

    def _calm(self, name, source, salt_path):
        """The map with less contrast in the smaller levels of its ground's repeating pictures (h3x_far.py), a new file in
        the work folder's tmp."""
        calmed = os.path.join(self._temp(name), f"{name}.calmed.map")
        _remove(calmed)
        self._run_tool("h3x_far", [source, calmed, "--salt-file", salt_path],
                       os.path.join(self.logs_dir, f"{name}.{self.job.console}mb.far.log"))
        if not os.path.exists(calmed):
            raise ConvertError(f"{recipes.NAMES.get(name, name)}: calming the ground's pictures made no map (see the log)")
        return self._instead(calmed, source)

    def _meters(self, disc, name, source, salt_path):
        """The map with the picture of the HUD's round counters as the program draws them (h3x_meters.py), a new file in
        the work folder's tmp. The picture comes from the disc's own map."""
        counted = os.path.join(self._temp(name), f"{name}.counted.map")
        _remove(counted)
        retail = self._extract(disc, name)
        self._run_tool("h3x_meters", [source, retail, counted, "--maps-dir", self.retail_dir, "--salt-file", salt_path],
                       os.path.join(self.logs_dir, f"{name}.{self.job.console}mb.meters.log"))
        if not os.path.exists(counted):
            raise ConvertError(f"{recipes.NAMES.get(name, name)}: the round counters' step made no map (see the log)")
        return self._instead(counted, source)

    def _make_bank(self, disc, name):
        options = recipes.sound_options(name)
        out, stamp = self._bank_stamp(name)
        if self._is_done(out, stamp):
            return
        retail = self._extract(disc, name)
        part = out + ".part"
        _remove(part)
        args = [retail, part, "--maps-dir", self.retail_dir] + options + [
            "--report", os.path.join(self.logs_dir, f"{name}.h3s.report.txt")]
        self._run_tool("h3x_sound", args, os.path.join(self.logs_dir, f"{name}.h3s.log"))
        if not os.path.exists(part):
            raise ConvertError(f"{recipes.NAMES.get(name, name)}: the sound converter made no bank (see the log)")
        os.replace(part, out)
        self._mark_done(out, stamp)

    def _run_tool(self, tool, args, log_path, environment=None):
        self.check()
        env = dict(os.environ)
        env.update(environment or {})
        env["PYTHONIOENCODING"] = "utf-8"
        env["PYTHONUNBUFFERED"] = "1"
        env.setdefault("OPENBLAS_NUM_THREADS", "1")     # (numpy's: the maps and their pools share the processors out)
        # (h3x_people.py: painted pictures of the people, who stand in most levels of the campaign)
        env.setdefault("H3X_PEOPLE_CACHE", os.path.join(self.work, "people"))
        if self.sound_lib:
            env["H3X_SOUND_LIB"] = self.sound_lib
        else:
            env.setdefault("H3X_SOUND_BUILD", self.work)
        if self.deflate_lib:
            env["H3X_DEFLATE_LIB"] = self.deflate_lib
        command = worker_command(tool, args)
        kwargs = {}
        if sys.platform == "win32":
            kwargs["creationflags"] = 0x08000000 | WORKER_PRIORITY   # CREATE_NO_WINDOW
        else:
            kwargs["start_new_session"] = True
        with open(log_path, "w", encoding="utf-8", errors="replace") as log:
            log.write(" ".join(command) + "\n\n")
        env["H3X_WORKER_LOG"] = log_path
        with self._lock:
            self.check()        # (under the lock: cancel() stops every process that is in the set)
            process = subprocess.Popen(command, cwd=TOOLS, env=env, stdin=subprocess.DEVNULL,
                                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, **kwargs)
            self._processes.add(process)
        try:
            status = process.wait()
        finally:
            with self._lock:
                self._processes.discard(process)
        self.check()
        if status != 0:
            tail = _tail(log_path, 12)
            self.log(tail)
            raise ConvertError(f"{tool} failed (exit {status}): {tail.strip().splitlines()[-1] if tail.strip() else ''}"
                               f"\nThe whole log: {log_path}")

    def _keep_retail_digest(self, disc, name):
        """(xbox_disc.py keep_retail_digest) The retail map's digest in the converted map's header, for network
        games with the PC port's builds; converters that keep it themselves leave nothing to do here."""
        path = os.path.join(self.maps_dir, f"{name}.map")
        with open(path, "r+b") as o:
            header = bytearray(o.read(0x3000))
            if len(header) != 0x3000 or header[:4] != b"head" or \
                    header[RETAIL_DIGEST_AT:RETAIL_DIGEST_AT + 4] == RETAIL_DIGEST_MAGIC:
                return
            with disc.open(f"maps/{name}.map") as r:
                retail = r.read(0x3000)
            if retail[:4] != b"head" or any(header[RETAIL_DIGEST_AT:0x2FFC]):
                return
            o.seek(RETAIL_DIGEST_AT)
            o.write(RETAIL_DIGEST_MAGIC + retail[0x330:0x36C])

    def _disc_files(self, disc, program, maps):
        """(disc path, size, source) of everything on the disc."""
        xbe = program_with_title_id(program)
        files = [("default.xbe", len(xbe), lambda data=xbe: io.BytesIO(data))]
        settings = ("\n".join(recipes.settings_for(self.job.console, self.job.hd)) + "\n").encode("utf-8")
        files.append(("halo3-xbox.txt", len(settings), lambda data=settings: io.BytesIO(data)))
        retail = []
        for pattern in recipes.RETAIL_FILES:
            found = disc.matching(pattern) if "*" in pattern else ([disc.name(pattern)] if disc.has(pattern) else [])
            if not found:
                raise ConvertError(f"{pattern} is not on your Halo 3 disc")
            retail += found
        for m in maps:
            info = f"maps/info/{m}.mapinfo"
            if disc.has(info):
                retail.append(disc.name(info))
        for path in sorted(set(retail), key=str.lower):
            files.append((path, disc.size(path), lambda p=path: disc.open(p)))
        for m in maps:
            for path in (os.path.join(self.maps_dir, f"{m}.map"), os.path.join(self.banks_dir, f"{m}.h3s")):
                files.append((f"maps/{os.path.basename(path)}", os.path.getsize(path), path))
        # (build 105) the 64 MB program's lists of the pages each part of a campaign level uses first: it reads them in one pass
        hot = os.path.join(os.path.dirname(program), "hot")
        for name in sorted(os.listdir(hot)) if os.path.isdir(hot) else ():
            if any(name.startswith(f"h{m[:12]}_") for m in maps):
                path = os.path.join(hot, name)
                files.append((f"hot/{name}", os.path.getsize(path), path))
        return files

    def _write_folder(self, files, folder):
        for disc_path, size, source in files:
            self.check()
            dest = os.path.join(folder, *disc_path.split("/"))
            os.makedirs(os.path.dirname(dest), exist_ok=True)
            if os.path.exists(dest) and os.path.getsize(dest) == size and isinstance(source, str) and \
                    os.path.getmtime(dest) >= os.path.getmtime(source):
                continue
            src = open(source, "rb") if isinstance(source, str) else source()
            try:
                with open(dest + ".part", "wb") as out:
                    while True:
                        self.check()
                        chunk = src.read(8 << 20)
                        if not chunk:
                            break
                        out.write(chunk)
            finally:
                src.close()
            os.replace(dest + ".part", dest)
        self.log(f"hard-disk folder: {folder}")


def program_with_title_id(path):
    """The console program with Halo 3's title ID in its certificate (xbe_flags.py does the same at link time)."""
    with open(path, "rb") as f:
        data = bytearray(f.read())
    if data[:4] != b"XBEH" or len(data) < 0x11C:
        raise ConvertError(f"{path} is not an Xbox program")
    base, = struct.unpack_from("<I", data, 0x104)
    certificate, = struct.unpack_from("<I", data, 0x118)
    at = certificate - base + 8
    if not 0x178 <= at <= len(data) - 4:
        raise ConvertError(f"{path}: its certificate is not where its header says")
    struct.pack_into("<I", data, at, TITLE_ID)
    return bytes(data)


def _remove(path):
    try:
        os.remove(path)
    except FileNotFoundError:
        pass


def _tail(path, lines):
    try:
        with open(path, encoding="utf-8", errors="replace") as f:
            return "".join(f.readlines()[-lines:])
    except OSError:
        return ""


def _kill_tree(process):
    """Stops a tool the converter started, and the processes it started (by the tool's PID)."""
    try:
        if sys.platform == "win32":
            subprocess.run(["taskkill", "/T", "/F", "/PID", str(process.pid)], stdout=subprocess.DEVNULL,
                           stderr=subprocess.DEVNULL, creationflags=0x08000000)
        else:
            os.killpg(process.pid, signal.SIGTERM)
    except (OSError, ProcessLookupError):
        process.kill()
