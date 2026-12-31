# Licensing TinyMFP

TinyMFP source code and documentation are licensed under the
[GNU General Public License, version 3 only](LICENSE), unless otherwise
stated. Files with their own license notices retain those terms.

| Files | License |
| --- | --- |
| `main/band.c`, `main/qpdl.c` | [GPL-2.0-or-later](main/jbig/COPYING) |
| [JBIG-KIT](main/jbig/README.md) in `main/jbig/` | [GPL-2.0-or-later](main/jbig/COPYING) |
| `main/panel_commands.inc` | [Apache-2.0](main/LICENSE-ST7701.txt) |

## License compatibility

The printing pipeline includes the JBIG-KIT arithmetic coder directly.
TinyMFP uses the GPLv3 option for GPL-2.0-or-later code in the combined
firmware. Apache-2.0 is [compatible with GPLv3](https://www.apache.org/licenses/GPL-compatibility.html).
