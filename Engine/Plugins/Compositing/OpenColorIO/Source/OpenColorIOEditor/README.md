---
name: 'OpenColorIOEditor'
purpose: 'Provides editor tooling for OpenColorIO assets, viewport transforms, and OCIO shader compilation'
status: 'production'
---

## Usage Notes

- `UOpenColorIOEditorBlueprintLibrary` is the supported editor-scripting surface for applying transforms to editor data and controlling the active editor viewport.

## Dependencies

- This module extends the runtime `OpenColorIO` module. Code required for runtime rendering, serialization, or cooked OCIO data must not depend on this editor module.

## Adding new code

- Is the code purely editor-facing UI, asset workflow, customization, or viewport tooling? Add it to this module.
- Is it required for runtime rendering, serialization, or cooked OCIO data? Add it to `OpenColorIO`.
- Does an editor workflow need a supported scripting entry point? Extend `UOpenColorIOEditorBlueprintLibrary`; keep implementation-only helpers private.
- Does it process editor-time shader compilation? Keep the editor tick and result-dispatch work here, while shared shader and resource types remain in `OpenColorIO`.

## See also

- `../OpenColorIO/README.md` — runtime assets, CPU transforms, GPU rendering, and viewport display extensions
