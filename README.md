# yabi, a streamlined yabai fork

[![License Badge](https://img.shields.io/github/license/ctrl0477/yabi.svg?color=green)](https://github.com/ctrl0477/yabi/blob/main/LICENSE)
[![Documentation Badge](https://img.shields.io/badge/view-documentation-green.svg)](https://github.com/ctrl0477/yabi/blob/main/doc/yabi.asciidoc)
[![Wiki Badge](https://img.shields.io/badge/view-wiki-green.svg)](https://github.com/ctrl0477/yabi/wiki)
[![Changelog Badge](https://img.shields.io/badge/view-changelog-green.svg)](https://github.com/ctrl0477/yabi/blob/main/CHANGELOG.md)
[![Version Badge](https://img.shields.io/github/commits-since/ctrl0477/yabi/latest.svg?color=green)](https://github.com/ctrl0477/yabi/compare/v10.3.1...main)

## About

**yabi** is a streamlined, Apple Silicon–only, fully SIP-compliant fork of [&nearr;&nbsp;yabai][gh-yabai] for macOS 15 (Sequoia) and newer, designed to work as an extension to the built-in window manager of macOS without disabling System Integrity Protection.
It uses the `yabi` binary and CLI to let you control your windows, spaces and displays freely, with optional user-defined keyboard shortcuts using [&nearr;&nbsp;skhd][gh-skhd] and other third-party software.

The primary function of yabi is binary space partitioning (BSP) tiling window management; automatically modifying your window layout to allow you to focus on the content of your windows without distractions.
Core features include BSP/stack/float layouts, focus-follows-mouse, rules and signals, SIP-compliant scratchpads with auto-hide, and animation-free space switching—all with macOS System Integrity Protection enabled.
To keep the codebase lean and maintainable, yabi intentionally omits legacy Intel (x86-64) and pre-Sequoia macOS support, the SIP-disabling scripting addition, and non-core cosmetic extras (such as window frame animations, window opacity, window shadows, Picture-in-Picture, and insert feedback overlays). Existing upstream yabai (`yabairc`) configurations that set those removed options should remove those lines.

## Installation and Configuration

### Homebrew

Install from the `ctrl0477/tap` Homebrew tap:

```sh
brew install ctrl0477/tap/yabi
```

### Pre-built release

Install the latest release from [&nearr;&nbsp;Releases][yabi-releases] using the install script:

```sh
curl -L https://raw.githubusercontent.com/ctrl0477/yabi/main/scripts/install.sh | sh
```

### Build from source

```sh
git clone https://github.com/ctrl0477/yabi.git
cd yabi
make install
```

The compiled binary is written to `./bin/yabi` and is automatically ad-hoc code-signed on build. To preserve macOS permissions across rebuilds with a persistent certificate, run `make sign` (uses `yabi-cert` if available, falling back to ad-hoc signing).

### Permissions

yabi needs permission to control other apps. Start it as a service first, so that macOS checks yabi itself rather than your terminal:

```sh
yabi --start-service
```

**macOS 27.3 and later**

1. Print the real path of the binary. The permission is tied to this file (for Homebrew it is inside the Cellar):
   ```sh
   realpath "$(which yabi)"
   ```
2. Open **System Settings > Privacy & Security > System & App Protection Override**. The separate **Accessibility** list is for assistive technologies; yabi does not belong there.
3. macOS no longer shows a permission dialog. If yabi is listed under "Recently Requested", use that entry. Otherwise click **+**, press <kbd>⌘</kbd><kbd>⇧</kbd><kbd>G</kbd>, paste the path from step 1 and click **Open**.
4. Turn yabi on and allow it to control **all apps**, not only chosen apps.
5. yabi starts by itself within a few seconds. To check, run `tail /tmp/yabi_$USER.err.log`. It should end with `full access granted. restarting yabi..`.

**macOS 15.0 to 27.2**

Open **System Settings > Privacy & Security > Accessibility** and turn on yabi (click **+** to add it if it is not listed). yabi starts by itself once access is granted.

**skhd**

Grant skhd the same permission, using the path from `realpath "$(which skhd)"`. Like yabi, [skhd 0.3.10 or later](https://github.com/ctrl0477/skhd) (`brew install ctrl0477/tap/skhd`) waits for access and starts by itself once it is granted. Older versions of skhd do not: run `skhd --restart-service` after granting access.

**After upgrading**

Release binaries are ad-hoc signed and Homebrew installs each version at a new path, so macOS treats every upgrade as a new app. After `brew upgrade yabi`, remove the old yabi entry with **–**, add the new binary as above, and run `yabi --restart-service`.

If access is missing, or limited to some apps, yabi writes which setting to change to `/tmp/yabi_$USER.err.log` and waits instead of exiting.

### Configuration

- The [&nearr;&nbsp;yabi&nbsp;wiki][yabi-wiki] has detailed setup instructions and explains how to uninstall completely.
- On first launch, yabi checks all allowed configuration locations (`$XDG_CONFIG_HOME`, `~/.config`, and `~`) and automatically creates default `~/.yabirc` and `~/.skhdrc` files (including an Alacritty quake terminal scratchpad setup) if none are found.
- Sample configuration files can be found in the [&nearr;&nbsp;examples][yabi-examples] directory. Refer to the [&nearr;&nbsp;documentation][yabi-docs] or the wiki for further information.
- Keyboard shortcuts can be defined with [&nearr;&nbsp;skhd][gh-skhd] (`brew install ctrl0477/tap/skhd`) or any other suitable software you may prefer.

## Requirements and Caveats

Please read the below requirements carefully.
Make sure you fulfil all of them before filing an issue.

|Requirement|Note|
|-:|:-|
|Operating&nbsp;System&nbsp;Apple Silicon|Sequoia 15.0+, Tahoe 26.0+, and Golden Gate 27.0+ are supported.|
|Permissions|yabi must be allowed to control all apps: in System Settings > Privacy & Security > System & App Protection Override on macOS 27.3+, or in System Settings > Privacy & Security > Accessibility on macOS 15.0–27.2. See [Permissions](#permissions).|
|System&nbsp;Settings&nbsp;(macOS 15.x, 26.x, 27.x)|In the Desktop & Dock tab, inside the Mission Control pane, the setting "Displays have separate Spaces" must be enabled.|

Please also take note of the following caveats.

|Caveat|Note|
|-:|:-|
|Code&nbsp;Signing|When building from source (or installing from HEAD), it is necessary to codesign the binary so it retains its accessibility and automation privileges when updated or rebuilt. Ad-hoc signed binaries look like a new app to macOS after every build or upgrade: remove the old yabi entry from the permission list and turn the new one on.|
|Finder&nbsp;Desktop|Some people disable the Finder Desktop window using an undocumented defaults write command. This breaks focusing of empty spaces and should be avoided when using yabi. To re-activate the Finder Desktop, run: "defaults write com.apple.finder CreateDesktop -bool true".|
|NSDocument-based&nbsp;Applications|Windows that utilise native macOS tabs such as Terminal and Finder are kept in a single tile by default (`window_native_tabs on`). Set `yabi -m config window_native_tabs off` to revert to treating each tab as a separate window.|
|System&nbsp;Settings&nbsp;(macOS 15.x, 26.x, 27.x)|In the Desktop & Dock tab, inside the Mission Control pane, the setting "Automatically rearrange Spaces based on most recent use" should be disabled for commands that rely on the ordering of spaces to work reliably.|
|System&nbsp;Settings&nbsp;(macOS 15.x, 26.x, 27.x)|In the Desktop & Dock tab, inside the Desktop & Stage Manager pane, the setting "Show Items On Desktop" should be enabled for display and space focus commands to work reliably in multi-display configurations.|
|System&nbsp;Settings&nbsp;(macOS 15.x, 26.x, 27.x)|In the Desktop & Dock tab, inside the Desktop & Stage Manager pane, the setting "Click wallpaper to reveal Desktop" should be set to "Only in Stage Manager" for display and space focus commands to work reliably.|

## Licence and Attribution

yabi is a fork of [&nearr;&nbsp;yabai][gh-yabai] by Åsmund Vikane and is licensed under the [&nearr;&nbsp;MIT&nbsp;License][yabi-license], a short and simple permissive licence with conditions only requiring preservation of copyright and licence notices.
Licensed works, modifications, and larger works may be distributed under different terms and without source code.

---

*as per release v10.3.1*

<!-- Project internal links -->
[yabi-license]: LICENSE
[yabi-examples]: https://github.com/ctrl0477/yabi/tree/main/examples
[yabi-wiki]: https://github.com/ctrl0477/yabi/wiki
[yabi-docs]: https://github.com/ctrl0477/yabi/blob/main/doc/yabi.asciidoc
[yabi-releases]: https://github.com/ctrl0477/yabi/releases

<!-- Links to other GitHub projects/users -->
[gh-yabai]: https://github.com/asmvik/yabai
[gh-skhd]: https://github.com/ctrl0477/skhd
