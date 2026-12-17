# Preloaded mods

For players, use the launcher’s **Mods** tab to configure the [bundled features](../../README.md#configuring-mods). When updating, extract the new package into a fresh folder to avoid mixing old manifests with the new runtime.

For maintainers, place reviewed, default-disabled packages here.

```text
packages/<package-id>/<version>/
  manifest.toml
  …
```

Build wiring copies `mods/preloaded/packages` next to the game executable as
`mods/bundled/`. That tree is build output: every build wipes and re-stages it,
so nothing you place there by hand survives.

Player-installed `.psxmod` archives live in `mods/installed/`, which the
launcher owns and no build ever touches. Install them through the launcher Mods
manager rather than committing them here.

See `psxrecomp/docs/MOD_PACKAGES.md`.
