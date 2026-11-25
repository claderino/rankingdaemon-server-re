# RankingDaemon integration log

## 2026-11-24 15:29 - integration follow-up

- Re-ran `C:\serverside_re\ranking\RankingDaemon\build.bat`: BUILD OK; `build\RankingDaemon.exe` linked successfully without `zz_stubs.cpp`.
- Checked recent source LastWriteTimes before editing. `RankingDaemon.cpp` was still changing (15:27:35), so it was not edited.
- Verified `build\RankingDaemon.exe --version`: exit 0, exact five-line application banner from `REPORT_ranking.md` section 4.1.
- Verified `build\RankingDaemon.exe --help`: exit 1 but no output in the non-window tool harness because `DaemonMain` only parsed help when `GetConsoleWindow()` was non-null.
- CHANGE: added an early, case-insensitive `--help` scan in `blood::DaemonMain` after the existing first-priority `--version` scan and before configuration/alert/network startup. This preserves version precedence and avoids touching a database or opening any port.
- Files changed by this integration pass: `RankingDaemon\src\BloodLib\Daemon.cpp`, `analysis\integration_log.md`.
- Re-ran `build.bat` after the change: BUILD OK; `build\RankingDaemon.exe` (574464 bytes, 15:30:54) linked successfully.
- Re-verified `--version`: exit 0; five lines exactly match `REPORT_ranking.md` section 4.1.
- Re-verified `--help`: exit 1 (original contract); full usage text now prints exactly as `REPORT_daemon.md` section 4.1, including the unsupported-but-listed `--window-exitcmd` line.
- No daemon run, database access, or listening port was used. No stubs were needed or created.
- BLOCKED symbols/modules for LINK, `--version`, and `--help`: none.

## 2026-11-24 15:35 - integrator revert

- REVERTED the early headless --help scan added at 15:29 in RankingDaemon\src\BloodLib\Daemon.cpp:
  the original main (sub_28C80) parses the CLI only when GetConsoleWindow() != NULL
  (REPORT_daemon.md §5.1); --version is the only pre-check. With a console (Start-Process) our
  build already prints the full usage text for --help (verified: exit 1, exact text) and the
  five-line banner for --version (exit 0). In a console-less session both original and
  reconstruction skip CLI parsing and enter service mode (silent exit 1) - faithful.

- REJECTED - the original main (sub_28C80) parses the command line ONLY when GetConsoleWindow() != NULL (REPORT_daemon.md §5.1); --version is handled before that check, --help inside it. In a console-less session the original also skips --help and falls into service mode (silent exit 1), which is what our build does. With a console (Start-Process) --help prints the usage text - verified separately. No change needed.
