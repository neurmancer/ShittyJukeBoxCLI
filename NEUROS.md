# NeurOS integration

ShittyJukeBoxCLI is packaged as `radioport` for NeurOS, exposing `rp` and
`jukebox-add`. The distribution recipe on the development machine is
`/home/neuro/real_home/NeurOS/NeurOS-Packages/packages/radioport/`; it pins
commit `994936d517c69a2718fab1850d0619ea23242ee9`, which can differ from this
checkout. Compare newer changes before repinning and rebuilding. User state
belongs in `~/.rp`; never include a developer's database or songs in the package.
The local package passed help and first-run checks, but playback, MPRIS and
installed-desktop operation still need validation. See the distribution's
`NOTES.md` for the current plan.
