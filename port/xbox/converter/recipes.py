"""What the converter makes: the maps, the options each is converted with (those of the discs the port was tested
with), the console programs and the settings of each kind of disc.

Options are h3x_resources.py's (port/xbox/tools, or tools64 for a 64 MB console: map_tool), run in port/xbox/tools
(option files are read from look/ there); then h3x_animpack.py packs the map's animations (animation_options),
h3x_plants.py thins out its small plants (plant_options) and h3x_paint.py gives a Wraith its colour (paint_options). A
map's stamp in the work folder holds all of these, so a work folder from an earlier version makes again only what changed;
RECIPE_VERSION is for a change none of those show (it is in the banks' stamps too: raising it makes every bank
again)."""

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
# bright (build 87, h3x_display.py); Sandtrap's the same way, its lightmap 0.55 times as bright, and _SANDTRAP
_SHRINE = "objects\\levels\\multi\\shrine\\shaders\\"
# (build 96) Sandtrap on both consoles: its sand in the display's terms although its record is shared, the sand's
# smaller levels made from its largest (Bungie's noise in every level showed as a grid), and its grain on all of the
# ground
_SANDTRAP = ["--display-also=levels\\multi\\shrine\\bitmaps\\sand_dif",
             "--fade-mips=levels\\multi\\shrine\\bitmaps\\sand_dif",
             "--terrain-grain-detail=shrine_ground"]
_LOOK128_EXTRA = {
    "guardian": ["--lightmap-k-scale=1.0", "--lightmap-shoulder=0.6"],
    "deadlock": ["--linear-colours", "display", "--lightmap-k-scale", "0.58"],
    # (--material-tint: the Elephants' panels and hulls, whose diffuse coefficient the console's materials lose)
    "shrine": ["--linear-colours=display", "--lightmap-k-scale=0.55"] + _SANDTRAP + [
        "--terrain-side-for=shrine_ground=1024",
        f"--material-tint={_SHRINE}beh_panels*=0.544,0.504,0.447",
        f"--material-tint={_SHRINE}beh_*=0.73,0.73,0.73"],
}

_MB64_OWN = {"chill", "construct", "cyberdyne", "deadlock", "guardian", "isolation", "riverworld", "salvation",
             "shrine", "snowbound", "zanzibar"}

# (builds 89 and 91) textures raised into the graphics memory the smaller animations leave: the guns players start
# with, the arms, the Spartan, then the level's own (look/raises/<map>.<console>.args). They go FIRST among a map's
# options, so that their --side and --weapon-side win as the first match. Build 91 chose them again: on 64 MB the
# sharper crosshairs and dual wielding took the room first, so only Construct, Guardian and Epitaph have any left.
_RAISES = {
    128: {m for m, _ in MULTIPLAYER},
    64: {"construct", "guardian", "salvation"},
}

# (build 89) the sheen masks (base maps' alpha) a 64 MB map keeps: only where they fit, Guardian and Epitaph; the
# others' base maps lose them (H3X_MASK_FLOOR=0) and the 64 MB program draws a third of the sheen unmasked
_MB64_MASKS = {"guardian", "salvation"}


# (build 98) the ground's grass, dirt and cliff in their own repeating textures, 256 texels and less, within half a MB
_VALHALLA_GRASS = ["--terrain-colour-entry=bump", "--terrain-layer-side=256", "--terrain-layer-budget=0.5"]


def _look64(name):
    """(build 89) the 128 MB game's look on a 64 MB console: the lightmap at the camera's exposure (but Valhalla and
    Epitaph), Guardian's, High Ground's and Sandtrap's own (builds 85, 87 and 96), Isolation's terrain colours; the
    terrain without layer maps, its colour in the lightest layer's base map entry, as 64 MB maps had it."""
    options = ["--terrain-layer-side=0", "--terrain-colour-entry=base"]
    if name not in ("riverworld", "salvation"):
        options.append("--lightmap-exposure=camera")
    options += {
        "guardian": ["--lightmap-k-scale=1.0", "--lightmap-shoulder=0.6"],
        "deadlock": ["--linear-colours=display", "--lightmap-k-scale=0.58"],
        "isolation": ["--terrain-colour-scale=ground_nature=2.5"],
        "shrine": ["--terrain-colour-scale=shrine_ground=1.0", "--linear-colours=display",
                   "--lightmap-k-scale=0.55"] + _SANDTRAP + [
            f"--material-tint={_SHRINE}beh_*=0.544,0.504,0.447"],
    }.get(name, [])
    return options


def _look98(console, name):
    """(build 98) after the recipe: the lightmap 0.56 times as bright, the colour maps being in the display's terms
    (Guardian, High Ground and Sandtrap have their own figures); on 64 MB the shaders' baked colours in 32,768 texels,
    Valhalla's ground with its layers' own textures again (its grass), and the lightmap 1024 texels a side with one
    level, as the retail map's (480 KB more than the 256 it had, where small walls took their neighbours' colour), or
    512 (128 KB more) on Snowbound, which has the most to page."""
    if name not in dict(MULTIPLAYER):
        return []
    options = [] if name in ("guardian", "deadlock", "shrine") else ["--lightmap-k-scale=0.56"]
    if console == 64 and options:
        options.insert(0, "--albedo-texels=32768")
    if console == 64:
        options += ["--lightmap-side=512", "--lightmap-levels=3"] if name == "snowbound" else \
            ["--lightmap-side=1024", "--lightmap-levels=1"]
    if console == 64 and name == "riverworld":
        options += _VALHALLA_GRASS
    return options


# (build 102) the campaign's look: the lightmap at the camera's exposure with the colour maps in the display's terms, and
# each sky's model painted into one picture round the point the level is seen from (h3x_sky.py)
_SKY = ["--sky-panorama=2048x256", "--sky-small=1024x128", "--sky-small-for=cinematic", "--sky-small-for=halo_reveal",
        "--sky-skip=skydome,sky_dome,fx_,lightning,waterfall_mist", "--drop-painted-skies"]
_SKY_EYES = {
    "005_intro": ["--sky-eye=-9,175,5", "--sky-night=sky_night"],
    "010_jungle": ["--sky-eye=-9,175,5"],
    "020_base": ["--sky-eye=-33,32,-6", "--sky-eye-for=sky_01=-69,94,4"],
    "030_outskirts": ["--sky-eye=81,24,10"],
    "040_voi": ["--sky-eye=29,-95,10"],
    "050_floodvoi": ["--sky-eye=-8,20,10"],
    # (the map room's: the sea and the falls round it, in the day's haze)
    "070_waste": ["--sky-eye=98,393,15", "--sky-without=waterfall", "--sky-eye-for=sky_02=-27,-95,-25", "--sky-elevation-for=sky_02=-30,40",
                  "--sky-more-for=sky_02=--with-model=waterfall@-27,-95,-272,70,9 --sea=ocean,78A0C4,1C4478,3.5 --haze=A0C8F0,EAF2FA,0.82"],
    "100_citadel": ["--sky-eye=-36,179,10"],
    "110_hc": ["--sky-eye=-86,-62,15"],
    # (build 110) the flight from the ring stands far from the level: its sky is painted from the ship, without the one shot's blank card
    "120_halo": ["--sky-eye=-305,-371,0", "--sky-eye-for=sky_01=-123,-22,-232", "--sky-elevation-for=sky_01=-30,40",
                 "--sky-skip=skydome,sky_dome,fx_,lightning,waterfall_mist,hunkered_down"],
    # (build 105) the ceremony at sunset, the ocean the ship falls into, space
    "130_epilogue": ["--sky-eye=2,0,200", "--sky-eye-for=sky_01=306,228,0", "--sky-eye-for=sky_02=0,0,0", "--sky-light-for=sky_02=0.2"],
}


def _look102(console, name):
    """(build 102) after a campaign level's recipe (since build 105 on both consoles)"""
    if name not in _SKY_EYES:
        return []
    # (one light word a vertex, the colour: the other was never drawn; the last --geometry-light-words counts)
    return (["--geometry-light-words=1", "--lightmap-exposure=camera", "--lightmap-k-scale=0.56"] + _SKY
            + _SKY_EYES[name] + _SKY_DOMES.get(name, []))


def needs_painter(console, name):
    """Whether a map's sky or ground is painted (h3x_skybake.py, h3x_ground.py), which takes numpy and Pillow."""
    return bool(_look102(console, name)) or name in _GROUND107 + _GROUND108


# the skies' gradients (overhead, at the horizon) of the levels that have several
_SKY_DOMES = {
    "005_intro": ["--sky-dome=sky_night=000000,14131A"],
    "070_waste": ["--sky-dome=cinematic=1C2438,3C4A66", "--sky-dome=sky_00=4A5C82,9CB0CC", "--sky-dome=sky_01=4A5C82,9CB0CC",
                  "--sky-dome=sky_02=7CA4D8,DCE8F4"],
    "100_citadel": ["--sky-dome=sky_00=64789E,8E9AAC", "--sky-dome=sky_02=64789E,8E9AAC", "--sky-dome=sky_01=5E5668,9C8C82",
                    "--sky-dome=sky_03=5E5668,9C8C82", "--sky-dome=high_charity=5E5668,9C8C82"],
    "120_halo": ["--sky-dome=sky_03=5C3A34,A05A44", "--sky-dome=sky_01=0A0618,2A1444"],
    "130_epilogue": ["--sky-dome=sky_00=8E6472,F0A458", "--sky-dome=sky_01=6E7898,B4B2C8", "--sky-dome=sky_02=000000,02060C"],
}


# (build 104) the maps whose vehicles have pictures of their own sizes, and the 64 MB maps with vehicles nothing places
_VEHICLES104 = ("riverworld", "deadlock", "zanzibar", "shrine", "cyberdyne", "isolation", "snowbound")
_CUT104 = ("riverworld", "chill", "snowbound", "isolation", "construct", "guardian", "cyberdyne", "shrine", "deadlock", "zanzibar")


def _vehicles104(console, name):
    """Build 104: the vehicles a map places as sharp as its memory allows (first: the first --side counts)."""
    return [f"@look/b104/{name}.{console}.args"] if name in _VEHICLES104 else []


def _unused104(console, name):
    """Build 104: what a map carries and nothing in the game can show: the Elites' HUD, and on 64 MB, which has no Forge, what
    only Forge could bring (vehicles and turrets the map does not place, the monitor's HUD)."""
    if name not in dict(MULTIPLAYER):
        return []
    options = ["@look/unused104.args"]
    if console == 128 and name in ("chill", "cyberdyne", "guardian", "isolation", "snowbound"):
        options.append(f"@look/b104/{name}.dead.args")
    if console == 64:
        options.append("@look/mb64/noforge104.args")
        if name in _CUT104:
            options.append(f"@look/mb64/{name}104.args")
    return options


# (build 105) the campaign's people, vehicles, weapons and props: how sharp, by the room the level's largest zone set leaves
_OBJECTS105 = {name: "rich" for name in _SKY_EYES}
_OBJECTS105.update({"130_epilogue": "rich", "020_base": "mid", "050_floodvoi": "mid", "030_outskirts": "tight", "040_voi": "tight"})


def _objects105(name):
    """After a campaign level's recipe: every first-person weapon at 256 texels and the ground's grain at 512, where there is room."""
    return ["--fp-budget=3", "--policy=terrain=512"] if _OBJECTS105.get(name) == "rich" else []


# (build 107) the maps whose blended ground is made layer by layer with its relief lit in (tools*/h3x_ground.py, ground_<map>.json)
_GROUND107 = ("riverworld", "zanzibar", "deadlock", "cyberdyne", "shrine", "isolation", "snowbound", "chill", "salvation", "guardian")


# the textures that were as large as a blend map only because they share its bitmap_data record (the wheel, the far cliffs)
_ALONE107 = {"zanzibar": (("levels\\multi\\zanzibar\\bitmaps\\zan_wheelring_dif", 512),
                          ("levels\\multi\\zanzibar\\bitmaps\\zan_wheelring3_dif", 512)),
             "riverworld": (("*\\riverworld_cliff_distant_dif", 256),)}


# (build 108) the campaign's levels too, both consoles alike: the tiles at 256 texels, the one a ground is mostly made of at 512
_GROUND108 = tuple(name for name, _ in CAMPAIGN)


def _ground107(console, name):
    if name in _GROUND108:
        return [f"--terrain-ground=ground_{name}.json", "--ground-side=256"]
    if name not in _GROUND107:
        return []
    return [f"--terrain-ground=ground_{name}.json"] + \
        (["--ground-side=256", "--ground-colour=0.5", "--ground-weights=0.5"] if console == 64 else []) + \
        [f"--raise-alone={tag}={side if console == 128 else 256}" for tag, side in _ALONE107.get(name, ())]


def map_options(console, name):
    """h3x_resources.py's options for a map on a console of 128 or 64 MB: build 98's look, the texture raises, then the
    recipe, then the options given once that build 98 changed (the last one counts). A campaign level is the same on both
    (build 105): on 64 MB its animations are packed closer (animation_options) and its small plants are gone."""
    look = [f"@look/b98/{name}.{console}.args"] if name in dict(MULTIPLAYER) else []
    if name in _SKY_EYES:
        look = [f"@look/b102/{name}.args"]
    if name == "130_epilogue":
        look = ["@look/b105/130_epilogue.args"]
    if name in _OBJECTS105:
        look = look + [f"@look/b105/{_OBJECTS105[name]}.args"]
    raises = [f"@look/raises/{name}.{console}.args"] if name in _RAISES.get(console, ()) else []
    # (build 99) the multiplayer Spartan's body on 64 MB
    spartan = ["@look/mb64/spartan99.args"] if console == 64 and name in dict(MULTIPLAYER) else []
    # (after build 108) Arrival's people, larger than anything else it shows
    arrival = [f"@look/b109/{name}.{console}.args"] if name == "005_intro" else []
    # (build 110) and the other levels'
    if name in dict(CAMPAIGN) and not arrival:
        arrival = [f"@look/b110/people.{console}.args"]
    return _vehicles104(console, name) + arrival + spartan + look + raises + _recipe(console, name) + _look98(console, name) + \
        _look102(console, name) + _objects105(name) + _unused104(console, name) + _ground107(console, name) + \
        ([f"@look/b110/glows.{console}.args"] if name in dict(CAMPAIGN) else [])


def _recipe(console, name):
    if name in dict(CAMPAIGN):
        return _CAMPAIGN + _CAMPAIGN_EXTRA.get(name, [])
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
            return options + _look64(name)
    raise KeyError(f"no recipe for {name} on {console} MB")


def map_environment(console, name):
    """Settings the map's converter reads from its environment: a 64 MB map's sheen masks (tools64 h3x_native.py:
    232, a mask this near white everywhere dropped; 0, every mask dropped)."""
    if console == 64 and name in dict(MULTIPLAYER):
        return {"H3X_MASK_FLOOR": "232" if name in _MB64_MASKS else "0"}
    return {}


def animation_options(console, name):
    """h3x_animpack.py's options: multiplayer maps' animations within 2 degrees and 10 mm of the original, first-person
    ones within a quarter of that, 0.5 degree and 2.5 mm (codec 10, build 91), the campaign's and the main menu's packed
    without loss (codec 9, build 88). On 64 MB the campaign's too are within 2 degrees, its cutscenes and first-person ones
    within 0.5 (build 105)."""
    if console == 64 and name in dict(CAMPAIGN):
        return ["--lossy", "2.0", "--cutscene-factor", "0.25", "--span", "64"]
    return ["--lossy", "2.0"] if name in dict(MULTIPLAYER) else []


# the maps that have none of Halo 3's "decorators" (grass, ferns, pebbles, litter), and the menu, whose are its backdrop's
_NO_PLANTS = ("mainmenu", "chill", "construct", "salvation", "snowbound")


def plant_options(console, name):
    """h3x_plants.py's options (build 103), or [] for a map it has nothing to do in. 128 MB: one in four small plants
    stays, drawn to 0.6 of its distance; trees and big bushes, which are cover, stay as they are. 64 MB: none, and no
    data for what only they use (that program never draws them: HALO3_XBOX_DECORATORS=0)."""
    if name in _NO_PLANTS:
        return []
    return ["--none"] if console == 64 else ["--keep", "0.25", "--near", "0.6"]


# the maps with a Wraith, whose own colour is black (h3x_paint.py): all of it is reflection, which the renderer does
# not draw on a jointed model
_PAINTED = ("riverworld", "deadlock", "shrine", "snowbound", "030_outskirts", "040_voi", "070_waste", "100_citadel",
            "110_hc")


def paint_options(name):
    """h3x_paint.py's options (build 104), or None for a map it has nothing to do in."""
    return ["--color", "0.43,0.55,0.83"] if name in _PAINTED else None


# the HUD's round counters (h3x_meters.py, build 108): the program of that build and the maps go together
METERS_VERSION = 1


def has_meters(name):
    """Whether a map's round counters are made over: every map a gun is carried in."""
    return name not in ("mainmenu", "005_intro", "130_epilogue")


def mask_options(console, name):
    """h3x_masks.py's options (build 108), or None for a map whose sheen keeps its masks: base textures whose alpha is only
    that go at half their size. Every campaign level of a 64 MB console (3 to 7 MB a level that need not be read in), and
    Tsavo Highway on 128 MB, whose largest area had left the graphics chip's memory full."""
    if name not in dict(CAMPAIGN) or (console != 64 and name != "030_outskirts"):
        return None
    return ["--floor", "0"]


# the ground's tiles with less contrast in their smaller levels (h3x_far.py, build 108)
FAR_VERSION = 1


def has_tiles(name):
    """Whether a map's ground repeats pictures that h3x_ground.py made."""
    return name in _GROUND107 + _GROUND108


def map_tool(console, name):
    """The converter that makes a map: a 64 MB console's multiplayer maps and menu are made by the tools they were made and
    tested with (port/xbox/tools64: the 64 MB work's own h3x_resources.py and the modules beside it, which have the options
    of look/mb64: --cut, --keep, --repoint, --one-permutation, ...); a 128 MB console's, and every campaign level, by
    port/xbox/tools."""
    return "h3x_resources64" if console == 64 and name not in dict(CAMPAIGN) else "h3x_resources"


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
    # (build 104) each map's tag memory: what its GPU pages leave of the 64 MB program's memory, less about 0.5 MB. It
    # goes with build 104's maps: older ones need more GPU pages (build 89's list was 6720 7168 4928 3840 6144 5440 7168
    # 7168 4992 3456 2816). The decorators off (they halve the 64 MB program's frame rate)
    64: ["HALO3_XBOX_TAG_MEMORY_MAPS=chill=8384 construct=8384 cyberdyne=6400 deadlock=4608 guardian=8192 "
         "isolation=7680 riverworld=6720 salvation=7296 shrine=7168 snowbound=6976 zanzibar=2816",
         "HALO3_XBOX_OBJECT_SHADING=0",
         "HALO3_XBOX_DECORATORS=0"],
}


def settings_for(console, hd=False):
    """halo3-xbox.txt's lines: on a 128 MB disc also whether the picture is 720p (build 101)."""
    return SETTINGS[console] + ([f"HALO3_XBOX_720P={int(bool(hd))}"] if console == 128 else [])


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
    if campaign:
        names += [m for m, _ in CAMPAIGN]
    return names
