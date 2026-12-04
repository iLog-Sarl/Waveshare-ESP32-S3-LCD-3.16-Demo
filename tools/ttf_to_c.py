"""Convertit une police TrueType en tableau C pour TinyTTF (LVGL).

Les polices Montserrat compilées dans LVGL ne couvrent que l'ASCII (plus « ° ») :
ni « Pékin », ni « Téhéran », ni « Mémoire ». Le projet embarque donc la police
TrueType complète et la rend à la volée avec TinyTTF, à n'importe quelle taille.

Usage (depuis la racine du projet) :
    python tools/ttf_to_c.py assets/fonts/Montserrat-Medium.ttf src/fonts/font_montserrat_ttf.c font_montserrat_ttf

Le fichier généré est commité : la compilation n'en dépend pas.
"""

import pathlib
import sys


def main() -> int:
    if len(sys.argv) != 4:
        print(__doc__, file=sys.stderr)
        return 2
    src, dst, symbol = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2]), sys.argv[3]
    data = src.read_bytes()

    lines = [
        f"/* Généré par tools/ttf_to_c.py depuis {src.as_posix()} — ne pas modifier. */",
        "/* Police Montserrat : SIL Open Font License 1.1, voir assets/fonts/OFL.txt */",
        "#include <stddef.h>",
        "#include <stdint.h>",
        "",
        f"const size_t {symbol}_size = {len(data)};",
        f"const uint8_t {symbol}[{len(data)}] __attribute__((aligned(4))) = {{",
    ]
    for i in range(0, len(data), 20):
        chunk = data[i:i + 20]
        lines.append("    " + ",".join(f"0x{b:02X}" for b in chunk) + ",")
    lines.append("};")
    lines.append("")

    dst.parent.mkdir(parents=True, exist_ok=True)
    dst.write_text("\n".join(lines), encoding="utf-8", newline="\n")
    print(f"{dst} : {len(data)} octets")
    return 0


if __name__ == "__main__":
    sys.exit(main())
