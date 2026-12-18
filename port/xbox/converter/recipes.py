"""What the converter makes: the maps, the options each is converted with (those of the discs the port was tested
with), the console programs and the settings of each kind of disc.

Options are h3x_resources.py's (port/xbox/tools, or tools64 for a 64 MB console: map_tool), run in port/xbox/tools
(option files are read from look/ there). A recipe's
options changed = a new RECIPE_VERSION, so that maps kept from an earlier run are made again."""

RECIPE_VERSION = 1

MULTIPLAYER = [
    ("riverworld", "Valhalla"),
    ("chill", "Narrows"),
    ("snowbound", "Snowbound"),
    ("isolation", "Isolation"),
    ("construct", "Construct"),
    ("salvation", "Epitaph"),
    ("guardian", "Guardian"),
    ("cyberdyne", "The Pit"),
    ("shrine", "Sandtrap"),
    ("deadlock", "High Ground"),
    ("zanzibar", "Last Resort"),
]

CAMPAIGN = [
    ("005_intro", "Arrival"),
    ("010_jungle", "Sierra 117"),
    ("020_base", "Crow's Nest"),
    ("030_outskirts", "Tsavo Highway"),
    ("040_voi", "The Storm"),
    ("050_floodvoi", "Floodgate"),
    ("070_waste", "The Ark"),
    ("100_citadel", "The Covenant"),
    ("110_hc", "Cortana"),
    ("120_halo", "Halo"),
    ("130_epilogue", "Epilogue"),
]

NAMES = dict(MULTIPLAYER + CAMPAIGN + [("mainmenu", "Main menu")])

# the maps the converted ones are built against (h3x_resources reads their shared resources)
SHARED_MAPS = ["shared", "campaign", "mainmenu"]

# the retail files every disc carries as they are (xbox_disc.py DEFAULT_FILES): the executable the console's
# program reads its resources from, the fonts, the menus' pictures, the map list and the campaign's file
RETAIL_FILES = [
    "default.xex",
    "maps/shared.map",
    "maps/fonts/font_package.bin",
    "maps/images/*.blf",
    "maps/info/mainmenu.mapinfo",
    "maps/info/halo3.campaign",
]

_GEOMETRY = ["--geometry-strip", "all", "--geometry-light-words", "0,1"]

_CAMPAIGN = ["--sound=none", "--ui-side=128", "--ui-halve=1", "--policy=bump=none",
             "--side=ui\\halox\\common\\common_bitmaps\\emblems=32",
             "--side=ui\\halox\\start_menu\\panes\\common\\start_menu_emblems_ui=32",
             "--drop-flocks", "--drop=objects\\characters\\dervish\\fp\\*",
             "@look/tier_a.args"] + _GEOMETRY + ["--half-pairs", "none"]

_CAMPAIGN_EXTRA = {
    # Sierra 117: the campaign look, and the 448 physics foliage crates neither placed nor kept (build 72)
    "010_jungle": ["@look/campaign_look.args",
                   "--unplace=objects\\levels\\solo\\010_jungle\\foliage\\*",
                   "--drop=objects\\levels\\solo\\010_jungle\\foliage\\*"],
}

_LOOK128_OWN = {"chill", "construct", "cyberdyne", "deadlock", "guardian", "isolation", "salvation", "shrine",
                "snowbound", "zanzibar"}
_LOOK128_LATE = {"guardian", "isolation", "salvation", "shrine"}
# after the late options: Guardian's lightmap at the camera's exposure (not raised 1.4 times) with a shoulder instead
# of the clip (build 85); High Ground's linear colour maps in the display's terms and its lightmap 0.58 times as
# bright (build 87, h3x_display.py)
_LOOK128_EXTRA = {
    "guardian": ["--lightmap-k-scale=1.0", "--lightmap-shoulder=0.6"],
    "deadlock": ["--linear-colours", "display", "--lightmap-k-scale", "0.58"],
}

_MB64_OWN = {"chill", "construct", "cyberdyne", "deadlock", "guardian", "isolation", "riverworld", "salvation",
             "shrine", "snowbound", "zanzibar"}


def map_options(console, name):
    """h3x_resources.py's options for a map on a console of 128 or 64 MB."""
    if console == 128:
        if name == "mainmenu":
            return ["@look/menu_base.args", "@look/menu_look.args"]
        if name == "riverworld":
            return (["@look/valhalla_base.args", "@look/drop_elite.args",
                     "--drop=levels\\multi\\riverworld\\sky\\*", "--raise=levels\\multi\\riverworld\\*=128",
                     "@look/tier_a.args"] + _GEOMETRY)
        if name in dict(MULTIPLAYER):
            options = ["@look/valhalla_base.args", "@look/drop_elite.args", f"--drop=levels\\multi\\{name}\\sky\\*"]
            if name in _LOOK128_OWN:
                options.append(f"@look/mp128_{name}.args")
            options += ["@look/tier_a.args", "@look/mp128.args"]
            if name in _LOOK128_LATE:
                options.append(f"@look/mp128_{name}.late.args")
            options += _LOOK128_EXTRA.get(name, [])
            return options + _GEOMETRY
        if name in dict(CAMPAIGN):
            return _CAMPAIGN + _CAMPAIGN_EXTRA.get(name, [])
    elif console == 64:
        if name == "mainmenu":
            return ["@look/mb64/mainmenu64.args"]
        if name in dict(MULTIPLAYER):
            options = ["@look/mb64/base64.args", "@look/mb64/cut64.args", f"--drop=levels\\multi\\{name}\\sky\\*"]
            if name in _MB64_OWN:
                options.append(f"@look/mb64/{name}64.args")
            options += ["@look/mb64/look68.args", "@look/mb64/weapons64.args"]
            if name in _MB64_OWN:
                options.append(f"@look/mb64/{name}68.args")
            return options
    raise KeyError(f"no recipe for {name} on {console} MB")


def map_tool(console):
    """The converter that makes a map: a 64 MB console's maps are made by the tools they were made and tested with
    (port/xbox/tools64: the 64 MB work's own h3x_resources.py and the modules beside it, which have the options of
    look/mb64: --cut, --keep, --repoint, --one-permutation, ...); a 128 MB console's by port/xbox/tools."""
    return "h3x_resources64" if console == 64 else "h3x_resources"


def sound_options(name):
    """h3x_sound.py's options (a 64 MB disc's banks are the 128 MB disc's): the radio squelch around the story's
    radioed lines is the campaign's alone."""
    return [] if name in dict(CAMPAIGN) else ["--radio-squelch", "off"]


# the console programs (default.xbe), built from this repository: packaged beside the converter in programs/
PROGRAMS = {
    (128, 733): "programs/128mb/default.xbe",
    (128, 933): "programs/128mb-933mhz/default.xbe",
    (128, 1100): "programs/128mb-1.1ghz/default.xbe",
    (128, 1400): "programs/128mb-1.4ghz/default.xbe",
    (64, 733): "programs/64mb/default.xbe",
}

CPU_CHOICES = [
    (733, "733 MHz (a stock console)"),
    (933, "933 MHz (CPU upgrade)"),
    (1100, "1.1 GHz (CPU upgrade)"),
    (1400, "1.4 GHz (CPU upgrade)"),
]

# the console settings each disc carries (halo3-xbox.txt beside default.xbe)
SETTINGS = {
    128: ["HALO3_XBOX_LARGE_PAGING=1"],
    64: ["HALO3_XBOX_TAG_MEMORY_MAPS=chill=7168 construct=7168 cyberdyne=5568 deadlock=4544 guardian=7168 "
         "isolation=6016 riverworld=7168 salvation=7168 shrine=5632 snowbound=4096 zanzibar=2944",
         "HALO3_XBOX_OBJECT_SHADING=0"],
}

# about how big the converted files are (MB: map, bank), for the space check before a run
SIZES_MB = {
    "mainmenu": (34, 11), "riverworld": (38, 21), "chill": (43, 17), "snowbound": (46, 18),
    "isolation": (43, 19), "construct": (43, 15), "salvation": (38, 18), "guardian": (42, 15),
    "cyberdyne": (43, 16), "shrine": (45, 20), "deadlock": (46, 20), "zanzibar": (47, 18),
    "005_intro": (46, 23), "010_jungle": (118, 71), "020_base": (126, 108), "030_outskirts": (138, 80),
    "040_voi": (139, 92), "050_floodvoi": (137, 87), "070_waste": (129, 116), "100_citadel": (154, 134),
    "110_hc": (101, 69), "120_halo": (118, 87), "130_epilogue": (39, 28),
}


def maps_for(console, campaign=True, multiplayer=True):
    """The maps a disc holds, in the order they are made: the main menu and Valhalla always (the menus need
    them), then the rest of multiplayer and the campaign."""
    names = ["mainmenu", "riverworld"]
    if multiplayer:
        names += [m for m, _ in MULTIPLAYER if m != "riverworld"]
    if campaign and console == 128:
        names += [m for m, _ in CAMPAIGN]
    return names
