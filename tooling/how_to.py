"""One short, optional guide shared by the builder and offline module readers."""
from .formats import require


def read_how_to(root):
    """Read only a regular file in the module folder. Treat source line wraps as spaces."""
    path = root / 'HOWTO.txt'
    require(not path.is_symlink(), f'{path}: guide cannot be a symbolic link')
    if not path.exists():
        return ''
    require(path.is_file() and path.stat().st_size <= 512, f'{path}: expected a file of at most 512 bytes')
    raw = path.read_bytes()
    require(all(32 <= c <= 126 or c in (10, 13) for c in raw), f'{path}: use printable ASCII and line breaks')
    text = ' '.join(raw.decode('ascii').split())
    require(0 < len(text) <= 240, f'{path}: expected 1 to 240 characters after wrapping')
    return text
