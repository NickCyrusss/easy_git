# Easy Git

**English** | [简体中文](README.zh-CN.md)

A desktop Git client for **Linux and Windows**, built with **C++17 and Dear ImGui**, featuring commit graphs, multi-repository tabs, and optional AI commit messages.

Easy Git takes inspiration from GitKraken's three-panel interface. It is an independent project and is not affiliated with or endorsed by GitKraken. The project is in early development and is available under the [MIT license](LICENSE).

![Multiple repositories and working-tree files](docs/multiple-repositories.png)

## Features

- **Multiple repositories:** browse folders, open and reorder repository tabs, and restore open repositories in the saved tab order on startup. Tab changes are saved locally. Each tab keeps its own draft, selection, and view state during the session.
- **Commit graph:** inspect branches, merges, commit details, and changed files. Commit and stash times use the computer’s local timezone (including daylight saving); graph rows show date and time, with seconds and timezone in details/tooltips. Clicking a local or remote branch scrolls to its tip, loading additional history when necessary.
- **File workflow:** separate Unstaged and Staged panels, Path and Tree views, filtering, inline diffs with line numbers, Ctrl/Shift selection, file/line/hunk staging, unstaging, and confirmed discard.
- **Git operations:** commit, create and switch branches, create tags, manual fetch from the toolbar, fast-forward-only pull, push (first push of a branch without an upstream publishes it to `origin` and sets tracking), cherry-pick, merge, revert, soft/mixed/hard reset, clone, initialization, branch deletion, and force push with an explicit lease. Pull preserves compatible local changes, including staged changes. If restoring a temporary backup fails, it remains in the stash for recovery and the error is shown.
- **Terminal:** the button after Refresh opens a terminal in the current repository directory. Linux uses `xdg-terminal-exec` or the configured `x-terminal-emulator` alternative; Windows opens the system command interpreter (`COMSPEC`).
- **Stash:** save tracked and untracked changes; click to preview, double-click a sidebar stash to apply it immediately while retaining the stash, or use the context menu to apply or delete. Conflict operations expose Continue, Abort, and Skip where supported.
- **Silent monitoring:** the active repository is checked about once per second in an independent background task. Local file/index, commit, ref and stash changes refresh the view only when detected. Monitoring leaves actions enabled and keeps the status bar, draft and preview intact; it pauses during operations, dialogs and button/drag interactions; typing a commit draft remains supported. Background failures retry silently.
- **Silent fetch:** the active repository fetches all configured remotes once when first monitored, then every 5 minutes while active. Fetch scheduling pauses during operations, dialogs and button/drag interactions; an already running fetch may finish after switching tabs. Fetch runs independently of local monitoring, keeps actions enabled, and does not show loading/errors or alter the draft, working tree or local branch. Failures wait until the next interval; fetched refs appear through silent monitoring. The toolbar Fetch button remains available for immediate fetching.
- **Refresh on repository switch:** selecting a repository tab refreshes its local status and commit graph. Busy tasks finish first; commit/stash previews, file selection, and commit drafts are preserved, and open working-file diffs are updated. The switch refresh reads local Git data; the separate silent-fetch schedule may also run when the tab becomes active.
- **Sidebar search:** the filter above Workspace matches entries across Workspace, Local, Remote, Tags, and Stash by name (case-insensitive for English). After selecting any sidebar entry, type directly to edit this filter. Each repository keeps its own filter during the session; clearing it restores all entries. Section headers and action buttons remain available.
- **Branch shortcuts:** double-click a local branch to switch to it; double-click a remote branch to create and switch to a tracking branch (Git reports an error if that local name already exists). The current-branch dropdown clears and focuses its search field each time it opens, without refreshing repository data; type to filter branches.
- **Context menus:** sidebar, file-list, and Working changes line menus share the same body font and spacing in both themes.
- **Appearance:** light and dark themes, automatic window-size restoration, and resizable panels. Local, Remote, Tags, and Stash keep their collapse headers visible while their lists scroll independently. Drag the horizontal separators to resize expanded sections; collapsed sections release their space. Heights and collapse states are independent per repository for the current session.
- **Optional AI:** generate an editable commit draft from staged changes using OpenAI or Anthropic compatible APIs, with 36 searchable provider/platform presets and independent, named model configurations.

## Debian package

Download the [v0.1.8 amd64 `.deb`](https://github.com/NickCyrusss/easy_git/releases/download/v0.1.8/easy-git_0.1.8_amd64.deb) and [SHA256SUMS](https://github.com/NickCyrusss/easy_git/releases/download/v0.1.8/SHA256SUMS) from [GitHub Releases](https://github.com/NickCyrusss/easy_git/releases/tag/v0.1.8). Packages are built and tested on Ubuntu 22.04 (x86-64).

```sh
sha256sum -c SHA256SUMS
sudo apt install ./easy-git_0.1.8_amd64.deb
```

The package includes the application-menu launcher and icon. Launch **Easy Git** or run `easy_git`; remove with `sudo apt remove easy-git`. User configuration in `~/.easy_git` is retained.

To build a package locally (requires `dpkg-dev` plus the build dependencies below):

```sh
cmake -S . -B build-deb -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build-deb -j 4
ctest --test-dir build-deb --output-on-failure
(cd build-deb && cpack -G DEB)
```

The `.deb` is written to `build-deb/`. Pushing a version tag matching the CMake version (for example `v0.1.8`) runs the release workflow: build and test the Debian package on Ubuntu, verify the install and the desktop entry, build and test the Windows package on `windows-latest`, then upload both assets to GitHub Releases.

## Windows package

Download [easy_git-win64.zip](https://github.com/NickCyrusss/easy_git/releases/download/v0.1.8/easy_git-win64.zip), extract it, and run `easy_git.exe`. The folder contains the executable, the runtime DLLs, and the license; Git for Windows must be installed and on `PATH`. Build it yourself with the steps under [Windows](#windows) below.

## Build and run

Supported platforms are Linux (X11) and Windows 10/11 on x64. In both cases you need Git, CMake 3.22+, a C++17 compiler, OpenGL, libcurl, and json-c.

On Ubuntu/Debian:

```sh
sudo apt install build-essential cmake ninja-build git libgl1-mesa-dev \
  libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev \
  fonts-dejavu-core fonts-noto-cjk zenity pkg-config libcurl4-openssl-dev libjson-c-dev

git clone https://github.com/NickCyrusss/easy_git.git
cd easy_git
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j 4
./build/easy_git
```

The executable embeds its window/taskbar icon. To add Easy Git to your Linux application menu with an icon, install it for the current user:

```sh
cmake -S . -B build -DCMAKE_INSTALL_PREFIX="$HOME/.local"
cmake --build build -j 4
cmake --install build
```

This installs the executable, desktop launcher, and icon. Launch **Easy Git** from the application menu; file managers may still show a generic icon for the ELF executable itself.

### Windows

Build with the [MSYS2](https://www.msys2.org/) UCRT64 toolchain; Git for Windows must be installed and on `PATH`. Open the **MSYS2 UCRT64** shell, install the toolchain and libraries once, then configure and build:

```sh
pacman -S --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake \
  mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-pkgconf \
  mingw-w64-ucrt-x86_64-curl mingw-w64-ucrt-x86_64-json-c

git clone https://github.com/NickCyrusss/easy_git.git
cd easy_git
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j 8
./build/easy_git.exe C:/path/to/repository
```

Use the UCRT64 environment rather than MINGW64 or MSYS: `libcurl` and `json-c` come from that repository, so the compiler and the libraries must match. Any MSYS2 installation directory works; the paths below assume the default `C:\msys64`.

The result is a dynamically linked `build/easy_git.exe`. It needs the MinGW runtime, libcurl, and json-c DLLs, so either put `C:\msys64\ucrt64\bin` on `PATH` when launching it, or copy the dependencies beside the executable for a portable folder:

```sh
ldd build/easy_git.exe | awk '/ucrt64\/bin/ {print $3}' | while read -r dll; do cp "$dll" build/; done
```

CMake's `install` and `CPack` rules and the `.desktop` launcher remain Debian-only; on Windows the application is a portable folder. The embedded window icon is used for the window and taskbar, and there is no installer or Start-menu entry.

The executable is linked as a GUI-subsystem program, so double-clicking it opens only the application window; no console window appears beside it. When it is started from an existing cmd or PowerShell console it attaches to that console, so `--help` and error output are still visible. Console hosts do not wait for GUI programs, so scripts that must observe the result use a wait, for example `Start-Process -Wait` in PowerShell or `start /wait` in cmd.

Settings live in `%USERPROFILE%\.easy_git`. Git commands capture their output through files in the system temporary directory; when that directory is not writable (sandboxed launches, redirected or policy-restricted `%TEMP%`), the app falls back to `%LOCALAPPDATA%\easy_git\tmp`, then the executable's directory, then the working directory. Use `--config <path>` to keep a separate profile, which is also the workaround when the profile directory itself is read-only.

Use **Browse...** to choose a repository, or pass one or more paths:

```sh
./build/easy_git /path/to/repository
./build/easy_git /path/to/repository-a /path/to/repository-b
```

The folder picker uses Zenity on Linux and the native folder dialog on Windows. Manual path entry remains available when no picker is available. Paths inside a repository resolve to its root, and reopening the same root selects its existing tab.

CMake downloads Dear ImGui **v1.92.5** and GLFW **3.4** with SHA-256 verification. For offline builds, set `FETCHCONTENT_SOURCE_DIR_IMGUI` and `FETCHCONTENT_SOURCE_DIR_GLFW` to local source directories, or place those versions in `.deps/imgui-1.92.5` and `.deps/glfw-3.4`.

No proxy is required by default. If your network needs one for dependency downloads, set `https_proxy` and `http_proxy` before running CMake, for example to `http://127.0.0.1:32766`. The application's AI proxy is configured separately and defaults to an empty value (direct connection).

## Everyday workflow

1. Select **Working changes** or **// WIP** to inspect unstaged and staged files. Click a file to display its diff; use **< Commit graph** to return to history and clear file/line selections.
2. Stage individual files or a selection. **Ctrl+click** toggles a file, **Shift+click** selects a range, and **Ctrl+Shift+click** adds a range. Tree selection follows visible directory order and skips collapsed entries.
3. Enter a summary and optional description, then click **Commit changes**. Commits require staged changes and no unresolved conflicts. Configure your Git author identity before your first commit.
4. Select a commit to browse **Changed Files**, or right-click a commit/branch for Git operations. Clicking a sidebar branch navigates to its tip; checkout is a separate action in the branch selector or context menu.
5. Press **F5** to refresh after external changes. Git work runs asynchronously, and failures display the command error.

Right-click a file in **Unstaged**, **Staged**, or a commit/stash file list and select **View file history**. The history window shows commits on the left and the selected revision’s file diff on the right, with author, local time, and SHA. It follows renames, supports deleted files, loads 100 entries at a time, and provides **Load more** and **Copy patch**. Working files start from HEAD (staged renames use their original path); committed/stashed files start from the selected revision. New files without commits show an empty history. Browsing history preserves your workspace preview and commit draft.

Right-click a file in a commit or Stash file list and select **Apply changes to working file** to apply that file's diff to the current working tree. You do not need to open its diff first. The operation keeps the index unchanged and does not create a commit; a Stash is retained. It applies the patch rather than restoring the entire historical file. Binary diffs and patches that do not match the current file are rejected with an error.

![File history](docs/file-history.png)

Hover a file row and click **Stage File** or **Unstage** directly; selecting the file first is optional. The button stays available while you hold the mouse button and executes on release. Row buttons affect only that file. With no files selected, the group’s **Stage All Changes** / **Unstage All Changes** button applies to the entire group; with a selection, it applies to the selected files.

With no file selected, **Discard** targets all unstaged files in the repository, including files hidden by filtering or collapsed folders. Selecting unstaged files limits Discard to that selection; selecting only staged files disables it. The confirmation lists the exact scope, and Cancel keeps the changes. **Discard** removes unstaged changes while preserving staged content; discarding untracked files deletes them. Conflicts, directories, and submodules require handling in an editor or their own repository.

**Hard reset** requires an extra confirmation because it overwrites the index and working tree and can remove untracked paths that obstruct checkout. Soft reset keeps staged and working changes; mixed reset resets the index but keeps working files.

The toolbar **Stash** button after **Pull / Push** immediately saves all staged, unstaged, and untracked changes in the active repository (excluding ignored files). It uses **Commit summary** as the stash message, or `Saved from easy git` when empty, and clears **Commit summary** after success while keeping the description. A failed stash keeps the summary; a new summary typed while the operation runs is also preserved. The button is disabled when there are no changes, before the first commit, or while an operation is running.

Stashes appear immediately before their own base commit in **Commit graph**, displaying a purple **STASH** badge beside their names without the `stash@{n}` prefix and connected to that commit, with author/date and search support. Multiple stashes on the same base appear newest first. If the base is outside the loaded history, its stashes remain available in the sidebar and appear in the graph when the base is loaded. Clicking a stash in the graph or sidebar only previews its files and diffs; both offer **Apply / Delete** in the context menu. **Apply** retains the stash and can restore the index; **Delete** asks for confirmation and rejects stale list positions. Click a conflicted file to open the built-in editor, save its resolution, and use **Continue** when an operation is in progress. Stash-apply conflicts follow the normal stage-and-commit workflow.

![Git operation menu](docs/git-operations.png)

![Stash preview](docs/stash-preview.png)

## Partial staging, discard, and conflict resolution

In a working-tree diff, click changed lines to select them, use Ctrl/Shift to adjust the selection, then click **Stage lines** or right-click **Stage selected lines**. Each `@@` header has a **Stage hunk** button. Open a file from **Staged Files** to use **Unstage lines** or **Unstage hunk**. Stage/Unstage changes only the index and rejects stale previews. Binary files, symlinks, submodules, and renames use whole-file operations.

For replacements, selecting either the old or new line selects both for Stage, Unstage, and Discard. Consecutive replacements with equal old/new line counts pair by position; unequal counts select the whole continuous replacement block. Pure additions/deletions remain individually selectable. Highlighting and Discard confirmation show the full selection.

Open a file from **Unstaged Files** to select changed lines and click **Discard lines** (also available in the right-click menu), or use **Discard hunk** beside a `@@` header. Confirmation lists the selected lines. Discard reverses only those working-tree edits, preserves staged content and other changes, and rejects a changed preview. Partial discard supports regular text files up to 1 MiB; discarding all lines of an untracked file removes it. Discarded edits cannot be undone in the app.

Click a conflicted file to open **Resolve conflict**. **Current / ours** and **Incoming / theirs** appear side by side above an editable **Output**. Navigate unresolved blocks with Previous/Next or arrow keys outside text input. Check individual lines on either side and **Apply selected lines**, **Take block**, or **Take both blocks**; **Incoming first** controls the order when combining both sides. **Undo choice** restores up to 16 selection operations; manual output edits retain the text editor's own undo behavior. You can also **Use entire file** or **Accept deletion**; binary conflicts support entire-version selection only. Saving is disabled while conflict markers remain. **Save and mark resolved** writes and stages the result without committing, and rejects externally changed files or index entries. The editor supports regular files up to 1 MiB. During rebase, Current is the rebased base and Incoming is the replayed commit.

Use the **Open / Clone / Initialize** choices in the repository dialog to open, clone into a new or empty folder, or initialize a folder with an initial branch name. Clone and initialization open the resulting repository automatically; initialization leaves existing files uncommitted.

Right-click a local or remote branch and choose **Delete branch...**. Local deletion checks whether the branch is merged; an explicit checkbox permits unmerged deletion, while checked-out branches remain protected by Git. Remote deletion checks the remote tip before deleting it. Right-click **Push** or the current local branch for **Force push with lease...**; review the source/target and confirm. An upstream and fetched tracking reference are required. The recorded lease refuses to overwrite a remote tip that changed after it was observed.

Interaction references: [GitKraken partial staging](https://support.gitkraken.com/working-with-commits/staging/) and [merge conflict workflow](https://help.gitkraken.com/gitkraken-desktop/branching-and-merging/).

![Partial staging and discard](docs/partial-staging.png)

![Discard hunk confirmation](docs/discard-hunk.png)

![Conflict editor](docs/conflict-editor.png)

## Themes, AI, and saved settings

The top-right **Light / Dark** button switches themes. In **Settings**, choose **Interface font** and **Diff font** independently from installed TTF/OTF/TTC files; each list supports search. Choose **Default** to restore the standard fonts. Adjust **Interface size (px)** (12–20, default 16) and **Diff size (px)** (10–24, default 14) independently; **Reset font sizes** restores both defaults. Save settings to apply fonts and sizes immediately, without restarting. Missing font files fall back to the defaults; the Noto CJK fallback remains available when installed. **Settings** controls AI generation, which is disabled by default.

1. Enable AI commit messages and search **AI Provider / Model** to choose a preset. The 36 presets cover Chinese and international providers, inference platforms, and local servers; see the [provider catalog and official references](docs/ai-providers.md). Use **Add model** to create additional named configurations, including multiple models from the same provider. **Delete model** removes custom configurations after confirmation; built-in presets cannot be deleted.
2. Choose **Request format**: **OpenAI** (Chat Completions) or **Anthropic** (Messages). Set your API base URL, model/endpoint ID, and API key. You can also configure the proxy, output language, timeout, output token limit, diff size limit, and style instructions. Preset model IDs and URLs are editable for your account and region.
3. Switch providers to restore their individual settings, including request format, keys and customized model names. A provider's first selection uses its defaults. **Save settings** saves all profiles edited in the dialog; **Cancel** discards the dialog's edits, including added or deleted models.
4. Stage your changes and click **AI Generate**, to the right of **COMMIT**. Review the returned summary and description before committing. Generation never commits automatically.

Only the staged diff and its statistics are sent to the selected provider. Unstaged changes are excluded. The default diff limit is **65,536 bytes**; larger requests are rejected instead of silently truncated. **Cancel AI** cancels a request; failures preserve the draft, and results are rejected if the index changed during generation. Requests may incur charges from your provider.

OpenAI format sends Bearer authentication and reads `choices[].message.content`; its **Token limit field** selects `max_tokens` or `max_completion_tokens` (the OpenAI preset uses the latter). Anthropic format sends `x-api-key` and `anthropic-version`, a top-level system prompt, and reads text blocks from `content[]`, excluding thinking blocks. Truncated or incomplete responses are rejected. Remote endpoints must use HTTPS; localhost endpoints may use HTTP and bypass the proxy. Base URLs and full `/chat/completions` or `/messages` endpoints are accepted. Changing format may require changing the URL to the provider’s corresponding compatible API; it does not make an unsupported API compatible. The proxy defaults to blank (direct).

Window width and height are saved automatically after resizing and restored on startup (minimum 1080 × 720). Window position, maximized state and panel layouts are not saved.

Window dimensions, open repositories, the active repository, theme, and all AI profiles are saved to **`~/.easy_git`** as JSON and restored on startup. Saves replace the file atomically with **0600** permissions. Failed saves report an error and are retried automatically; only successful writes count as saved. API keys are stored as plaintext in this owner-only file. Existing single-provider configurations remain supported. The old fixed **Custom** entry migrates to a deletable **Imported model** profile without losing its settings; legacy files retain their original OpenAI request format. A malformed file is preserved and reported until you explicitly save replacement settings.

Use a separate configuration file for testing:

```sh
./build/easy_git --config /tmp/easy-git-test.json /path/to/repository
```

Git authentication uses your existing SSH configuration or credential helper. The application does not store Git credentials or prompt for passwords. Git HTTP(S) operations inherit the process's proxy environment; SSH uses your SSH configuration.

![Light theme and generated commit draft](docs/ai-light-theme.png)

## Tests

```sh
ctest --test-dir build --output-on-failure
```

Tests create disposable repositories in the system temporary directory (`/tmp` on Linux, `%TEMP%` on Windows), falling back to `%LOCALAPPDATA%\easy_git\tmp`, the build directory, and the working directory when that is not writable. On Windows, checks that need POSIX behaviour are skipped: symlink handling, `:(glob)` magic pathspecs, newlines in file names, and the timezone matrix that relies on the IANA database. `core.autocrlf` is exercised through the normal partial staging and discard paths.

| Test | Coverage |
| --- | --- |
| `git_workflow` | Status, unusual paths, staging, commits, commit graphs, pagination, file diffs, rename-following file history with deleted/root revisions, literal paths, limits and merge coverage, stash, and local remote operations |
| `git_operations` | Cherry-pick, merge, revert, reset modes, stash handling, applying a commit file diff while preserving the index, conflict continuation/abort/skip, and discard protections |
| `git_workflows` | Partial staging/unstaging/discard, linked replacement lines and preserved line order, selection isolation and stale-preview rejection, conflict resolution and leftover diff3 marker rejection, clone/init, local/remote branch deletion, first-push publication and upstream setup, existing-upstream handling, non-fast-forward/detached-HEAD/missing-origin rejection, and force-push lease rejection |
| `settings_and_ai` | Configuration replacement and permissions, window-size round trips and validation, per-model settings and migration, custom model add/delete protection, OpenAI/Anthropic HTTP requests and responses, cancellation, and stale-index protection |
| `repository_tabs` | Headless ImGui interactions, fixed sidebar headers with independent scrolling and draggable section separators, sidebar filtering across all sections with case-insensitive English and Chinese substring matching, clearing and per-tab isolation, independent tabs and drafts, branch navigation, file selections, unselected row actions with mouse press/hold/release, Stage All/Unstage All without selection, toolbar Stash naming and saved content at 1080×720, summary clearing on success and retention on failure, stash grouping by base commit, paginated base loading, graph stash search and preview, batch operations, settings Save/Cancel including model add/delete, partial unstage, linked line selection with Ctrl/Shift and complete discard confirmation/cancellation, external diff refresh after edits/atomic saves/deletion/restoration, staged-preview isolation, local timestamps across timezones and daylight saving, conflict line selection/order/undo and output-size protection, repository-switch refresh with busy-task deferral, file-history loading/revision selection/empty states and preview isolation, silent one-second monitoring with enabled actions, unchanged-state suppression, draft/status preservation, failure retries and stale-result rejection, silent-fetch timing/failure handling and remote-ref refresh, and restart recovery |

AI tests use a local loopback HTTP server and require permission to listen on a local port. They do not call paid providers. Actual provider calls require your own API key and have not been validated by these tests.

Build and test the backend without GUI dependencies:

```sh
cmake -S . -B build-core -DEASY_GIT_BUILD_GUI=OFF
cmake --build build-core -j 4
ctest --test-dir build-core --output-on-failure
```

Optional GUI smoke check. On Linux, with `xvfb` and `xauth` installed:

```sh
xvfb-run -a -s '-screen 0 1440x900x24' \
  ./build/easy_git /path/to/repository --config /tmp/easy-git-smoke.json \
  --frames 30 --screenshot /tmp/easy-git.ppm
```

On Windows the same flags run against the desktop session and write a PPM the same way. Because the shell does not wait for a GUI-subsystem program, start it with a wait so the file exists when the command returns:

```powershell
Start-Process -FilePath .\build\easy_git.exe `
  -ArgumentList 'C:\path\to\repository','--config',"$env:TEMP\easy-git-smoke.json",'--frames','30','--screenshot',"$env:TEMP\easy-git.ppm" `
  -Wait
```

The Windows run needs an interactive desktop session with an OpenGL 3.3 driver, and a window appears while the frames are rendered.

Screenshots in `docs/` come from the running application with temporary demonstration repositories. Mouse-driven checks cover staging one hunk, confirming discard of another while preserving staged content, and unstaging the first hunk while retaining its working-tree edits. Native window resizing and restart restoration were also checked under Xvfb: resizing to 1220 × 780 automatically saved only width/height, and the next launch restored that size.

Check the embedded icon and desktop window identity (requires Python 3, `xvfb`, `xauth`, and `xprop` from `x11-utils`). The test runs a relocated executable with temporary settings:

```sh
xvfb-run -a python3 tests/icon_smoke.py build/easy_git
```

## Current limitations

- Linux (X11) and Windows 10/11 (x64) are supported; Wayland desktops require XWayland, and a macOS process backend is not implemented. The minimum window size is 1080×720.
- Windows builds are portable folders: CMake's `install`/`CPack` targets, the `.desktop` launcher, and icon registration remain Linux-only, so the DLLs produced by the toolchain must stay beside the executable or on `PATH`.
- No interactive rebase editor or commit drag-and-drop. Existing externally started rebases can be continued or aborted.
- Partial staging, unstaging, discard, and conflict editing operate on regular text files; binary conflict resolution is whole-version only. Symlinks/submodules and renamed files require whole-file or external operations.
- Merge diffs use the first parent. History loads in batches of 300; search covers loaded commits only, and graph edges are hidden while filtering.
- Commit drafts, file selections, and panel layout last only for the current session. The active repository checks for local changes about once per second and updates silently. External file saves/deletions and staged-content changes refresh the corresponding working-file preview, clearing stale line selections only when its diff changes. Commit/stash previews stay pinned to their revisions; unstaged edits do not replace staged previews. Refresh remains available for immediate reloads.
- Git commands have a 120-second timeout and an 8 MiB output limit. Exceeding either reports an error rather than presenting incomplete results.

## Contributing

Issues and pull requests are welcome. Include your operating system (Linux distribution or Windows version), reproduction steps, and relevant error messages in a [bug report](https://github.com/NickCyrusss/easy_git/issues). Do not include API keys, personal configuration files, or private repository content. Run the relevant tests for Git, settings, or AI changes, and describe how you checked any UI changes.

## License and acknowledgments

Easy Git is licensed under the [MIT license](LICENSE). Thanks to [Dear ImGui](https://github.com/ocornut/imgui), [GLFW](https://github.com/glfw/glfw), [libcurl](https://curl.se/libcurl/), [json-c](https://github.com/json-c/json-c), and [Git](https://git-scm.com/). Third-party projects retain their respective licenses.
