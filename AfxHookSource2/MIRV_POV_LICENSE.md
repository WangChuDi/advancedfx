# mirv_pov_mod license scope

The `mirv_pov_mod` feature implementation is licensed under the GNU Affero General
Public License version 3 only (`AGPL-3.0-only`). The license text is available
at `../LICENSE-AGPL-3.0.txt`; the provenance copy is preserved at
`../LICENSES/MulNX-AGPL-3.0.txt`. See `../LICENSE` for the repository's mixed
license scope.

This scope includes:

- this fork's `MirvPov*` source files, excluding upstream's separate
  `MirvPov.cpp` and `MirvPov.h`;
- `mirv_pov_mod`-specific code in shared integration files, including command,
  entity, event, frame-stage, Panorama, rendering, and lifecycle integration;
- modifications and generated code needed to build and operate those parts as
  one feature.

Code in this repository that is separate from the `mirv_pov_mod` feature remains
under its existing license, normally the AdvancedFX MIT license or the license
declared by the applicable third-party component.

Because the distributed `AfxHookSource2.dll` combines `mirv_pov_mod` with the rest
of AfxHookSource2 into one binary, that combined binary is conveyed under
`AGPL-3.0-only`. This does not change the original license of separable
AdvancedFX or third-party source material.
