# Updates and crash reports

Both are set in **Application Settings → Updates and privacy**.

## Updates

A few seconds after it starts, and every twelve hours while it stays open,
Hesiod asks `hesiodengine.com` for the list of current builds. When there is a
newer one, **Update available** appears in the title bar. **File → Check for
Updates…** asks right away.

*Don't show this message again for this version* hides the notice until there is
a newer version than that one.

| System | What happens |
| --- | --- |
| Windows | Hesiod downloads the update, checks it and installs it at the restart. It asks about unsaved work first. If a file cannot be replaced, the previous version is put back. |
| Linux, macOS | The download page opens in your browser. |

Windows also falls back to the download page when Hesiod runs from a folder it
may not write to, or when the website has no checksum for the build.

**Versions** decides what counts as an update: stable releases, or the weekly
development builds. *Automatic* stays with the kind you have installed.

The check sends the version and the operating system of your Hesiod, and
nothing about you or your projects.

## Crash reports

When Hesiod closes unexpectedly it leaves a small text file on your computer.
At the next start it shows you that text and asks whether to send it. Nothing is
sent unless you agree; *Always* and *Never* are available in the settings.

A report holds:

- the kind of crash, the addresses in the program where it happened, and the
  node being computed,
- the version of Hesiod, the operating system and the graphics card,
- the last messages of the log, with file paths and your account name removed,
- your comment, if you write one.

It holds no project data. Reports are deleted from the website after 180 days.

## For developers

`scripts/symbolise_crash.py` turns the addresses of a Windows report into
function names. It needs `hesiod.map` of the same build, which the release
workflows keep as the `symbols-…` artifact:

```bash
python scripts/symbolise_crash.py hesiod.map report.txt
```

| Environment variable | Effect |
| --- | --- |
| `HESIOD_SERVICE_URL` | Use another server than `https://hesiodengine.com`, for instance a local one |
| `HESIOD_CRASH_TEST` | Crash at startup: `access`, `abort`, `throw` or `overflow` |
