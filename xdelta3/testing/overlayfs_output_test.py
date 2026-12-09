"""Check named output on an unindexed Linux overlay mount (Linux CI only)."""

import os
import subprocess
import sys
import tempfile
from pathlib import Path


def check_outputs(encoder, decoder, root):
    lower, upper, work, merged = (root / d for d in ("lower", "upper", "work", "merged"))
    for directory in (lower, upper, work, merged):
        directory.mkdir()
    target = root / "target"
    expected = b"reconstructed bytes\n"
    target.write_bytes(expected)
    subprocess.run([encoder, "-ae", "-S", "none", target, lower / "delta"], check=True)
    os.link(lower / "delta", lower / "alias")
    delta = (lower / "delta").read_bytes()
    for output in ("out-full", "out-stdio"):
        (lower / output).write_bytes(b"old output longer than the reconstruction\n")

    options = f"lowerdir={lower},upperdir={upper},workdir={work},index=off"
    subprocess.run(
        ["sudo", "-n", "mount", "-t", "overlay", "overlay", "-o", options, merged],
        check=True,
    )
    try:
        for cli, output in ((encoder, "out-full"), (decoder, "out-stdio")):
            for name in ("delta", "alias"):
                result = subprocess.run(
                    [cli, "-fd", merged / "delta", merged / name], stderr=subprocess.PIPE
                )
                if (result.returncode != 1
                        or b"refusing to overwrite an input file" not in result.stderr):
                    raise RuntimeError(
                        f"{cli}: expected refusal for {name}: {result.returncode}: {result.stderr!r}"
                    )
                if (merged / name).read_bytes() != delta or (upper / name).exists():
                    raise RuntimeError(f"{cli}: changed or copied up {name}")

            subprocess.run([cli, "-fd", merged / "delta", merged / output], check=True)
            if (merged / output).read_bytes() != expected:
                raise RuntimeError(f"{cli}: failed to replace distinct lower file {output}")

        link = merged / "dangling"
        link.symlink_to("new-output")
        subprocess.run([decoder, "-fd", merged / "delta", link], check=True)
        if not link.is_symlink() or (merged / "new-output").read_bytes() != expected:
            raise RuntimeError("forced output did not create the dangling link's target")
    finally:
        subprocess.run(["sudo", "-n", "umount", merged], check=True)
        # The kernel can leave an empty, root-owned mode-000 directory here.
        private_work = work / "work"
        if private_work.is_dir():
            private_work.rmdir()


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="xd3-overlay-") as tmp:
        check_outputs(sys.argv[1], sys.argv[2], Path(tmp))
