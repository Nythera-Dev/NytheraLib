# CLI and IPC

Core provides typed command descriptors, argument parsing, help and Bash, Fish and Zsh completion generation under `src/cli/`. It also provides an IPC invocation context. Applications define commands, runtime completion providers and IPC handlers. Shell owns the `nythera msg` interface.

## Shared configuration schemas

Applications can publish and resolve user-facing configuration schemas under `~/.local/share/nythera/shared/config-schemas/` (or `$NYTHERA_CONFIG_SCHEMAS_DIR`), enabling consistent validation and tooling across the ecosystem.
