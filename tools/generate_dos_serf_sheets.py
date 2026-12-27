#!/usr/bin/env python3
"""Generate DOS serf animation sheets (PNG + JSON + GIF).

The original DOS game does not store ready-made serf animation sheets: serfs
are composed from a torso (with arms and team-colour mask) and a head, driven
by the 200 animation tables and the body-code tables in src/viewport.cc.
This script replays that exact composition for every serf type and its real
actions, using the DOS assets extracted in DataSourceCustom format.

Usage:
    python3 tools/generate_dos_serf_sheets.py \
        --pack archives/custom_hd8 \
        --out archives/dos_serf_sheets

Requires Pillow.
"""

import argparse
import configparser
import json
import re
import sys
from dataclasses import dataclass
from pathlib import Path

try:
    from PIL import Image, ImageDraw, ImageFont
except ImportError:
    sys.exit("Error: Pillow is required (pip install Pillow)")

REPO_ROOT = Path(__file__).resolve().parent.parent

SERF_TYPES = [
    "TRANSPORTER",
    "SAILOR",
    "DIGGER",
    "BUILDER",
    "TRANSPORTER_INVENTORY",
    "LUMBERJACK",
    "SAWMILLER",
    "STONECUTTER",
    "FORESTER",
    "MINER",
    "SMELTER",
    "FISHER",
    "PIGFARMER",
    "BUTCHER",
    "FARMER",
    "MILLER",
    "BAKER",
    "BOATBUILDER",
    "TOOLMAKER",
    "WEAPONSMITH",
    "GEOLOGIST",
    "GENERIC",
    "KNIGHT_0",
    "KNIGHT_1",
    "KNIGHT_2",
    "KNIGHT_3",
    "KNIGHT_4",
    "DEAD",
]

DIRECTION_NAMES = [
    "right",
    "down_right",
    "down",
    "left",
    "up_left",
    "up",
]

RESOURCE_NAMES = [
    "fish",
    "pig",
    "meat",
    "wheat",
    "flour",
    "bread",
    "lumber",
    "plank",
    "boat",
    "stone",
    "iron_ore",
    "steel",
    "coal",
    "gold_ore",
    "gold_bar",
    "shovel",
    "hammer",
    "rod",
    "cleaver",
    "scythe",
    "axe",
    "saw",
    "pick",
    "pincer",
    "sword",
    "shield",
]

# Resource::Type values used by serf_get_body().
RES_FISH = 0
RES_STONE = 9
RES_IRON_ORE = 10
RES_COAL = 12
RES_GOLD_ORE = 13

TRANSPORTER_TYPE = [
    0, 0x3000, 0x3500, 0x3b00, 0x4100, 0x4600, 0x4b00, 0x1400,
    0x700, 0x5100, 0x800, 0x1c00, 0x1d00, 0x1e00, 0x1a00, 0x1b00,
    0x6800, 0x6d00, 0x6500, 0x6700, 0x6b00, 0x6a00, 0x6600, 0x6900,
    0x6c00, 0x5700, 0x5600,
]

SAILOR_TYPE = [
    0, 0x3100, 0x3600, 0x3c00, 0x4200, 0x4700, 0x4c00, 0x1500,
    0x900, 0x7700, 0xa00, 0x2100, 0x2200, 0x2300, 0x1f00, 0x2000,
    0x6e00, 0x6f00, 0x7000, 0x7100, 0x7200, 0x7300, 0x7400, 0x7500,
    0x7600, 0x5f00, 0x6000,
]

TYPE_ID = {name: idx for idx, name in enumerate(SERF_TYPES)}

STATE_NAMES = {
    "StateNull": 0,
    "StateIdleInStock": 1,
    "StateWalking": 2,
    "StateTransporting": 3,
    "StateEnteringBuilding": 4,
    "StateLeavingBuilding": 5,
    "StateReadyToEnter": 6,
    "StateReadyToLeave": 7,
    "StateDigging": 8,
    "StateBuilding": 9,
    "StateBuildingCastle": 10,
    "StateMoveResourceOut": 11,
    "StateWaitForResourceOut": 12,
    "StateDropResourceOut": 13,
    "StateDelivering": 14,
    "StateReadyToLeaveInventory": 15,
    "StateFreeWalking": 16,
    "StateLogging": 17,
    "StatePlanningLogging": 18,
    "StatePlanningPlanting": 19,
    "StatePlanting": 20,
    "StatePlanningStoneCutting": 21,
    "StateStoneCutterFreeWalking": 22,
    "StateStoneCutting": 23,
    "StateSawing": 24,
    "StateLost": 25,
    "StateLostSailor": 26,
    "StateFreeSailing": 27,
    "StateEscapeBuilding": 28,
    "StateMining": 29,
    "StateSmelting": 30,
    "StatePlanningFishing": 31,
    "StateFishing": 32,
    "StatePlanningFarming": 33,
    "StateFarming": 34,
    "StateMilling": 35,
    "StateBaking": 36,
    "StatePigFarming": 37,
    "StateButchering": 38,
    "StateMakingWeapon": 39,
    "StateMakingTool": 40,
    "StateBuildingBoat": 41,
    "StateLookingForGeoSpot": 42,
    "StateSamplingGeoSpot": 43,
    "StateKnightEngagingBuilding": 44,
    "StateKnightPrepareAttacking": 45,
    "StateKnightLeaveForFight": 46,
    "StateKnightPrepareDefending": 47,
    "StateKnightAttacking": 48,
    "StateKnightDefending": 49,
    "StateKnightAttackingVictory": 50,
    "StateKnightAttackingDefeat": 51,
    "StateKnightOccupyEnemyBuilding": 52,
    "StateKnightFreeWalking": 53,
    "StateKnightEngageDefendingFree": 54,
    "StateKnightEngageAttackingFree": 55,
    "StateKnightEngageAttackingFreeJoin": 56,
    "StateKnightPrepareAttackingFree": 57,
    "StateKnightPrepareDefendingFree": 58,
    "StateKnightPrepareDefendingFreeWait": 59,
    "StateKnightAttackingFree": 60,
    "StateKnightDefendingFree": 61,
    "StateKnightAttackingVictoryFree": 62,
    "StateKnightDefendingVictoryFree": 63,
    "StateKnightAttackingFreeWait": 64,
    "StateKnightLeaveForWalkToFight": 65,
    "StateIdleOnPath": 66,
    "StateWaitIdleOnPath": 67,
    "StateWakeAtFlag": 68,
    "StateWakeOnPath": 69,
    "StateDefendingHut": 70,
    "StateDefendingTower": 71,
    "StateDefendingFortress": 72,
    "StateScatter": 73,
    "StateFinishedBuilding": 74,
    "StateDefendingCastle": 75,
    "StateKnightAttackingDefeatFree": 76,
}


class ActionError(RuntimeError):
    pass


def parse_int_array(source_text, name):
    match = re.search(
        r"const\s+int\s+" + re.escape(name) + r"\s*\[\s*\]\s*=\s*\{(.*?)\};",
        source_text,
        re.S,
    )
    if not match:
        raise ActionError(f"Could not find array {name} in source")
    return [int(token, 0) for token in
            re.findall(r"-?(?:0x[0-9a-fA-F]+|\d+)", match.group(1))]


def load_body_tables(viewport_cc):
    text = viewport_cc.read_text(encoding="utf-8")
    index1 = parse_int_array(text, "index1")
    index2 = parse_int_array(text, "index2")
    return index1, index2


def resolve_body(body, index1, index2):
    if body < 0 or body > 0xFFFF:
        return None, None
    high = (body >> 8) & 0xFF
    low = body & 0xFF
    hi = high * 2
    lo = low * 2
    if hi + 1 >= len(index1) or lo + 1 >= len(index2):
        return None, None
    base = index1[hi]
    head = index1[hi + 1]
    if base < 0:
        return None, None
    if head < 0:
        return base + index2[lo], None
    return base + index2[lo], head + index2[lo + 1]


def make_ctx(state="StateWalking", **kwargs):
    ctx = {"state": state}
    ctx.update(kwargs)
    return ctx


def body_code(type_id, t, ctx):
    """Python transcription of Viewport::serf_get_body()."""
    state = STATE_NAMES.get(ctx.get("state", "StateWalking"), 0)
    delivery = ctx.get("delivery", 0)
    fw1 = ctx.get("free_neg_dist1", 0)
    fw2 = ctx.get("free_neg_dist2", 0)
    leaving_field_b = ctx.get("leaving_field_B", 0)
    leaving_next = STATE_NAMES.get(ctx.get("leaving_next_state", ""), -1)
    mining_res = ctx.get("mining_res", 0)

    if type_id in (0, 21):  # Transporter, Generic
        if state == STATE_NAMES["StateIdleOnPath"]:
            return None
        if state in (STATE_NAMES["StateTransporting"],
                     STATE_NAMES["StateDelivering"]) and delivery != 0:
            t += TRANSPORTER_TYPE[delivery]
    elif type_id == 1:  # Sailor
        if ((state == STATE_NAMES["StateTransporting"] and delivery == 0) or
                state in (STATE_NAMES["StateLostSailor"],
                          STATE_NAMES["StateFreeSailing"])):
            t += 0x200
        elif state == STATE_NAMES["StateTransporting"]:
            t += SAILOR_TYPE[delivery]
        else:
            t += 0x100
    elif type_id == 2:  # Digger
        t += 0x300 if t < 0x80 else 0x380
    elif type_id == 3:  # Builder
        t += 0x500 if t < 0x80 else 0x580
    elif type_id == 4:  # TransporterInventory
        if state == STATE_NAMES["StateBuildingCastle"]:
            return None
        t += TRANSPORTER_TYPE[delivery]
    elif type_id == 5:  # Lumberjack
        if t < 0x80:
            if (state == STATE_NAMES["StateFreeWalking"] and
                    fw1 == -128 and fw2 == 1):
                t += 0x1000
            else:
                t += 0xB00
        else:
            t += 0xE80
    elif type_id == 6:  # Sawmiller
        if t < 0x80:
            if (state == STATE_NAMES["StateLeavingBuilding"] and
                    leaving_next == STATE_NAMES["StateDropResourceOut"]):
                t += 0x1700
            else:
                t += 0xC00
        else:
            t += 0x1580
    elif type_id == 7:  # Stonecutter
        if t < 0x80:
            if ((state == STATE_NAMES["StateFreeWalking"] and
                 fw1 == -128 and fw2 == 1) or
                    (state == STATE_NAMES["StateStoneCutting"] and fw1 == 2)):
                t += 0x1200
            else:
                t += 0xD00
        else:
            t += 0x1280
    elif type_id == 8:  # Forester
        t += 0xE00 if t < 0x80 else 0x1080
    elif type_id == 9:  # Miner
        if t < 0x80:
            mining_cond = (state == STATE_NAMES["StateMining"] and
                           mining_res != 0)
            leaving_cond = (state == STATE_NAMES["StateLeavingBuilding"] and
                            leaving_next == STATE_NAMES["StateDropResourceOut"])
            if not mining_cond and not leaving_cond:
                t += 0x1800
            else:
                if state == STATE_NAMES["StateMining"]:
                    res = mining_res - 1
                else:
                    res = leaving_field_b - 1
                if res == RES_STONE:
                    t += 0x2700
                elif res == RES_IRON_ORE:
                    t += 0x2500
                elif res == RES_COAL:
                    t += 0x2600
                elif res == RES_GOLD_ORE:
                    t += 0x2400
                else:
                    raise ActionError(f"Miner invalid resource {res}")
        else:
            t += 0x2A80
    elif type_id == 10:  # Smelter
        if t < 0x80:
            if (state == STATE_NAMES["StateLeavingBuilding"] and
                    leaving_next == STATE_NAMES["StateDropResourceOut"]):
                t += 0x2900 if leaving_field_b == 1 + 11 else 0x2800
            else:
                t += 0x1900
        else:
            t += 0x2980
    elif type_id == 11:  # Fisher
        if t < 0x80:
            if (state == STATE_NAMES["StateFreeWalking"] and
                    fw1 == -128 and fw2 == 1):
                t += 0x2F00
            else:
                t += 0x2C00
        else:
            t += 0x2D80 if fw2 == 1 else 0x2C80
    elif type_id == 12:  # PigFarmer
        if t < 0x80:
            if (state == STATE_NAMES["StateLeavingBuilding"] and
                    leaving_next == STATE_NAMES["StateDropResourceOut"]):
                t += 0x3400
            else:
                t += 0x3200
        else:
            t += 0x3280
    elif type_id == 13:  # Butcher
        if t < 0x80:
            if (state == STATE_NAMES["StateLeavingBuilding"] and
                    leaving_next == STATE_NAMES["StateDropResourceOut"]):
                t += 0x3A00
            else:
                t += 0x3700
        else:
            t += 0x3780
    elif type_id == 14:  # Farmer
        if t < 0x80:
            if (state == STATE_NAMES["StateFreeWalking"] and
                    fw1 == -128 and fw2 == 1):
                t += 0x4000
            else:
                t += 0x3D00
        else:
            t += 0x3D80 if fw1 == 0 else 0x3E80
    elif type_id == 15:  # Miller
        if t < 0x80:
            if (state == STATE_NAMES["StateLeavingBuilding"] and
                    leaving_next == STATE_NAMES["StateDropResourceOut"]):
                t += 0x4500
            else:
                t += 0x4300
        else:
            t += 0x4380
    elif type_id == 16:  # Baker
        if t < 0x80:
            if (state == STATE_NAMES["StateLeavingBuilding"] and
                    leaving_next == STATE_NAMES["StateDropResourceOut"]):
                t += 0x4A00
            else:
                t += 0x4800
        else:
            t += 0x4880
    elif type_id == 17:  # BoatBuilder
        if t < 0x80:
            if (state == STATE_NAMES["StateLeavingBuilding"] and
                    leaving_next == STATE_NAMES["StateDropResourceOut"]):
                t += 0x5000
            else:
                t += 0x4E00
        else:
            t += 0x4E80
    elif type_id == 18:  # Toolmaker
        if t < 0x80:
            if (state == STATE_NAMES["StateLeavingBuilding"] and
                    leaving_next == STATE_NAMES["StateDropResourceOut"]):
                tool_offsets = {
                    15: 0x5A00, 16: 0x5B00, 17: 0x5C00, 18: 0x5D00,
                    19: 0x5E00, 20: 0x6100, 21: 0x6200, 22: 0x6300,
                    23: 0x6400,
                }
                res = leaving_field_b - 1
                if res not in tool_offsets:
                    raise ActionError(f"Toolmaker invalid resource {res}")
                t += tool_offsets[res]
            else:
                t += 0x5800
        else:
            t += 0x5880
    elif type_id == 19:  # WeaponSmith
        if t < 0x80:
            if (state == STATE_NAMES["StateLeavingBuilding"] and
                    leaving_next == STATE_NAMES["StateDropResourceOut"]):
                t += 0x5500 if leaving_field_b == 1 + 24 else 0x5400
            else:
                t += 0x5200
        else:
            t += 0x5280
    elif type_id == 20:  # Geologist
        t += 0x3900 if t < 0x80 else 0x4C80
    elif 22 <= type_id <= 26:  # Knights
        k = type_id - 22
        if t < 0x80:
            t += 0x7800 + 0x100 * k
        elif t < 0xC0:
            t += 0x7CD0 + 0x200 * k
        else:
            t += 0x7D90 + 0x200 * k
    elif type_id == 27:  # Dead
        t += 0x8700
    else:
        raise ActionError(f"Unknown serf type id {type_id}")

    return t & 0xFFFF


@dataclass
class SpriteEntry:
    image_path: str
    mask_path: str = ""
    delta_x: int = 0
    delta_y: int = 0
    offset_x: int = 0
    offset_y: int = 0


class SpritePack:
    def __init__(self, pack_dir):
        self.pack_dir = Path(pack_dir)
        root_meta = configparser.ConfigParser(strict=False)
        if not (self.pack_dir / "meta.ini").exists():
            raise ActionError(f"Missing root meta.ini in {pack_dir}")
        root_meta.read(self.pack_dir / "meta.ini")
        self.scale = int(root_meta.get("general", "scale", fallback="1"))
        if self.scale <= 0:
            raise ActionError(f"Invalid pack scale {self.scale}")
        self.torso = self._load_resource_meta("serf_torso")
        self.head = self._load_resource_meta("serf_head")
        self.animations = self._load_animations()
        self._torso_cache = {}
        self._head_cache = {}
        self._frame_cache = {}

    def _load_resource_meta(self, family):
        family_dir = self.pack_dir / family
        meta = configparser.ConfigParser(strict=False)
        meta_path = family_dir / "meta.ini"
        if not meta_path.exists():
            raise ActionError(f"Missing {meta_path}")
        meta.read(meta_path)
        entries = {}
        div = self.scale
        for section in meta.sections():
            try:
                index = int(section)
            except ValueError:
                continue
            sec = meta[section]
            entries[index] = SpriteEntry(
                image_path=sec.get("image_path", ""),
                mask_path=sec.get("mask_path", ""),
                delta_x=int(sec.get("delta_x", "0")) // div,
                delta_y=int(sec.get("delta_y", "0")) // div,
                offset_x=int(sec.get("offset_x", "0")) // div,
                offset_y=int(sec.get("offset_y", "0")) // div,
            )
        return entries

    def _load_animations(self):
        anim_dir = self.pack_dir / "animation"
        animations = []
        for anim_id in range(200):
            path = anim_dir / f"{anim_id:03d}.ini"
            if not path.exists():
                raise ActionError(f"Missing animation table {path}")
            cfg = configparser.ConfigParser(strict=False)
            cfg.read(path)
            count = int(cfg.get("general", "count", fallback="0"))
            phases = []
            for phase in range(count):
                section = f"{phase:03d}"
                phases.append((
                    int(cfg.get(section, "sprite")),
                    int(cfg.get(section, "x")),
                    int(cfg.get(section, "y")),
                ))
            animations.append(phases)
        return animations

    def _load_native(self, path):
        image = Image.open(path).convert("RGBA")
        if self.scale != 1:
            if image.width % self.scale or image.height % self.scale:
                raise ActionError(
                    f"Image {path} size {image.size} not divisible by scale "
                    f"{self.scale}"
                )
            image = image.resize(
                (image.width // self.scale, image.height // self.scale),
                Image.NEAREST,
            )
        return image

    def has_torso(self, index):
        return index in self.torso

    def has_head(self, index):
        return index is None or index in self.head

    def get_torso(self, index, team_rgb):
        key = (index, team_rgb)
        cached = self._torso_cache.get(key)
        if cached is not None:
            return cached
        if index not in self.torso:
            raise ActionError(f"Missing serf_torso[{index}]")
        entry = self.torso[index]
        image = self._load_native(self.pack_dir / "serf_torso" / entry.image_path)
        if entry.mask_path:
            mask = self._load_native(self.pack_dir / "serf_torso" / entry.mask_path)
            if mask.size != image.size:
                raise ActionError(
                    f"Torso {index} image/mask size mismatch: "
                    f"{image.size} vs {mask.size}"
                )
            color_layer = Image.new("RGBA", image.size, (0, 0, 0, 0))
            color_layer.paste((team_rgb[0], team_rgb[1], team_rgb[2], 255),
                              (0, 0), mask.getchannel("A"))
            image = Image.alpha_composite(color_layer, image)
        self._torso_cache[key] = image
        return image

    def get_head(self, index):
        if index is None:
            return None
        cached = self._head_cache.get(index)
        if cached is not None:
            return cached
        if index not in self.head:
            raise ActionError(f"Missing serf_head[{index}]")
        entry = self.head[index]
        image = self._load_native(self.pack_dir / "serf_head" / entry.image_path)
        self._head_cache[index] = image
        return image

    def compose(self, torso_index, head_index, team_rgb):
        """Return (image, x, y) with image top-left at (x, y) relative to anchor."""
        key = (torso_index, head_index, team_rgb)
        cached = self._frame_cache.get(key)
        if cached is not None:
            return cached
        if torso_index not in self.torso:
            raise ActionError(f"Missing serf_torso[{torso_index}]")
        torso_entry = self.torso[torso_index]
        torso_img = self.get_torso(torso_index, team_rgb)
        t_left = torso_entry.offset_x
        t_top = torso_entry.offset_y
        images = [(torso_img, t_left, t_top)]
        if head_index is not None:
            if head_index not in self.head:
                raise ActionError(f"Missing serf_head[{head_index}]")
            head_entry = self.head[head_index]
            head_img = self.get_head(head_index)
            h_left = torso_entry.delta_x + head_entry.offset_x
            h_top = torso_entry.delta_y + head_entry.offset_y
            images.append((head_img, h_left, h_top))
        min_x = min(x for _, x, _ in images)
        min_y = min(y for _, _, y in images)
        max_x = max(x + im.width for im, x, _ in images)
        max_y = max(y + im.height for im, _, y in images)
        canvas = Image.new("RGBA", (max_x - min_x, max_y - min_y), (0, 0, 0, 0))
        for img, x, y in images:
            canvas.alpha_composite(img, dest=(x - min_x, y - min_y))
        result = (canvas, min_x, min_y)
        self._frame_cache[key] = result
        return result


@dataclass
class Frame:
    body: int
    torso: int
    head: object
    x: int
    y: int
    sprite: object = None


@dataclass
class Row:
    label: str
    frames: list
    direction: object = None


@dataclass
class BuiltAction:
    name: str
    kind: str
    animation_ids: list
    rows: list
    gif_direction: int
    playback: list
    extra: dict


def action_directions(name, ctx, phases=8, directions=6, gif_direction=1,
                      phase_entries=8):
    return {
        "name": name,
        "kind": "directions",
        "ctx": ctx,
        "phases": phases,
        "directions": directions,
        "gif_direction": gif_direction,
        "phase_entries": phase_entries,
    }


def action_anim(name, segments, extra=None, gif_segments=None):
    return {
        "name": name,
        "kind": "anim",
        "segments": segments,
        "gif_segments": gif_segments,
        "gif_direction": 1,
        "extra": extra or {},
    }


def seg(anim_id, **ctx):
    return {"anim": anim_id, "ctx": ctx}


def build_action(type_id, action_spec, pack, index1, index2):
    name = action_spec["name"]
    kind = action_spec["kind"]
    if kind == "directions":
        ctx = action_spec["ctx"]
        phases = action_spec["phases"]
        directions = action_spec["directions"]
        rows = []
        by_direction = {}
        for direction in range(directions):
            frames = []
            for phase in range(phases):
                t = direction * 8 + phase
                body = body_code(type_id, t, ctx)
                if body is None:
                    raise ActionError(
                        f"{SERF_TYPES[type_id]} {name}: body None for "
                        f"dir {direction} phase {phase}"
                    )
                torso, head = resolve_body(body, index1, index2)
                if torso is None or not pack.has_torso(torso) or not pack.has_head(head):
                    raise ActionError(
                        f"{SERF_TYPES[type_id]} {name}: missing sprite for "
                        f"body=0x{body:04x} dir={direction} phase={phase}: "
                        f"torso={torso} head={head}"
                    )
                frames.append(Frame(body, torso, head, 0, 0, sprite=t))
            by_direction[direction] = frames
            dir_name = DIRECTION_NAMES[direction] if direction < len(DIRECTION_NAMES) else str(direction)
            rows.append(Row(f"{name} dir {direction} ({dir_name})", frames, direction))
        gif_dir = action_spec.get("gif_direction", 1)
        phase_entries = action_spec.get("phase_entries", 8)
        playback = [
            {
                "torso": f.torso,
                "head": f.head,
                "x": 0,
                "y": 0,
                "entries": phase_entries,
            }
            for f in by_direction.get(gif_dir, [])
        ]
        return BuiltAction(
            name=name,
            kind=kind,
            animation_ids=[],
            rows=rows,
            gif_direction=gif_dir,
            playback=playback,
            extra={},
        )

    segments = action_spec["segments"]
    grouped = []
    animation_ids = []

    def iter_frames(segments_list):
        for segment in segments_list:
            anim_id = segment["anim"]
            ctx = make_ctx(**segment.get("ctx", {}))
            eff_type = segment.get("type", action_spec.get("type", type_id))
            table = pack.animations[anim_id]
            for sprite, x, y in reversed(table):
                body = body_code(eff_type, sprite, ctx)
                if body is None:
                    continue
                torso, head = resolve_body(body, index1, index2)
                if (torso is None or not pack.has_torso(torso) or
                        not pack.has_head(head)):
                    raise ActionError(
                        f"{SERF_TYPES[type_id]} {name}: missing sprite for "
                        f"anim={anim_id} sprite={sprite} body=0x{body:04x}: "
                        f"torso={torso} head={head}"
                    )
                yield anim_id, Frame(body, torso, head, x, y, sprite=sprite)

    for anim_id, frame in iter_frames(segments):
        animation_ids.append(anim_id)
        # Sheet columns: unique rendered torso+head, in playback order.
        if not any((f.torso, f.head) == (frame.torso, frame.head)
                   for f in grouped):
            grouped.append(frame)

    gif_segments = action_spec.get("gif_segments") or segments
    gif_animation_ids = []
    playback = []
    current_key = None
    current_frame = None
    current_entries = 0
    for anim_id, frame in iter_frames(gif_segments):
        gif_animation_ids.append(anim_id)
        key = (frame.torso, frame.head, frame.x, frame.y)
        if key == current_key:
            current_entries += 1
        else:
            if current_frame is not None:
                playback.append((current_frame, current_entries))
            current_key = key
            current_frame = frame
            current_entries = 1
    if current_frame is not None:
        playback.append((current_frame, current_entries))

    label = name
    if action_spec.get("extra", {}).get("label"):
        label = action_spec["extra"]["label"]
    rows = [Row(label, grouped, None)]
    playback_meta = [
        {
            "torso": f.torso,
            "head": f.head,
            "x": f.x,
            "y": f.y,
            "entries": entries,
        }
        for f, entries in playback
    ]
    extra = dict(action_spec.get("extra", {}))
    if gif_segments is not segments:
        extra["gif_animation_ids"] = list(dict.fromkeys(gif_animation_ids))
    return BuiltAction(
        name=name,
        kind=kind,
        animation_ids=list(dict.fromkeys(animation_ids)),
        rows=rows,
        gif_direction=action_spec.get("gif_direction", 1),
        playback=playback_meta,
        extra=extra,
    )


def action_walk():
    return action_directions("walk", make_ctx("StateWalking"), phases=8)


def action_idle():
    return action_directions("idle", make_ctx("StateWalking"), phases=1,
                             phase_entries=8)


def action_boat():
    return action_directions("boat", make_ctx("StateTransporting", delivery=0),
                             phases=8)


def action_death(knight_index=None, all_levels=False, name="death",
                 label="death"):
    # A dying knight becomes TypeDead before rendering: animations 169..173
    # (defender dies) and 174..178 (attacker dies) select the two corpse
    # frames of the matching knight level (6+2*k, 7+2*k).
    if all_levels:
        segments = [{"anim": anim_id, "ctx": make_ctx("StateNull"),
                     "type": 27} for anim_id in range(169, 179)]
        gif_segments = [{"anim": 169, "ctx": make_ctx("StateNull"),
                         "type": 27}]
        return action_anim(name, segments,
                           extra={"label": label},
                           gif_segments=gif_segments)
    k = 0 if knight_index is None else knight_index
    segments = [
        {"anim": 169 + k, "ctx": make_ctx("StateNull"), "type": 27},
        {"anim": 174 + k, "ctx": make_ctx("StateNull"), "type": 27},
    ]
    gif_segments = [{"anim": 169 + k, "ctx": make_ctx("StateNull"),
                     "type": 27}]
    return action_anim(name, segments,
                       extra={"label": label},
                       gif_segments=gif_segments)


def action_dead_level(knight_index):
    return action_death(
        knight_index=knight_index,
        name=f"death_knight_{knight_index}",
        label=f"death knight {knight_index}")


def action_fight():
    return action_anim(
        "fight",
        [seg(anim_id, state="StateKnightAttacking")
         for anim_id in range(147, 167)],
    )


def action_victory():
    return action_anim(
        "victory",
        [seg(168, state="StateKnightAttackingVictory"),
         seg(180, state="StateKnightAttackingVictory")],
    )


def action_log():
    return action_anim(
        "log",
        [seg(anim_id, state="StateLogging")
         for anim_id in (116, 117, 118, 119, 120)],
    )


def action_build():
    segments = []
    for anim_id in (98, 102, 103, 104, 105, 100, 106, 107, 108, 109):
        segments.append(seg(anim_id, state="StateBuilding"))
    # One hammer cycle is enough for the animated preview (the full sheet
    # still contains every unique frame from all building variants).
    gif_segments = [seg(102, state="StateBuilding")]
    return action_anim("build", segments, gif_segments=gif_segments)


def action_mine(resource_id, resource_name):
    segments = [
        seg(125, state="StateMining", mining_res=0),
        seg(126, state="StateMining", mining_res=0),
        seg(127, state="StateMining", mining_res=0),
        seg(128, state="StateMining", mining_res=resource_id + 1),
    ]
    return action_anim("mine_" + resource_name, segments,
                       extra={"label": "mine " + resource_name})


def action_smelt_steel():
    return action_anim("smelt_steel", [seg(130, state="StateSmelting")],
                       extra={"label": "smelt steel"})


def action_smelt_gold():
    return action_anim("smelt_gold", [seg(129, state="StateSmelting")],
                       extra={"label": "smelt gold"})


def action_fish():
    return action_anim(
        "fish",
        [seg(anim_id, state="StateFishing", free_neg_dist2=0)
         for anim_id in (131, 132, 133, 134)],
    )


def action_farm_sow():
    return action_anim("sow", [seg(135, state="StateFarming",
                                   free_neg_dist1=0)],
                       extra={"label": "sow"})


def action_farm_harvest():
    return action_anim("harvest", [seg(136, state="StateFarming",
                                       free_neg_dist1=1)],
                       extra={"label": "harvest"})


def action_plant():
    return action_anim(
        "plant",
        [seg(121, state="StatePlanting"),
         seg(122, state="StatePlanting")],
    )


def action_boat_build():
    return action_anim(
        "build_boat",
        [seg(146, state="StateBuildingBoat"),
         seg(145, state="StateBuildingBoat")],
    )


def action_geo():
    return action_anim(
        "sample",
        [seg(141, state="StateSamplingGeoSpot"),
         seg(142, state="StateSamplingGeoSpot")],
    )


def character_specs():
    """Return ordered dict: character name -> {type_id, actions, extra_sheets}."""
    specs = {}

    def base_actions():
        return [action_walk(), action_idle()]

    for name in SERF_TYPES:
        type_id = TYPE_ID[name]
        key = name.lower()
        actions = []
        extra = {}
        if name == "TRANSPORTER":
            actions = base_actions()
            extra["carry"] = {"kind": "carry", "offset_table": TRANSPORTER_TYPE}
        elif name == "GENERIC":
            actions = base_actions()
            extra["carry"] = {"kind": "carry", "offset_table": TRANSPORTER_TYPE}
        elif name == "TRANSPORTER_INVENTORY":
            actions = base_actions()
            extra["carry"] = {"kind": "carry", "offset_table": TRANSPORTER_TYPE}
        elif name == "SAILOR":
            actions = base_actions() + [action_boat()]
            extra["carry"] = {"kind": "sailor_carry", "offset_table": SAILOR_TYPE}
        elif name == "DIGGER":
            actions = base_actions() + [action_anim(
                "dig", [seg(87, state="StateDigging"),
                        seg(88, state="StateDigging")])]
        elif name == "BUILDER":
            actions = base_actions() + [action_build()]
        elif name == "LUMBERJACK":
            actions = base_actions() + [action_log()]
        elif name == "SAWMILLER":
            actions = base_actions() + [action_anim(
                "saw", [seg(124, state="StateSawing")])]
        elif name == "STONECUTTER":
            actions = base_actions() + [action_anim(
                "cut_stone",
                [seg(123, state="StateStoneCutting", free_neg_dist1=1)])]
        elif name == "FORESTER":
            actions = base_actions() + [action_plant()]
        elif name == "MINER":
            actions = base_actions() + [
                action_mine(RES_STONE, "stone"),
                action_mine(RES_COAL, "coal"),
                action_mine(RES_IRON_ORE, "iron"),
                action_mine(RES_GOLD_ORE, "gold"),
            ]
        elif name == "SMELTER":
            actions = base_actions() + [action_smelt_steel(), action_smelt_gold()]
        elif name == "FISHER":
            actions = base_actions() + [action_fish()]
        elif name == "PIGFARMER":
            actions = base_actions() + [action_anim(
                "farm_pigs", [seg(139, state="StatePigFarming")])]
        elif name == "BUTCHER":
            actions = base_actions() + [action_anim(
                "butcher", [seg(140, state="StateButchering")])]
        elif name == "FARMER":
            actions = base_actions() + [action_farm_sow(),
                                        action_farm_harvest()]
        elif name == "MILLER":
            actions = base_actions() + [action_anim(
                "mill", [seg(137, state="StateMilling")])]
        elif name == "BAKER":
            actions = base_actions() + [action_anim(
                "bake", [seg(138, state="StateBaking")])]
        elif name == "BOATBUILDER":
            actions = base_actions() + [action_boat_build()]
        elif name == "TOOLMAKER":
            actions = base_actions() + [action_anim(
                "make_tool", [seg(144, state="StateMakingTool")])]
        elif name == "WEAPONSMITH":
            actions = base_actions() + [action_anim(
                "make_weapon", [seg(143, state="StateMakingWeapon")])]
        elif name == "GEOLOGIST":
            actions = base_actions() + [action_geo()]
        elif name in ("KNIGHT_0", "KNIGHT_1", "KNIGHT_2", "KNIGHT_3",
                      "KNIGHT_4"):
            knight_index = int(name[-1])
            actions = base_actions() + [action_fight(), action_victory(),
                                        action_death(knight_index)]
        elif name == "DEAD":
            actions = [action_dead_level(k) for k in range(5)]
        specs[key] = {
            "name": name,
            "type_id": type_id,
            "actions": actions,
            "extra_sheets": extra,
        }
    return specs


def text_bbox(font, text):
    if hasattr(font, "getbbox"):
        return font.getbbox(text)
    return font.getsize(text)


def make_checkerboard(width, height, block=4, c1=(232, 232, 232),
                      c2=(210, 210, 210)):
    image = Image.new("RGBA", (width, height), c1 + (255,))
    draw = ImageDraw.Draw(image)
    for y in range(0, height, block):
        for x in range(0, width, block):
            if ((x // block) + (y // block)) & 1:
                draw.rectangle([x, y, x + block - 1, y + block - 1], fill=c2 + (255,))
    return image


def render_sheet(character_key, type_name, built_actions, pack, team_rgb,
                 out_native, title_suffix=""):
    # Flatten rows from actions.
    row_items = []
    for action in built_actions:
        for row in action.rows:
            row_items.append((action, row))
    if not row_items:
        raise ActionError(f"{character_key}: no rows")

    font = ImageFont.load_default()
    title_text = f"{type_name} - DOS serf animation sheet{title_suffix}"
    dummy = ImageDraw.Draw(Image.new("RGB", (1, 1)))
    font_h = max(8, dummy.textbbox((0, 0), "Ag")[3])

    # Compute global frame bounding box relative to anchor.
    min_x = min_y = 10**9
    max_x = max_y = -10**9
    for _, row in row_items:
        for frame in row.frames:
            img, left, top = pack.compose(frame.torso, frame.head, team_rgb)
            min_x = min(min_x, left)
            min_y = min(min_y, top)
            max_x = max(max_x, left + img.width)
            max_y = max(max_y, top + img.height)
    pad = 3
    cell_w = (max_x - min_x) + 2 * pad
    cell_h = max((max_y - min_y) + 2 * pad, font_h + 4)
    anchor_x = -min_x + pad
    anchor_y = -min_y + pad

    max_cols = max(len(row.frames) for _, row in row_items)
    label_width = max(
        font_h + 4,
        max(dummy.textbbox((0, 0), row.label)[2] for _, row in row_items) + 2 * pad,
    )
    margin = 4
    title_h = font_h + 6
    header_h = font_h + 2
    title_width = dummy.textbbox((0, 0), title_text)[2]
    total_w = max(margin * 2 + label_width + max_cols * cell_w,
                  margin * 2 + title_width)
    total_h = margin * 2 + title_h + header_h + len(row_items) * cell_h

    sheet = make_checkerboard(total_w, total_h, block=4)
    draw = ImageDraw.Draw(sheet)
    # Solid backgrounds for title/header/labels.
    bg = (247, 247, 247, 255)
    draw.rectangle([0, 0, total_w - 1, margin + title_h + header_h - 1], fill=bg)
    draw.rectangle([0, margin + title_h + header_h, margin + label_width,
                    total_h - 1], fill=bg)
    draw.text((margin, margin), title_text, fill=(20, 20, 20, 255), font=font)
    grid_top = margin + title_h + header_h
    grid_left = margin + label_width

    # Column header numbers.
    for col in range(max_cols):
        header = str(col)
        tw = dummy.textbbox((0, 0), header)[2]
        x = grid_left + col * cell_w + (cell_w - tw) // 2
        draw.text((x, margin + title_h), header, fill=(60, 60, 60, 255),
                  font=font)

    row_meta = []
    for row_idx, (action, row) in enumerate(row_items):
        y = grid_top + row_idx * cell_h
        # Row label.
        draw.text((margin, y + (cell_h - font_h) // 2), row.label,
                  fill=(20, 20, 20, 255), font=font)
        frames_meta = []
        for col, frame in enumerate(row.frames):
            x0 = grid_left + col * cell_w
            # Cell border.
            draw.rectangle([x0, y, x0 + cell_w - 1, y + cell_h - 1],
                           outline=(150, 150, 150, 255))
            img, left, top = pack.compose(frame.torso, frame.head, team_rgb)
            px = x0 + anchor_x + left
            py = y + anchor_y + top
            sheet.alpha_composite(img, dest=(px, py))
            frames_meta.append({
                "col": col,
                "cell": [x0, y, cell_w, cell_h],
                "paste": [px, py, img.width, img.height],
                "body": frame.body,
                "torso": frame.torso,
                "head": frame.head,
                "animation_x": frame.x,
                "animation_y": frame.y,
                "sprite": frame.sprite,
            })
        row_meta.append({
            "label": row.label,
            "direction": row.direction,
            "y": y,
            "cell_height": cell_h,
            "frames": frames_meta,
        })

    out_native.parent.mkdir(parents=True, exist_ok=True)
    sheet.save(out_native)
    layout = {
        "width": total_w,
        "height": total_h,
        "cell_width": cell_w,
        "cell_height": cell_h,
        "anchor": [anchor_x, anchor_y],
        "label_width": label_width,
        "max_columns": max_cols,
        "margin": margin,
        "title_height": title_h,
        "header_height": header_h,
    }
    return layout, row_meta


def build_gif_frame_layers(pack, frames, team_rgb):
    """frames: list of (torso, head, ax, ay). Return bbox info and images."""
    min_x = min_y = 10**9
    max_x = max_y = -10**9
    composed = []
    for torso, head, ax, ay in frames:
        img, left, top = pack.compose(torso, head, team_rgb)
        x = left + ax
        y = top + ay
        min_x = min(min_x, x)
        min_y = min(min_y, y)
        max_x = max(max_x, x + img.width)
        max_y = max(max_y, y + img.height)
        composed.append((img, x, y))
    return composed, min_x, min_y, max_x, max_y


def save_gif(path, pack, frames, team_rgb, entry_ms, gif_scale, pad=2):
    """frames: list of (torso, head, anim_x, anim_y, entries)."""
    if not frames:
        return
    layers_spec = [(f[0], f[1], f[2], f[3]) for f in frames]
    composed, min_x, min_y, max_x, max_y = build_gif_frame_layers(
        pack, layers_spec, team_rgb)
    w = (max_x - min_x) + 2 * pad
    h = (max_y - min_y) + 2 * pad
    bg = make_checkerboard(w, h, block=2)
    pil_frames = []
    durations = []
    for (torso, head, ax, ay, entries), (img, x, y) in zip(frames, composed):
        frame = bg.copy()
        frame.alpha_composite(img, dest=(x - min_x + pad, y - min_y + pad))
        if gif_scale != 1:
            frame = frame.resize((w * gif_scale, h * gif_scale), Image.NEAREST)
        pil_frames.append(frame.convert("RGB").convert("P", palette=Image.ADAPTIVE))
        durations.append(max(20, int(entries) * int(entry_ms)))
    path.parent.mkdir(parents=True, exist_ok=True)
    pil_frames[0].save(
        path,
        save_all=True,
        append_images=pil_frames[1:],
        duration=durations,
        loop=0,
        disposal=2,
        optimize=False,
    )


def build_gifs_for_action(pack, action, team_rgb, out_root, character_key,
                          entry_ms, gif_scale, gifs_enabled):
    """Generate gifs for a BuiltAction. Return dict action_name -> rel path."""
    if not gifs_enabled:
        return {}
    frames = [(item["torso"], item["head"], item["x"], item["y"],
               item["entries"]) for item in action.playback]
    if not frames:
        return {}
    path = out_root / "gifs" / f"{character_key}_{action.name}.gif"
    save_gif(path, pack, frames, team_rgb, entry_ms, gif_scale)
    return {action.name: str(path.relative_to(out_root))}


def build_carry_sheet_and_gifs(character_key, type_name, spec, pack, index1,
                               index2, team_rgb, out_dir, gifs_enabled,
                               entry_ms, gif_scale, sheet_scale):
    """Build dedicated cargo sheet and per-resource GIFs."""
    kind = spec["kind"]
    offset_table = spec["offset_table"]
    if kind == "carry":
        state = "StateTransporting"
        action_label = "carry"
    else:  # sailor_carry
        state = "StateTransporting"
        action_label = "carry"

    rows = []
    playback_by_resource = {}
    for res_idx, res_name in enumerate(RESOURCE_NAMES):
        delivery = res_idx + 1
        frames = []
        for direction in range(6):
            for phase in range(8):
                t = direction * 8 + phase
                ctx = make_ctx(state, delivery=delivery)
                body = body_code(TYPE_ID[type_name], t, ctx)
                if body is None:
                    raise ActionError(f"{character_key} carry {res_name}: body None")
                torso, head = resolve_body(body, index1, index2)
                if torso is None or not pack.has_torso(torso) or not pack.has_head(head):
                    raise ActionError(
                        f"{character_key} carry {res_name}: missing sprite "
                        f"body=0x{body:04x} torso={torso} head={head}"
                    )
                frames.append(Frame(body, torso, head, 0, 0, sprite=t))
        rows.append(Row(f"carry {res_name}", frames, None))
        dir_frames = frames[1 * 8: 1 * 8 + 8]
        playback_by_resource[res_name] = [
            {"torso": f.torso, "head": f.head, "x": 0, "y": 0, "entries": 8}
            for f in dir_frames
        ]

    # Render with a small wrapper action so render_sheet handles it.
    wrapper = BuiltAction(
        name=action_label,
        kind="carry",
        animation_ids=[],
        rows=rows,
        gif_direction=1,
        playback=[],
        extra={"label": action_label},
    )
    sheet_stem = f"{character_key}_carry"
    out_native = out_dir / "sheets" / f"{sheet_stem}.png"
    layout, row_meta = render_sheet(
        character_key, type_name, [wrapper], pack, team_rgb, out_native,
        title_suffix=" - cargo")
    out_4x = out_dir / "sheets_4x" / f"{sheet_stem}.png"
    out_4x.parent.mkdir(parents=True, exist_ok=True)
    img = Image.open(out_native)
    img.resize((img.width * sheet_scale, img.height * sheet_scale),
               Image.NEAREST).save(out_4x)

    gifs = {}
    if gifs_enabled:
        for res_name, playback in playback_by_resource.items():
            frames = [(p["torso"], p["head"], p["x"], p["y"], p["entries"])
                      for p in playback]
            path = out_dir / "gifs" / f"{character_key}_carry_{res_name}.gif"
            save_gif(path, pack, frames, team_rgb, entry_ms, gif_scale)
            gifs["carry_" + res_name] = str(path.relative_to(out_dir))

    action_meta = {
        "kind": "carry",
        "animation_ids": [],
        "sheet": str(out_native.relative_to(out_dir)),
        "sheet_4x": str(out_4x.relative_to(out_dir)),
        "layout": layout,
        "rows": row_meta,
        "gifs": gifs,
        "resources": RESOURCE_NAMES,
    }
    return sheet_stem, action_meta


def make_manifest_action_meta(action, layout, row_meta, gifs):
    meta = {
        "kind": action.kind,
        "animation_ids": action.animation_ids,
        "gif_direction": action.gif_direction,
        "playback": action.playback,
        "rows": row_meta,
        "gifs": gifs,
    }
    if "gif_animation_ids" in action.extra:
        meta["gif_animation_ids"] = action.extra["gif_animation_ids"]
    return meta


def render_character(spec, pack, index1, index2, team_rgb, out_dir,
                     gifs_enabled, entry_ms, gif_scale, sheet_scale):
    character_key = spec["name"].lower()
    type_id = spec["type_id"]
    type_name = spec["name"]
    built_actions = []
    for action_spec in spec["actions"]:
        built_actions.append(build_action(type_id, action_spec, pack,
                                          index1, index2))
    out_native = out_dir / "sheets" / f"{character_key}.png"
    layout, row_meta_by_action = render_sheet(
        character_key, type_name, built_actions, pack, team_rgb, out_native)
    out_4x = out_dir / "sheets_4x" / f"{character_key}.png"
    out_4x.parent.mkdir(parents=True, exist_ok=True)
    img = Image.open(out_native)
    img.resize((img.width * sheet_scale, img.height * sheet_scale),
               Image.NEAREST).save(out_4x)

    actions_meta = {}
    gifs_meta = {}
    # Split row metadata by action: recompute slice boundaries.
    row_cursor = 0
    for action in built_actions:
        n_rows = len(action.rows)
        action_rows = row_meta_by_action[row_cursor:row_cursor + n_rows]
        row_cursor += n_rows
        gifs = build_gifs_for_action(
            pack, action, team_rgb, out_dir, character_key,
            entry_ms, gif_scale, gifs_enabled)
        if gifs:
            gifs_meta.update(gifs)
        actions_meta[action.name] = make_manifest_action_meta(
            action, layout, action_rows, gifs)

    result = {
        "type_id": type_id,
        "name": type_name,
        "sheet": str(out_native.relative_to(out_dir)),
        "sheet_4x": str(out_4x.relative_to(out_dir)),
        "layout": layout,
        "actions": actions_meta,
        "gifs": gifs_meta,
        "extra_sheets": {},
    }

    for extra_name, extra_spec in spec.get("extra_sheets", {}).items():
        sheet_stem, extra_meta = build_carry_sheet_and_gifs(
            character_key, type_name, extra_spec, pack, index1, index2,
            team_rgb, out_dir, gifs_enabled, entry_ms, gif_scale, sheet_scale)
        result["extra_sheets"][extra_name] = {
            "sheet": extra_meta["sheet"],
            "sheet_4x": extra_meta["sheet_4x"],
            "layout": extra_meta["layout"],
            "rows": extra_meta["rows"],
            "gifs": extra_meta["gifs"],
            "resources": extra_meta["resources"],
        }
        result["gifs"].update(extra_meta["gifs"])

    return character_key, result


def write_readme(out_dir, team_color_hex, pack_arg, gif_entry_ms, gif_scale,
                 sheet_scale):
    text = f"""# Planches d'animation des personnages DOS

Générées depuis les assets DOS extraits (`{pack_arg}`, lui-même issu de
`SPAE.PA`) par `tools/generate_dos_serf_sheets.py`.

- `sheets/<personnage>.png` : planche native 1x (lignes = actions/directions,
  colonnes = phases).
- `sheets_4x/<personnage>.png` : même planche agrandie nearest {sheet_scale}x.
- `gifs/<personnage>_<action>.gif` : aperçu animé par action (direction
  `down_right` pour les actions directionnelles).
- `sheets/<personnage>_carry.png` et `gifs/<personnage>_carry_<ressource>.gif` :
  portage des 26 ressources pour les transporteurs, le générique, le
  transporteur d'inventaire et le marin.
- `manifest.json` : géométrie des planches, rectangles de cellules, indices
  `serf_torso`/`serf_head`, codes de corps, offsets d'animation et durées.

Couleur d'équipe : `{team_color_hex}` (joueur 0 par défaut).
Durée GIF : {gif_entry_ms} ms par entrée de table d'animation (durées
proportionnelles aux phases ; `--gif-entry-ms 80` correspond à la vitesse
par défaut du moteur à `DEFAULT_GAME_SPEED = 2`), échelle {gif_scale}x.

Régénération :

```bash
python3 tools/generate_dos_serf_sheets.py \\
    --pack {pack_arg} --out {out_dir}
```

Options utiles : `--team-color '#rrggbb'`, `--gif-entry-ms 80`,
`--no-gifs`, `--sheet-scale {sheet_scale}`.
Les sprites sont ceux du pack DOS ; aucune image HD n'est utilisée.
"""
    (out_dir / "README.md").write_text(text, encoding="utf-8")


def parse_color(value):
    value = value.strip()
    if value.startswith("#"):
        value = value[1:]
    if len(value) != 6:
        raise ActionError(f"Couleur invalide: {value!r} (attendu #rrggbb)")
    try:
        return tuple(int(value[i:i + 2], 16) for i in (0, 2, 4))
    except ValueError:
        raise ActionError(f"Couleur invalide: {value!r}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--pack", default="archives/custom_hd8",
                        help="Pack DataSourceCustom extrait des assets DOS")
    parser.add_argument("--out", default="archives/dos_serf_sheets",
                        help="Répertoire de sortie")
    parser.add_argument("--viewport-cc",
                        default=str(REPO_ROOT / "src" / "viewport.cc"),
                        help="Fichier source contenant index1/index2")
    parser.add_argument("--team-color", default="#00e3e3",
                        help="Couleur d'équipe #rrggbb (défaut joueur 0)")
    parser.add_argument("--sheet-scale", type=int, default=4,
                        help="Facteur d'agrandissement des planches 4x")
    parser.add_argument("--gif-scale", type=int, default=4,
                        help="Facteur d'agrandissement des GIF")
    parser.add_argument("--gif-entry-ms", type=int, default=20,
                        help="Durée en ms d'une entrée de table d'animation "
                             "(80 = vitesse par défaut du moteur)")
    parser.add_argument("--no-gifs", action="store_true",
                        help="Ne pas générer les GIF")
    args = parser.parse_args()

    pack_arg = Path(args.pack)
    pack_path = pack_arg if pack_arg.is_absolute() else (REPO_ROOT / pack_arg)
    out_arg = Path(args.out)
    out_dir = out_arg if out_arg.is_absolute() else (REPO_ROOT / out_arg)
    out_dir.mkdir(parents=True, exist_ok=True)
    try:
        team_rgb = parse_color(args.team_color)
        index1, index2 = load_body_tables(Path(args.viewport_cc))
        pack = SpritePack(pack_path)
    except (ActionError, OSError) as exc:
        sys.exit(str(exc))

    gifs_enabled = not args.no_gifs
    if gifs_enabled:
        (out_dir / "gifs").mkdir(parents=True, exist_ok=True)
    (out_dir / "sheets").mkdir(parents=True, exist_ok=True)
    (out_dir / "sheets_4x").mkdir(parents=True, exist_ok=True)

    specs = character_specs()
    manifest = {
        "generator": "tools/generate_dos_serf_sheets.py",
        "source_pack": str(args.pack),
        "source_scale": pack.scale,
        "team_color": args.team_color,
        "sheet_scale": args.sheet_scale,
        "gif_entry_ms": args.gif_entry_ms,
        "gif_scale": args.gif_scale,
        "characters": {},
    }
    for key, spec in specs.items():
        try:
            char_key, meta = render_character(
                spec, pack, index1, index2, team_rgb, out_dir, gifs_enabled,
                args.gif_entry_ms, args.gif_scale, args.sheet_scale)
        except ActionError as exc:
            sys.exit(str(exc))
        manifest["characters"][char_key] = meta
        print(f"generated {char_key}: {len(meta['actions'])} actions"
              + (f", {len(meta['extra_sheets'])} extra sheet(s)"
                 if meta['extra_sheets'] else ""))

    (out_dir / "manifest.json").write_text(
        json.dumps(manifest, indent=2, ensure_ascii=False) + "\n",
        encoding="utf-8")
    write_readme(out_dir, args.team_color, str(args.pack),
                 args.gif_entry_ms, args.gif_scale, args.sheet_scale)
    print(f"wrote {out_dir / 'manifest.json'}")


if __name__ == "__main__":
    main()
