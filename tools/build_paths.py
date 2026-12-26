"""Where the scripts in tools/ keep what they download, and where checks build outside the repository."""

import os
import shutil
import tempfile
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent


def cache_dir():
    """The folder of downloaded dependencies and tools, as CMakeLists.txt finds it by default."""
    return (REPO_ROOT / (os.environ.get("COGS_CACHE_DIR") or ".cache")).resolve()


def empty_rehearsal_dir(name):
    """Returns the empty folder <name> under the rehearsal root, where a check may build. The root
    is short because Windows limits a path to 260 characters."""
    root = Path(os.environ.get("COGS_REHEARSAL_DIR") or Path(tempfile.gettempdir()) / "cogs")
    folder = root.resolve() / name
    if folder.exists():
        shutil.rmtree(folder)
    folder.mkdir(parents=True)
    return folder
