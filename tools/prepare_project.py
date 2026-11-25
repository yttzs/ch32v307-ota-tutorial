"""Assemble a local MRS project from one tutorial overlay and the WCH EVT."""
import argparse
from pathlib import Path
import re
import shutil

ROOT = Path(__file__).resolve().parents[1]
STAGES = {"button": "01-button", "serial": "02-serial", "wifi": "03-wifi"}
APP_FOLDERS = ("Core", "Debug", "Peripheral", "Startup", "drivers", "rtthread")
APP_SETTINGS = ("ch32v30x_conf.h", "ch32v30x_it.c", "ch32v30x_it.h",
                "system_ch32v30x.c", "system_ch32v30x.h")


def assemble(stage, exam):
    template = exam / "RT-Thread" / "rt-thread"
    sdk = exam / "SRC"
    boot_system = exam / "IAP" / "USB_UART" / "CHV30x_APP" / "User"
    dest = ROOT / "work" / STAGES[stage]
    if dest.exists():
        raise ValueError(f"{dest} already exists. Keep it as a local project or rename it before regenerating.")
    for path in [*APP_SETTINGS, "main.c"]:
        if not (template / "User" / path).is_file():
            raise ValueError(f"RT-Thread example is missing User/{path}. Check --evt points to EVT/EXAM.")
    if not (sdk / "Startup" / "startup_ch32v30x_D8C.S").is_file():
        raise ValueError("CH32V307 D8C startup missing in EVT/EXAM/SRC/Startup")
    drivers = ["ch32v30x_" + name + ".c" for name in ("flash", "gpio", "misc", "rcc")]
    if stage != "button":
        drivers.append("ch32v30x_usart.c")
    if stage == "wifi":
        drivers.append("ch32v30x_dma.c")
    required = [*(template / name for name in ("Core", "drivers", "rtthread", "Startup")),
                *(sdk / name for name in ("Core", "Debug", "Peripheral", "Peripheral/inc")),
                *(sdk / "Peripheral/src" / name for name in drivers),
                *(boot_system / name for name in ("system_ch32v30x.c", "system_ch32v30x.h"))]
    for path in required:
        if not path.exists():
            raise ValueError(f"Required EVT file or directory missing: {path}")

    # Never bring build products, user configuration, or existing project metadata
    # from the SDK into the repository. This output directory is Git-ignored.
    source_only = shutil.ignore_patterns("obj", "dist", ".git", ".mrs", "*.bin", "*.hex", "*.elf", "*.exe")
    shutil.copytree(ROOT / "projects" / STAGES[stage], dest)
    for name in APP_FOLDERS:
        source = template / name if (template / name).is_dir() else sdk / name
        shutil.copytree(source, dest / name, ignore=source_only)
    for name in APP_SETTINGS:
        shutil.copyfile(template / "User" / name, dest / "User" / name)

    boot = dest / "Bootloader"
    shutil.copytree(sdk / "Core", boot / "Core", ignore=source_only)
    shutil.copytree(sdk / "Peripheral/inc", boot / "Peripheral/inc", ignore=source_only)
    (boot / "Peripheral/src").mkdir()
    for name in drivers:
        shutil.copyfile(sdk / "Peripheral/src" / name, boot / "Peripheral/src" / name)
    (boot / "Startup").mkdir()
    shutil.copyfile(sdk / "Startup/startup_ch32v30x_D8C.S", boot / "Startup/startup_ch32v30x_D8C.S")
    shutil.copyfile(boot_system / "system_ch32v30x.h", boot / "User/system_ch32v30x.h")
    clock = (boot_system / "system_ch32v30x.c").read_text(encoding="utf-8-sig")
    clock = re.sub(r"^([ \t]*#define[ \t]+SYSCLK_FREQ_.*)$", r"// \1", clock, flags=re.MULTILINE)
    (boot / "User/system_ch32v30x.c").write_text(clock, encoding="utf-8")
    if stage == "wifi":
        shutil.copyfile(dest / "wifi_config.example.json", dest / "wifi_config.local.json")
    return dest


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("stage", choices=STAGES)
    parser.add_argument("--evt", required=True, type=Path, help="Path of WCH CH32V307EVT/EVT/EXAM")
    args = parser.parse_args()
    try:
        print(assemble(args.stage, args.evt.resolve()))
    except (ValueError, OSError) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    main()
