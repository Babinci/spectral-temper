# Depth and overlapping points

This note has been merged into [docs/FILTER-DESIGN.md](docs/FILTER-DESIGN.md) and [docs/GLOSSARY.md](docs/GLOSSARY.md).

- Lower the global **Threshold** or pull a point down to catch more of a frequency.
- Set a point's **Depth** to `0%` to protect an area. A shelf with **Sharp** at `0%` keeps its curve intact and backs off as a whole near a protected area; at `100%` it leaves peaks inside that area alone.
- For parallel compression, set the reduction with **Mix** at `100%`, then blend dry back in and match **Output** to bypass.
