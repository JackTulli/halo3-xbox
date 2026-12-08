#!/usr/bin/env python3
"""Where the Xbox 360 keeps a texture's blocks: the layout h3x_resources.py reads retail textures
by and writes reduced ones in.

Transcribed from the port's own description of it (port/data/texture_convert.cpp:
xenos_texture_get_layout, xenos_tiled_offset_2d, the packed mip tail, which follow xenia), and
checked here against the sizes every retail texture resource states (h3x_textures.py --check).

A texture is blocks (a texel, or 4x4 texels of a DXT-like format) of 1 to 16 bytes.

  - Level 0 ("base") lies under the base address, levels 1.. ("mips") under the mip address.
    In a Halo 3 bitmap resource that is: the secondary part and the primary part when the
    texture is split (s_render_texture_format::packed), else the primary part alone, the mips
    following the base at its size rounded to 4 KB.
  - Every level is stored as a surface whose width and height in blocks are rounded up to 32
    (a "tile"), its bytes rounded up to 4 KB; mips use the power of two at or above the base's
    size, shifted. So a 64x64 DXT5 level (16x16 blocks, 4 KB of blocks) takes a 16 KB slot.
  - A tiled format (D3DFORMAT bit 8; all the maps' block formats) orders the blocks of a
    surface by xenos_tiled_offset_2d: a 16x16-block level's blocks are spread over 14 KB of
    its slot.
  - With more than one level, the levels whose shorter side is 16 texels or less share ONE
    surface, the packed mip tail, each at a fixed place in it. Where a level sits in the tail
    depends only on its own size, so a texture and the same texture without its top levels
    have the same tail, byte for byte. When level 0 itself is that small the whole texture is
    one tail at the base address.
  - Arrays and cubes: the layers of a level follow each other at the level's slot size; the
    mips of an array of more than one layer are spaced as if it had a multiple of four.
"""

import functools

# GPUTEXTUREFORMAT (the low six bits of an Xbox 360 D3DFORMAT) -> (texels a block side, bytes a block)
BLOCKS = {
    2: (1, 1),
    3: (1, 2), 4: (1, 2), 10: (1, 2), 15: (1, 2), 24: (1, 2), 30: (1, 2), 27: (1, 2),
    6: (1, 4), 7: (1, 4), 25: (1, 4), 31: (1, 4), 28: (1, 4), 36: (1, 4), 50: (1, 4), 54: (1, 4), 63: (1, 4),
    26: (1, 8), 29: (1, 8), 32: (1, 8), 37: (1, 8),
    38: (1, 16),
    18: (4, 8), 51: (4, 8), 58: (4, 8), 59: (4, 8), 60: (4, 8), 61: (4, 8),
    19: (4, 16), 20: (4, 16), 49: (4, 16), 52: (4, 16), 53: (4, 16),
}
FORMAT_NAMES = {
    2: "8", 3: "1555", 4: "565", 6: "8888", 7: "2101010", 10: "88", 15: "4444", 18: "dxt1", 19: "dxt3", 20: "dxt5",
    24: "16", 25: "1616", 26: "16161616", 30: "16f", 31: "1616f", 32: "16161616f", 36: "32f", 37: "3232f", 38: "32323232f",
    49: "dxn", 50: "8888 as 16", 51: "dxt1 as 16", 52: "dxt3 as 16", 53: "dxt5 as 16", 58: "dxt3a", 59: "dxt5a", 60: "ctx1",
    61: "dxt3a 1111",
}
DIMENSION_2D, DIMENSION_3D, DIMENSION_CUBE, DIMENSION_ARRAY = 0, 1, 2, 3
TILE = 32


def texture_format(d3d_format):
    return d3d_format & 0x3F


def endian(d3d_format):
    """0 none, 1 bytes swapped in 16 bits, 2 in 32 bits, 3 16-bit halves swapped in 32 bits."""
    return (d3d_format >> 6) & 3


def tiled(d3d_format):
    return bool((d3d_format >> 8) & 1)


def align_up(value, alignment):
    return (value + alignment - 1) // alignment * alignment


def log2_ceil(value):
    r = 0
    while (1 << r) < value:
        r += 1
    return r


def next_pow2(value):
    return 1 << log2_ceil(value)


def level_side(side, level):
    return max(side >> level, 1)


@functools.lru_cache(maxsize=None)
def tiled_offset_2d(x, y, pitch_blocks, bytes_log2):
    """Byte offset of block (x, y) of a tiled surface pitch_blocks wide (a multiple of 32)."""
    outer = ((y >> 5) * (pitch_blocks >> 5) + (x >> 5)) << 6
    inner = (((y >> 1) & 7) << 3) | (x & 7)
    b = (outer | inner) << bytes_log2
    bank = (y >> 4) & 1
    pipe = ((x >> 3) & 3) ^ (((y >> 3) & 1) << 1)
    return ((y & 1) << 4) | (pipe << 6) | (bank << 11) | (b & 0xF) | (((b >> 4) & 1) << 5) | (((b >> 5) & 7) << 8) | ((b >> 8) << 12)


def packed_level(width, height):
    """The first level of the packed mip tail."""
    size = log2_ceil(min(width, height))
    return size - 4 if size > 4 else 0


def packed_offset(width, height, depth, block, level):
    """Where `level` sits in the tail, in blocks (x, y, z); None when it is not in the tail."""
    log2_width, log2_height = log2_ceil(width), log2_ceil(height)
    size = min(log2_width, log2_height)
    if size > 4 + level:
        return None
    base = size - 4 if size > 4 else 0
    packed = level - base
    x = y = z = 0
    if packed < 3:
        if log2_width > log2_height:
            y = 16 >> packed
        else:
            x = 16 >> packed
    else:
        if log2_width > log2_height:
            offset = (1 << (log2_width - base)) >> (packed - 2)
            x = offset
        else:
            offset = (1 << (log2_height - base)) >> (packed - 2)
            y = offset
        if offset < 4:
            log2_depth = log2_ceil(depth)
            z = (log2_depth - level) * 4 if log2_depth > 1 + level else 4
    return x // block, y // block, z


class Level:
    __slots__ = ("from_mip", "offset", "pitch_blocks", "row_pitch", "height_blocks", "slice_stride", "x", "y", "z", "packed",
                 "width", "height", "blocks_x", "blocks_y")


class Layout:
    """The layout of one texture: d3d_format, dimension (0 2D, 2 cube, 3 array), width, height, depth (layers of an
    array), levels. packed_mips is the header's PackedMips: on whenever there is more than one level."""

    def __init__(self, d3d_format, dimension, width, height, depth, levels, packed_mips=None):
        fmt = texture_format(d3d_format)
        if fmt not in BLOCKS:
            raise ValueError(f"texture format {fmt} has no known block size")
        if dimension == DIMENSION_3D:
            raise ValueError("volume textures are not laid out here")
        if not (width > 0 and height > 0 and 0 < levels <= 16):
            raise ValueError(f"a texture of {width}x{height} with {levels} levels")
        self.d3d_format, self.dimension, self.width, self.height, self.depth = d3d_format, dimension, width, height, depth
        self.level_count = levels
        self.block, self.bytes = BLOCKS[fmt]
        self.bytes_log2 = self.bytes.bit_length() - 1
        self.tiled = tiled(d3d_format)
        self.layers = 6 if dimension == DIMENSION_CUBE else (max(depth, 1) if dimension == DIMENSION_ARRAY else 1)
        if packed_mips is None:
            packed_mips = levels > 1
        self.packed_level = packed_level(width, height) if packed_mips else None
        mip_layers = align_up(self.layers, 4) if dimension == DIMENSION_ARRAY and self.layers > 1 else self.layers
        self.levels = []
        mip_offset = 0
        for level in range(levels):
            l = Level()
            base = level == 0
            storage = level if self.packed_level is None else min(level, self.packed_level)
            if base:
                pitch_texels, rows_texels = width, height
            else:
                pitch_texels = max(next_pow2(width) >> storage, 1)
                rows_texels = max(next_pow2(height) >> storage, 1)
            alignment = TILE if self.tiled else max(256 // self.bytes, TILE)
            l.pitch_blocks = align_up(align_up(pitch_texels, self.block) // self.block, alignment)
            l.height_blocks = align_up(align_up(rows_texels, self.block) // self.block, TILE)
            l.row_pitch = l.pitch_blocks * self.bytes
            l.slice_stride = align_up(l.row_pitch * l.height_blocks, 4096)
            l.from_mip = not base
            l.x = l.y = l.z = 0
            l.packed = self.packed_level is not None and level >= self.packed_level
            if l.packed:
                l.x, l.y, l.z = packed_offset(width, height, 1, self.block, level)
            if base:
                l.offset = 0
                self.base_size = l.slice_stride * self.layers
            else:
                tail_first = self.packed_level if self.packed_level else 1
                if self.packed_level is None or level <= tail_first:
                    l.offset = mip_offset
                    mip_offset += l.slice_stride * mip_layers
                else:
                    l.offset = self.levels[tail_first].offset
            l.width, l.height = level_side(width, level), level_side(height, level)
            l.blocks_x = align_up(l.width, self.block) // self.block
            l.blocks_y = align_up(l.height, self.block) // self.block
            self.levels.append(l)
        self.mip_size = mip_offset
        # the mips follow the base in one allocation; a texture whose base is already the tail keeps them in it
        self.contiguous_mip_offset = 0 if self.packed_level == 0 else self.base_size

    def block_offset(self, level, layer, x, y):
        """Byte offset of block (x, y) of a level's layer from the level's address (base or mip)."""
        l = self.levels[level]
        x += l.x
        y += l.y
        if self.tiled:
            o = tiled_offset_2d(x, y, l.pitch_blocks, self.bytes_log2)
        else:
            o = y * l.row_pitch + (x << self.bytes_log2)
        return l.offset + layer * l.slice_stride + o

    def level_extent(self, level):
        """One past the last byte of the level's last layer, from the level's address."""
        l = self.levels[level]
        last = self.layers - 1
        if not self.tiled:
            return self.block_offset(level, last, l.blocks_x - 1, l.blocks_y - 1) + self.bytes
        # tiled: an offset's 4 KB page grows with the index of the block's 32x32 tile (up to four tiles share a
        # page, for one-byte blocks), so the largest offset is in one of the last four tiles the level reaches
        x0, y0 = l.x, l.y
        x1, y1 = l.x + l.blocks_x - 1, l.y + l.blocks_y - 1
        tiles_a_row = l.pitch_blocks >> 5
        last_tile = (y1 >> 5) * tiles_a_row + (x1 >> 5)
        best = 0
        for tile in range(max(0, last_tile - 3), last_tile + 1):
            ty, tx = divmod(tile, tiles_a_row)
            if not (x0 >> 5 <= tx <= x1 >> 5 and y0 >> 5 <= ty <= y1 >> 5):
                continue
            for y in range(max(y0, ty << 5), min(y1, (ty << 5) | 31) + 1):
                for x in range(max(x0, tx << 5), min(x1, (tx << 5) | 31) + 1):
                    o = tiled_offset_2d(x, y, l.pitch_blocks, self.bytes_log2)
                    if o > best:
                        best = o
        return l.offset + last * l.slice_stride + best + self.bytes

    def extents(self):
        """(bytes read under the base address, bytes read under the mip address): what Halo 3 stores."""
        base = self.level_extent(0)
        mip = max((self.level_extent(level) for level in range(1, self.level_count)), default=0)
        return base, mip

    def part_sizes(self, split):
        """(primary, secondary) bytes of a Halo 3 bitmap resource holding this texture."""
        base, mip = self.extents()
        if split:
            return mip, base
        if self.level_count == 1:
            return base, 0
        return max(base, self.contiguous_mip_offset + mip), 0

    def level_source(self, level, split):
        """Which part a level is in (0 primary, 1 secondary) and the offset its address has there."""
        if split:
            return (1, 0) if level == 0 else (0, 0)
        return (0, 0) if level == 0 else (0, self.contiguous_mip_offset)


class Pair:
    """Two textures in one allocation (an interleaved pair): where the XDK's XGSetTextureHeaderPair puts them.
    Transcribed from port/data/texture_convert.cpp (set_base_texture_header_pair and
    halo3_bitmap_interleaved_sources, which the port checked against every retail pair).

    textures: two tuples (d3d_format, dimension, width, height, depth, levels, split). Gives, for each, its Layout
    and where its level 0 and its mips are: (part, address) with part 0 the primary, 1 the secondary."""

    def __init__(self, textures):
        t = textures
        if t[0][1] != t[1][1] or t[0][1] == DIMENSION_3D:
            raise ValueError("a pair of textures of different kinds")
        lw = [log2_ceil(x[2]) for x in t]
        max_levels = [max(x[2], x[3], 1).bit_length() for x in t]
        levels = [x[5] for x in t]
        depth = [6 if x[1] == DIMENSION_CUBE else (max(x[4], 1) if x[1] == DIMENSION_ARRAY else 1) for x in t]
        tile = BLOCKS[texture_format(t[0][0])][1] << 10
        half = tile >> 1
        b = 0 if (lw[0] > lw[1] or (lw[0] == lw[1] and depth[0] >= depth[1])) else 1
        s = 1 - b
        diff = lw[b] - lw[s]
        build = list(levels)
        build[b] = max(levels[b] - diff if levels[b] > diff else 0, levels[s]) + diff
        base, mip, layouts = [0, 0], [0, 0], [None, None]

        def sizes(x, width, height, count):
            layout = Layout(x[0], x[1], width, height, x[4], count)
            if layout.packed_level == 0 and count > 1:
                return 0, layout.mip_size, layout
            return layout.base_size, (layout.mip_size if count > 1 else 0), layout

        for i in range(2):
            if build[i] > max_levels[i]:
                _, mip[i], _ = sizes(t[i], 1 << lw[i], 1 << log2_ceil(t[i][3]), build[i])
                build[i] = max_levels[i]
                base[i], _, layouts[i] = sizes(t[i], t[i][2], t[i][3], build[i])
            else:
                base[i], mip[i], layouts[i] = sizes(t[i], t[i][2], t[i][3], build[i])
        # initialize_xenon_texture_interleaved_header_internal: the mips have their own allocation when "tiled"
        separate = (t[0][2] > 64 or t[1][2] > 64) and bool(t[0][6] or t[1][6])
        mip_offset = None if not separate else 0
        small_narrow, big_narrow = (1 << lw[s]) <= 16, (1 << lw[b]) <= 16
        base_size = base[b]
        if lw[b] >= 7:
            off = layouts[b].levels[lw[b] - 6].offset
            if lw[s] == 7:
                base_size = align_up(base[b], 4096) + base[s]
                if mip_offset is None:
                    mip_offset = base_size
                big_mip = mip_offset if levels[b] > 1 else None
                small_base = align_up(base[b], 4096)
                small_mip = mip_offset + off + half if levels[s] > 1 else None
            else:
                if mip_offset is None:
                    mip_offset = base[b]
                big_mip = mip_offset if levels[b] > 1 else None
                small_base = mip_offset + off + half
                small_mip = small_base + tile * depth[b] if (not small_narrow and levels[s] != 1) else None
        else:
            k = min(diff, lw[b] - 4 if lw[b] >= 4 else 0)
            if mip_offset is None:
                mip_offset = base[b]
            big_mip = mip_offset if (not big_narrow and levels[b] != 1) else None
            small_base = half if k == 0 else mip_offset + (k - 1) * tile * depth[b] + half
            small_mip = mip_offset + k * tile * depth[b] + half if (not small_narrow and levels[s] != 1) else None
        self.separate = separate
        self.base_size = base_size
        self.mip_size = mip[b] if max(levels) > 1 else 0
        self.layouts = [None, None]
        self.base = [None, None]     # (part, address) of level 0
        self.mip = [None, None]      # (part, address) of the mips' address
        places = {b: (0, big_mip), s: (small_base, small_mip)}
        for i in range(2):
            address, mips = places[i]
            # tag_d3d_texture_interleaved_fixup: a split texture's level 0 is in the secondary part, everything else
            # in the primary part
            self.base[i] = (1 if t[i][6] else 0, address)
            self.mip[i] = (0, mips) if mips is not None else self.base[i]
            self.layouts[i] = Layout(t[i][0], t[i][1], t[i][2], t[i][3], t[i][4], levels[i], packed_mips=build[i] > 1)

    def level_source(self, index, level):
        return self.base[index] if level == 0 else self.mip[index]

    def part_sizes(self):
        """(primary, secondary) bytes the pair's resource holds: what XGSetTextureHeaderPair reports, whole tiles
        (a lone texture's resource holds only up to its last block)."""
        if self.separate:
            return self.mip_size, self.base_size
        return self.base_size + self.mip_size, 0

    def extents(self):
        """(primary, secondary) bytes that hold blocks."""
        sizes = [0, 0]
        for i in range(2):
            layout = self.layouts[i]
            for level in range(layout.level_count):
                part, address = self.level_source(i, level)
                sizes[part] = max(sizes[part], address + layout.level_extent(level))
        return sizes[0], sizes[1]
