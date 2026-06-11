#!/usr/bin/env bash

# Push this repo to the Home Assistant ESPHome config directory.
# Skip dev tooling, editor/agent config, caches, and build/git metadata that
# have no business living in the running ESPHome config dir.
excludes=(
  --exclude '.esphome'      # local ESPHome build cache
  --exclude '.git'          # git metadata
  --exclude '.gitignore'    # git metadata
  --exclude '.gitattributes' # git metadata
  --exclude '.venv'         # python virtualenv
  --exclude '__pycache__'   # python bytecode cache
  --exclude 'build'         # build artifacts
  --exclude '.vscode'       # editor settings
  --exclude '.claude'       # agent config
  --exclude '.omp'          # agent config
  --exclude '.autoenv.zsh'  # shell autoenv hook
)

rsync --archive --verbose --update "${excludes[@]}" ./ home-nas:~/stacks/home-assistant/esphome/config/
