# perfboard_2board generator

Rebuilds `../perfboard_2board.html` from the board data in `gen.py`.

```
python3 perfboard_2board_generator/page.py perfboard_2board.html
```

`gen.py` holds both boards (parts, pins, bare trails, insulated wires) and refuses to
write the page if the combined wiring no longer matches the expected netlist.
`base.css` is the shared page style (copied from `perfboard.html`).
