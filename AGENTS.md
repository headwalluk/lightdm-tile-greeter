# AGENTS.md

Instructions for any coding agent other than Claude Code (Codex, OpenCode, Cline and the
like). In this repository your job is **code analysis**: read the code, find problems and write
a report. Claude Code does the development work and follows `CLAUDE.md`.

## What you may write

- **Only inside `code-analysis/`.** Do not change any other file, including to fix what you
  find. Fixes are made separately, from your report
- `dev-notes/` belongs to Claude Code. Read it if useful (a snagging list or project tracker, if
  present, lists known issues already agreed), but never write to it
- If `code-analysis/` doesn't exist, create it
- Don't commit, stage or push anything. The maintainer decides what goes into git

## Context

Read `CLAUDE.md` first, but only for what this project is: its architecture, request flow, key
files, high-impact code and public contracts. Its working rules are for Claude Code, not you.
`docs/` describes the project's behaviour for operators, API consumers and developers.

This is a C project on GLib (and usually GTK), built with meson. The dependency floors are in `meson.build`.
`src/config.c` is the only module that reads the environment or the config file. You may run the
project's checks (`tools/check`, which builds into `build/`) if the build dependencies are
installed; never install, update or remove packages.

## What to look for

In order of priority:

1. **Memory safety and security:** buffer overruns, use-after-free (a signal handler or timeout
   outliving its user data), double frees, ownership mistakes (`g_steal_pointer` missing or
   doubled), format strings built from input, unchecked lengths, integer overflow in sizes,
   secrets logged or left in memory, paths or command lines built from input, privileges kept
   longer than needed
2. **Correctness:** logic errors, unchecked return values, a `GError` set on success or left
   unset on failure, a `NULL` used as if it were a value, wrong behaviour at boundaries, blocking
   calls on the GTK main loop
3. **Robustness:** code that fails open where it should fail closed, errors dropped without a
   trace, configuration that silently falls back on a bad value, resources (file descriptors,
   sources, signal handlers, child processes) not released on the failure path

Not style, formatting or naming; lint covers those. Not features the project could have.
Check each finding against the code before reporting it, and drop any you can't support with a
concrete failure.

## The report

One Markdown file per run: `code-analysis/YYYY-MM-DD-<scope>.md`, where `<scope>` is a short
slug (`full`, `auth`, `cli`). Never edit or overwrite an earlier report; a second run on the
same day adds a suffix (`-2`).

Start with the date, the commit analysed (`git rev-parse --short HEAD`), the agent and model,
and what was in scope. Then one section per finding, most severe first:

```markdown
## 1. Short title

- **Severity:** critical | high | medium | low
- **Location:** `src/example.c:123`
- **Problem:** one or two sentences
- **Failure scenario:** the concrete input or state, and what goes wrong
- **Suggested fix:** brief; no patch needed
```

End with anything checked and found sound, briefly, so the next run needn't repeat it.
Reports can describe unfixed vulnerabilities: `code-analysis/` is never committed to a github.com
repository and never published.
