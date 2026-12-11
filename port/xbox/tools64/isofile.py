"""A map read in place from inside a disc image, without copying it out.

A path of the form  <image.iso>::<path on the disc>  (for example
"/mnt/c/.../Halo 3.iso::maps/chill.map") opens a read-only view of that file inside the image;
any other path opens the file itself. The view has seek, tell, read and close, which is all the
converter and its checkers do with a map file."""

import os

import iso_get

SEPARATOR = "::"
_entries = {}


def is_view(path):
    return SEPARATOR in path


class View:
    def __init__(self, image, start, length, name):
        self.f = open(image, "rb")
        self.start, self.length, self.position, self.name = start, length, 0, name

    def seek(self, offset, whence=0):
        if whence == 0:
            self.position = offset
        elif whence == 1:
            self.position += offset
        else:
            self.position = self.length + offset
        self.position = max(0, self.position)
        return self.position

    def tell(self):
        return self.position

    def read(self, n=-1):
        left = self.length - self.position
        if left <= 0:
            return b""
        if n is None or n < 0 or n > left:
            n = left
        self.f.seek(self.start + self.position)
        data = self.f.read(n)
        self.position += len(data)
        return data

    def close(self):
        self.f.close()

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()


def locate(path):
    image, inner = path.split(SEPARATOR, 1)
    if image not in _entries:
        with open(image, "rb") as f:
            _, files = iso_get.entries(f)
        _entries[image] = {p.lower(): (pos, length) for p, pos, length in files}
    hit = _entries[image].get(inner.replace("\\", "/").lower())
    if hit is None:
        raise FileNotFoundError(f"{inner} is not on the disc image {image}")
    return image, inner, hit[0], hit[1]


def open_path(path):
    """(file object, size) for a plain path or an image view."""
    if is_view(path):
        image, inner, start, length = locate(path)
        return View(image, start, length, path), length
    return open(path, "rb"), os.path.getsize(path)


def basename(path):
    return os.path.basename(path.split(SEPARATOR, 1)[1] if is_view(path) else path)
