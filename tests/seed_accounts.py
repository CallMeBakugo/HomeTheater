import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "src"))
from audiobooks import Library as Books
from podcasts import Library as Podcasts

root = Path(sys.argv[1])
Books(root / "audiobooks").set(scope="fixture", base="http://127.0.0.1:1/books", user="reader")
pods = Podcasts(root / "podcasts")
with pods.db:
    pods.setting_write("offline", "1")
    pods.setting_write("base", "https://sync.example.invalid/cloud")
    pods.setting_write("user", "listener")
