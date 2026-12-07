# CLI and IPC

NytheraLib provides shared typed CLI and IPC command descriptors under `src/cli/` and `src/ipc/`, along with shared configuration schema exports.

## Typed command descriptors

`src/cli/` and `src/ipc/` define the shared argument parsing, positional/option schemas, and socket IPC framing used by `nythera msg` and application CLI entry points. Keeping command descriptors in NytheraLib ensures consistent argument validation, completion generation, and IPC message handling without coupling Shell and Files to each other's runtime services.

## Shared configuration schemas

Applications can publish and resolve user-facing configuration schemas under `~/.local/share/nythera/shared/config-schemas/` (or `$NYTHERA_CONFIG_SCHEMAS_DIR`), enabling consistent validation and tooling across the ecosystem.
