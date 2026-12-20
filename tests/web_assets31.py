"""PlatformIO must invalidate its IDF configuration after an embedded file changes."""
import hashlib
import os
import runpy
import tempfile
from pathlib import Path


def check():
    with tempfile.TemporaryDirectory() as temp:
        root=Path(temp)
        build=root/'build'
        config=build/'config'
        values={'$BUILD_DIR':build, '$PROJECT_DIR':root}
        class Env:
            def subst(self, key):
                return str(values[key])
        def refresh():
            runpy.run_path("tools/distribution/web_assets.py",
                           init_globals={"env":Env(),"Import":lambda _:None})
        refresh()
        config.mkdir(parents=True)
        cache=build/'CMakeCache.txt'
        cache.touch()
        manifest=build/'esp-idf/http_server/router-assets.sha256'
        manifest.parent.mkdir(parents=True)
        def changed():
            os.utime(config,(1,1))
            refresh()
            return config.stat().st_mtime>1
        assert changed()
        src=root/'web/features/health.js'
        src.parent.mkdir(parents=True)
        src.write_bytes(b"first")
        manifest.write_text(hashlib.sha256(b'first').hexdigest()+"  web/features/health.js\n")
        assert not changed()
        src.write_bytes(b"other")
        os.utime(src,(1,1))
        assert changed()
        src.unlink()
        assert changed()
        assert cache.read_bytes()==b""
    print("Incremental PlatformIO asset change detection passed")


if __name__=="__main__":
    check()
