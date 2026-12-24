Code in the test suite uses flow-test.ttf, a synthetic fixture containing a space,
I and Í. Its outlines are rectangles. It is intended only for testing glyph coverage,
positioning and missing-glyph diagnostics.

Permission to use, copy, modify and distribute this test font for any purpose
is granted without restriction.

layers-v2.iflow was saved by the version 2 writer with this command.

    image_flow ops --width 3 --height 2 --op 'add-group name=Old' --op 'add-layer parent=/0 name=Ink' --out layers-v2.iflow

dusk.png is the reviewed 480 × 300 render of samples/dusk.json. The test writes
its candidate under build/output/test-images. Check the image before replacing
the fixture. The comparison allows small rasterizer differences across platforms.
