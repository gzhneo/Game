# Git helpers

| Script | Purpose |
|---|---|
| `worktree_entfernen.ps1 -Pfad <worktree> [-Branch <name>]` | remove a worktree **safely**: the exe folders contain junctions to the asset folders, `git worktree remove --force` and `rm -r` would follow them and delete the game data. The script checks branch and open changes, moves `render-out` into the archive of the main directory, removes every junction individually with `cmd /c rmdir`, only then removes the worktree and compares the file count of the asset folders before/after. `-Reste` additionally cleans up folders that are no longer registered under `.claude\worktrees`. |
| `buildordner_entfernen.ps1 <folder> ...` | delete build folders **safely**: first removes every junction to the asset folders individually, deletes only if none is left, and compares the file count of the asset folders before/after. Only folders with `CMakeCache.txt`. |

Call from the repository; PowerShell scripts with `powershell -NoProfile -ExecutionPolicy Bypass -File ...`.
