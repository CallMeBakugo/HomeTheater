import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "src"))
from podcasts import Library
import wave

lib = Library(Path(sys.argv[1]) / "podcasts")
url = "https://fixture.invalid/feed"
lib.follow(url)
lib.setting_write("offline", "1")
lib.db.execute(
    "INSERT INTO episodes(id,feed,url,title,total,date,inbox,notes) VALUES('sample',?,'https://fixture.invalid/sample','Example episode',60,0,1,'Local notes')",
    (url,),
)
lib.enqueue("sample")
lib.db.execute(
    "INSERT INTO episodes(id,feed,url,title,total,date,inbox) VALUES('second',?,'https://fixture.invalid/second','Second episode',90,-1,1)",
    (url,),
)
lib.db.commit()
with wave.open(str(lib.file("sample")), "wb") as f:
    f.setparams((1, 2, 8000, 0, "NONE", ""))
    f.writeframes(bytes(60 * 8000 * 2))
