"""The player's Halo 3 for Xbox 360: a disc image (Redump XGD2, an XGD3 or a plain XISO) or a folder of its files.

Files are named by their disc path with '/' and found without regard to case (maps/shared.map)."""

import os
import shutil

import iso_get   # port/xbox/tools (the converter puts that folder on sys.path)


class SourceError(Exception):
    pass


class _Slice:
    """A file object over size bytes of the image from offset."""

    def __init__(self, path, offset, size):
        self.f = open(path, "rb")
        self.f.seek(offset)
        self.left = size

    def read(self, n=-1):
        if n < 0 or n > self.left:
            n = self.left
        data = self.f.read(n)
        self.left -= len(data)
        return data

    def close(self):
        self.f.close()

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()


class Disc:
    def __init__(self, path):
        self.path = os.path.abspath(path)
        self.index = {}   # lower-case disc path -> (disc path, offset or local path, size)
        if os.path.isdir(self.path):
            self.kind = "folder"
            for base, dirs, names in os.walk(self.path):
                for name in names:
                    local = os.path.join(base, name)
                    rel = os.path.relpath(local, self.path).replace(os.sep, "/")
                    self.index[rel.lower()] = (rel, local, os.path.getsize(local))
        elif os.path.isfile(self.path):
            self.kind = "image"
            try:
                with open(self.path, "rb") as f:
                    _, files = iso_get.entries(f)
            except SystemExit as e:
                raise SourceError(f"{os.path.basename(self.path)} is not an Xbox or Xbox 360 disc image ({e})")
            except (OSError, ValueError) as e:
                raise SourceError(f"{os.path.basename(self.path)} could not be read: {e}")
            for disc_path, offset, size in files:
                self.index[disc_path.lower()] = (disc_path, offset, size)
        else:
            raise SourceError(f"{path} is not there")
        if "default.xex" not in self.index or "maps/shared.map" not in self.index:
            raise SourceError("this is not Halo 3 for Xbox 360: no default.xex or maps/shared.map on it")

    def has(self, disc_path):
        return disc_path.replace("\\", "/").lower() in self.index

    def size(self, disc_path):
        return self.index[disc_path.replace("\\", "/").lower()][2]

    def name(self, disc_path):
        """The disc path as the disc spells it."""
        return self.index[disc_path.replace("\\", "/").lower()][0]

    def open(self, disc_path):
        entry = self.index.get(disc_path.replace("\\", "/").lower())
        if entry is None:
            raise SourceError(f"{disc_path} is not on the Halo 3 disc")
        _, where, size = entry
        if self.kind == "folder":
            return open(where, "rb")
        return _Slice(self.path, where, size)

    def read(self, disc_path):
        with self.open(disc_path) as f:
            return f.read()

    def extract(self, disc_path, dest, cancelled=None):
        """Copies a file out to dest (written as dest.part first)."""
        os.makedirs(os.path.dirname(os.path.abspath(dest)), exist_ok=True)
        part = dest + ".part"
        with self.open(disc_path) as src, open(part, "wb") as out:
            while True:
                if cancelled and cancelled():
                    raise SourceError("cancelled")
                chunk = src.read(8 << 20)
                if not chunk:
                    break
                out.write(chunk)
        if os.path.getsize(part) != self.size(disc_path):
            os.remove(part)
            raise SourceError(f"{disc_path}: the disc image ends early")
        os.replace(part, dest)

    def matching(self, pattern):
        """Disc paths matching a pattern such as maps/images/*.blf (case-insensitive)."""
        import fnmatch
        pattern = pattern.replace("\\", "/").lower()
        return sorted(entry[0] for key, entry in self.index.items() if fnmatch.fnmatchcase(key, pattern))


def copy_file(src, dest):
    os.makedirs(os.path.dirname(os.path.abspath(dest)), exist_ok=True)
    shutil.copyfile(src, dest)
