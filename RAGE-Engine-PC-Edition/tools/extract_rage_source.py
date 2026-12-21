#!/usr/bin/env python3
"""Safely unpack the RAGE PC source archive and stage the Phase 4.2 cloud reference."""
from pathlib import Path, PurePosixPath
import shutil
import zipfile

ROOT = Path(__file__).resolve().parents[1]
ARCHIVE_NAME = "RAGE_Engine_PC_0_16_Graphics_Stability.zip"
ARCHIVE = ROOT / ARCHIVE_NAME
ARCHIVES = ROOT / "archives"
REFERENCE = ROOT / "references" / "phase4.2-clouds"

def safe_target(base: Path, name: str) -> Path:
    p = PurePosixPath(name)
    if p.is_absolute() or ".." in p.parts:
        raise ValueError(f"Unsafe archive path: {name}")
    target = (base / Path(*p.parts)).resolve()
    if base.resolve() not in target.parents and target != base.resolve():
        raise ValueError(f"Archive path escapes destination: {name}")
    return target

def main() -> None:
    if not ARCHIVE.exists():
        archived = ARCHIVES / ARCHIVE_NAME
        if not archived.exists():
            raise FileNotFoundError(f"Expected {ARCHIVE_NAME} in repository root or archives/")
        source_archive = archived
    else:
        source_archive = ARCHIVE
        ARCHIVES.mkdir(parents=True, exist_ok=True)
        archived = ARCHIVES / ARCHIVE_NAME
        if archived.exists():
            ARCHIVE.unlink()
        else:
            shutil.move(str(ARCHIVE), str(archived))
        source_archive = archived

    with zipfile.ZipFile(source_archive) as outer:
        names = outer.namelist()
        root_prefix = "RAGE-Engine-PC-0.16/"
        inner_name = root_prefix + "RAGE-Engine-Graphics-Phase4.2-Immersive-Clouds.zip"
        if inner_name not in names:
            raise FileNotFoundError("Nested Phase 4.2 cloud reference archive was not found.")

        for info in outer.infolist():
            name = info.filename
            if not name.startswith(root_prefix) or name == root_prefix:
                continue
            relative = name[len(root_prefix):]
            if not relative or relative == "RAGE-Engine-Graphics-Phase4.2-Immersive-Clouds.zip":
                continue
            if relative == ".github/workflows/build-pc-windows.yml":
                relative = "docs/ci/build-pc-windows.yml"
            target = safe_target(ROOT, relative)
            if info.is_dir():
                target.mkdir(parents=True, exist_ok=True)
                continue
            target.parent.mkdir(parents=True, exist_ok=True)
            with outer.open(info) as src, target.open("wb") as dst:
                shutil.copyfileobj(src, dst)

        REFERENCE.mkdir(parents=True, exist_ok=True)
        wanted = (
            "GRAPHICS_PHASE4_CLOUDS.md",
            "app/src/main/java/com/example/engine3d/RageShaders.kt",
            "app/src/main/java/com/example/engine3d/RageGlRenderer.kt",
            "app/src/main/java/com/example/engine3d/NubisAtmosphereSystem.kt",
            "app/src/main/assets/cloudNoiseBase.bin",
            "app/src/main/assets/cloudNoiseDetail.bin",
            "app/src/main/assets/cloudBlueNoise64.bin",
        )
        with zipfile.ZipFile(__import__("io").BytesIO(outer.read(inner_name))) as inner:
            for suffix in wanted:
                match = "rage_phase3/" + suffix
                if match not in inner.namelist():
                    raise FileNotFoundError(f"Missing cloud reference file: {match}")
                relative = suffix
                target = safe_target(REFERENCE, relative)
                target.parent.mkdir(parents=True, exist_ok=True)
                with inner.open(match) as src, target.open("wb") as dst:
                    shutil.copyfileobj(src, dst)

    # The imported workflow must target this repository's main branch.
    build_workflow = ROOT / "docs" / "ci" / "build-pc-windows.yml"
    if build_workflow.exists():
        content = build_workflow.read_text(encoding="utf-8")
        content = content.replace("branches: [pc-edition]", "branches: [main]")
        content = content.replace("Run scene hierarchy/component tests", "Run all automated engine tests")
        build_workflow.write_text(content, encoding="utf-8")

    print("RAGE PC 0.16 source extracted.")
    print("Phase 4.2 cloud reference staged under references/phase4.2-clouds/.")
    print("Original source archive preserved under archives/.")

if __name__ == "__main__":
    main()

# Extraction is intentionally deterministic and safe to rerun.
