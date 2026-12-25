#!/usr/bin/env bash
# scripts/devbox-up.sh — start the dev container.
#
# The devcontainers CLI does not read .env files for Dockerfile-based dev
# containers: it substitutes ${localEnv:VAR} from the shell environment. This
# wrapper sources .env.devbox (gitignored) when present and exports its
# variables before calling `devcontainer up`:
#   - DEVBOX_BASE_IMAGE : devbox image the Dockerfile builds on (default below)
#   - DEVBOX_SSH_AUTH_SOCK : SSH agent socket inside the container
#   - DEVBOX_SSH_RELAY_TARGET : optional host relay target
#   - RELIC_HOST_UID / RELIC_HOST_GID : host UID/GID (macOS Docker Desktop)
# Without .env.devbox the pinned default below applies. Launch through this
# wrapper (bare `devcontainer up` only has the untagged devcontainer.json
# default and would use :latest).
#
# Usage: ./scripts/devbox-up.sh [--pull-base] [devcontainer up args]
#   e.g. ./scripts/devbox-up.sh --remove-existing-container
#        ./scripts/devbox-up.sh --pull-base --remove-existing-container
set -euo pipefail

cd "$(dirname "$0")/.."

if [[ -f .env.devbox ]]; then
  set -a
  # shellcheck disable=SC1091
  . ./.env.devbox
  set +a
fi

# Devbox base image: updates lazygit/nvim/configs when a new image is pulled
# and the container is recreated. Keep in sync with .devcontainer/Dockerfile.
: "${DEVBOX_BASE_IMAGE:=ghcr.io/busymoood/docker-ide:dev-jfi}"
export DEVBOX_BASE_IMAGE

# Host UID/GID: the entrypoint uses them to align the container `dev` user with
# the workspace owner. Docker Desktop (macOS) reports the bind mount as
# root:1000, so leaving them empty aliased `dev` to UID 0 (root shell). Default
# them to the current host user; they are frozen in containerEnv at creation,
# so a change requires `--remove-existing-container`.
: "${RELIC_HOST_UID:=$(id -u)}"
: "${RELIC_HOST_GID:=$(id -g)}"
export RELIC_HOST_UID RELIC_HOST_GID

PULL_BASE=0
ARGS=()
for arg in "$@"; do
  if [[ "$arg" == "--pull-base" ]]; then
    PULL_BASE=1
  else
    ARGS+=("$arg")
  fi
done

if [[ "$PULL_BASE" -eq 1 ]]; then
  docker pull "$DEVBOX_BASE_IMAGE"
fi

exec devcontainer up --workspace-folder . ${ARGS[@]+"${ARGS[@]}"}
