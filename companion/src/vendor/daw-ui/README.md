Vendored daw-ui Timeline parts

Source: https://github.com/addstack/daw-ui commit 326eba9bac334832b976bbd8066b590ff5f17f5b
Licence: MIT, see LICENSE in this folder. Copyright (c) 2026 daw-ui contributors.

Only Timeline Root, Ruler, Grid, Playhead and musicalGrid parts are vendored.
Local edits: import specifiers adjusted for Vite bundler resolution,
useIsomorphicLayoutEffect defined locally instead of importing value-control,
timeline-grid imports core/grid directly instead of core/index.
