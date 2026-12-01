# Panel templates

`node tools/new_module.mjs <Slug> --hp=N` starts the new module's panel (`res/<Slug>.svg`) from
`<N>hp.svg` in this folder, e.g. `10hp.svg` for `--hp=10`. With no template for that width it writes a
plain panel in the house colours instead, and says so.

Each template must be exactly N x 5.08 mm wide and 128.5 mm high (`width="50.8mm" height="128.5mm"
viewBox="0 0 50.8 128.5"` for 10 HP); new_module refuses one that isn't. The viewBox in mm
means 1 unit in the drawing is 1 mm, so the coordinates an SVG editor shows are the ones rack-skin-editor uses; keep it
that way (check_panel warns otherwise). Keep text out of it (the title and labels
come from the skin), and run `node tools/check_panel.mjs tools/templates/*.svg` after editing
(add `--fix` if you saved from SVG-Edit, which drops the mm units).
