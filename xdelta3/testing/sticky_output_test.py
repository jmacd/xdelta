"""Check named outputs against the Linux runner's sticky-directory policy."""

import errno
import os
import pwd
import subprocess
import sys
import tempfile
from pathlib import Path


def check_outputs(encoder, decoder, root):
    expected = b"decoded data\n"
    original = b"original output\n"
    target, delta = root / "target", root / "delta"
    target.write_bytes(expected)
    subprocess.run([encoder, "-ae", "-S", "none", target, delta], check=True)

    shared = root / "shared"
    shared.mkdir()
    nobody = pwd.getpwnam("nobody").pw_uid
    for fifo in (False, True):
        path = shared / ("fifo" if fifo else "regular")
        link = root / "output-link"
        link.symlink_to(path)
        if fifo:
            os.mkfifo(path)
        else:
            path.write_bytes(original)
        path.chmod(0o666)
        reader = os.open(path, os.O_RDONLY | os.O_NONBLOCK) if fifo else None
        try:
            for owner in (nobody, os.getuid()):
                subprocess.run(["sudo", "-n", "chown", str(owner), path], check=True)
                for mode in (0o1777, 0o1770, 0o777):
                    shared.chmod(mode)
                    try:
                        fd = os.open(link, os.O_WRONLY | os.O_CREAT, 0o666)
                    except PermissionError as err:
                        if err.errno != errno.EACCES:
                            raise
                        allowed = False
                    else:
                        os.close(fd)
                        allowed = True
                    for cli in (encoder, decoder):
                        for flags in (("-d", "-fd") if fifo else ("-fd",)):
                            result = subprocess.run(
                                [cli, flags, delta, link],
                                capture_output=True,
                                timeout=10,
                                env={**os.environ, "LC_ALL": "C"},
                            )
                            if allowed:
                                result.check_returncode()
                            elif result.returncode != 1 or b"Permission denied" not in result.stderr:
                                raise AssertionError((path, mode, owner, flags, result))
                            if fifo:
                                try:
                                    data = os.read(reader, 1024)
                                except BlockingIOError:
                                    data = b""
                                want = expected if allowed else b""
                            else:
                                data = path.read_bytes()
                                want = expected if allowed else original
                            if data != want:
                                raise AssertionError((cli, path, mode, owner, flags, data))
                            if not fifo and allowed:
                                path.write_bytes(original)
        finally:
            if reader is not None:
                os.close(reader)
            link.unlink()
            path.unlink()


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="xd3-sticky-") as tmp:
        check_outputs(sys.argv[1], sys.argv[2], Path(tmp))
