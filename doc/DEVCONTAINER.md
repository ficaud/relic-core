### Update the image

```bash
docker pull ghcr.io/busymoood/docker-ide:latest
./scripts/devbox-up.sh --remove-existing-container --build-no-cache
docker exec -it <container> lazygit --version
```

Only the image layers change; the workspace and the `relic-devbox-local` volume
are preserved.

## Firmware toolchain

The recommended development environment is the dev container in `.devcontainer/`.
It starts from the published devbox image
`ghcr.io/busymoood/docker-ide:latest` and adds the firmware toolchain on top: Zephyr SDK 1.0.1
(ESP32 + ESP32-S3), Zephyr v4.5.0, Emscripten, west, esptool,
clangd/clang-format and the Python build tooling.

The devbox image is configurable: `cp .env.devbox.example .env.devbox` then set
`DEVBOX_BASE_IMAGE` to point at another tag/digest.

### Prerequisites

- Docker (Docker Desktop, or Docker Engine + the Compose plugin).
- The devcontainers CLI: `npm install -g @devcontainers/cli`.

### Launch

```bash
./scripts/devbox-up.sh
devcontainer exec --workspace-folder . zsh
```

`zsh` starts directly in the devbox shell.

### Renew / recreate the container

The wrapper reuses an existing container. After editing `devcontainer.json` or
changing the image reference, recreate it:

```bash
./scripts/devbox-up.sh --remove-existing-container
```

The named volume `relic-devbox-local` (mounted at `/home/dev/.local`:
LazyVim plugins, Mason, OpenCode auth) is preserved. To reset tool state:

```bash
devcontainer down --workspace-folder . 2>/dev/null || true
docker volume rm relic-devbox-local
./scripts/devbox-up.sh --remove-existing-container
```
