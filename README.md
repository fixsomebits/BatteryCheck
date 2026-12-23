# FixSomeBits BatteryCheck

**Check the condition of a notebook battery at a glance - with a clear rating, the capacity history, a load test and a report for the customer.**

Windows knows a lot about the battery, but only shows it in the HTML file of `powercfg /batteryreport`.
BatteryCheck shows the same data right after the start, says in plain words what it means and tests
the battery under load.

- Single portable `.exe` (64-bit Windows), no installation, **no administrator rights**
- User interface in 13 European languages (automatic, switchable): Čeština, Dansk, Deutsch, English,
  Español, Français, Italiano, Nederlands, Norsk, Polski, Português, Suomi, Svenska
- Light and dark appearance (automatic, switchable)
- Command line mode with exit codes, text, JSON and HTML output for scripts and monitoring
- No network access, no background service
- 64-bit Windows 10 and 11

![BatteryCheck main window](docs/screenshots/main_en.png)

*Main window, dark appearance (serial numbers masked). The same window with the German user interface:
[main_de.png](docs/screenshots/main_de.png).*

## Features

### Rating
The battery health is the current full charge capacity as a percentage of the design capacity:

| Battery health | Rating |
|---|---|
| from 80% | Good condition |
| 60 to 79% | Noticeably aged |
| below 60% | Replacement recommended |

If a battery with many charge cycles still claims to be as good as new, BatteryCheck points out that
the value is implausible. A failed load test makes the rating worse, a passed one never makes it better.

### Values
Full charge and design capacity, charge cycles, charge level, state, time remaining, power, voltage,
temperature, manufacturer, model, serial number, chemistry and date of manufacture. The values are updated
every two seconds. What the battery does not report is shown as *not reported*. Notebooks with several
batteries are supported; an external UPS is ignored.

### Capacity history
Windows records the capacity over the whole life of the installation. BatteryCheck shows it as a chart;
move the mouse over it to see the value of a date. After a battery replacement recorded by Windows,
only the values of the new battery are shown.

### Load test
![Load test](docs/screenshots/loadtest_en.png)

*Failed load test with demo data, dark appearance.*

A battery can report good values and still collapse under load. The load test runs for 3, 5, 10 or 20 minutes:

1. Unplug the power supply (charge level at least 30%) and start the test.
2. BatteryCheck measures 20 seconds without load, then keeps all processor cores busy.
3. It rates the **voltage drop** under load and whether the **charge level drops faster** than the power
   consumption explains. It also estimates the run time under full load.

| | noticeable weakness | failed |
|---|---|---|
| Voltage drop when the load is switched on | from 7 to 18% | from 12 to 25% |
| Unexplained drop of the charge level | from 5 points and half of the explained drop | from 10 points and at least the explained drop |

The limit of the voltage drop depends on the load: the higher the additional power in relation to the design
capacity, the more even a healthy battery drops. The limit that applies is shown next to the measured value,
for example `4.0% (< 7.7%)`.

These limits are rules of thumb, not standardised values. The test ends by itself when the power supply is
connected or the charge level reaches 8%. An aborted test never counts as passed.

If the notebook **switches off during the test**, BatteryCheck reports this at the next start
(start it from the same folder).

> Save open documents before the test: a weak battery can switch the notebook off without warning.

### Report
*Save report...* writes a single HTML file with device, rating, all values, capacity history and load test.
Customer, name of the technician and a note are optional. The file can be printed or saved as PDF in any browser.

## Command line

```
BatteryCheck.exe                  start the program
BatteryCheck.exe /text            show the battery values as text
BatteryCheck.exe /json [file]     output the battery values as JSON
BatteryCheck.exe /report <file>   save the battery report as an HTML file

Options:
  /demo[:good|worn|bad|dual|none]   demo data instead of the real battery
  /lang:xx   language (cs, da, de, en, es, fi, fr, it, nb, nl, pl, pt, sv)
```

Exit code: `0` = good, `1` = noticeably aged, `2` = replacement recommended,
`3` = no battery or condition unknown, `4` = error.

BatteryCheck is a Windows (GUI) program. An interactive command prompt does not wait for it;
use `start /wait` to get the output and the exit code there. Batch files and PowerShell scripts can wait:

```bat
start "" /wait BatteryCheck.exe /json C:\Temp\battery.json
echo %ERRORLEVEL%
```

```powershell
$p = Start-Process .\BatteryCheck.exe -ArgumentList '/json','C:\Temp\battery.json' -Wait -PassThru
$p.ExitCode
```

## Limits

All values come from the electronics of the battery. Some notebooks report no charge cycles, no temperature
or an adjusted design capacity, and an old battery that has not been calibrated for a long time can report
wrong capacities. If the values and the behaviour do not match, trust the load test.

## Settings

Language, appearance, test duration and the name of the technician are saved in `BatteryCheck.ini` next to the
program (if that folder is writable, otherwise in `%LOCALAPPDATA%\BatteryCheck`). Delete the file to reset them.

```ini
[Settings]
Language=auto        ; auto or cs, da, de, en, es, fi, fr, it, nb, nl, pl, pt, sv
Theme=auto           ; auto, light or dark
TestMinutes=5        ; 3, 5, 10 or 20
```

## Building

### Visual Studio 2019/2022
```
cmake -B build -A x64
cmake --build build --config Release
```
Or open the folder in Visual Studio ("Open a local folder") and build the CMake target.

### MinGW-w64 (Linux or MSYS2)
```
./build_mingw.sh
```
Creates `out/x64/BatteryCheck.exe` (statically linked).

## License

GPL-3.0-or-later with additional terms under section 7 of the GPL:
attribution of the author (7(b)) and marking of modified versions (7(c)).
See [`LICENSE`](LICENSE) and [`NOTICE`](NOTICE) for the exact wording.

## Disclaimer / Haftungsausschluss

**EN:** This software is provided free of charge as a private, non-commercial
project, **without any warranty**. Use it at your own risk and keep backups.
Liability is limited to intent and gross negligence as far as the law allows;
mandatory statutory liability remains unaffected. Sections 15 to 17 of the GNU GPL v3 apply in addition.

**DE:** Diese Software wird unentgeltlich als privates, nicht-kommerzielles
Projekt bereitgestellt, **ohne Gewähr** für Fehlerfreiheit, Eignung für einen
bestimmten Zweck oder ununterbrochenen Betrieb. Die Nutzung erfolgt auf eigenes
Risiko; legen Sie vor dem Einsatz Datensicherungen an. Der Autor haftet nur für
Vorsatz und grobe Fahrlässigkeit (§§ 521, 523, 524 BGB); zwingende gesetzliche
Haftung bleibt unberührt. Ergänzend gelten die Abschnitte 15 bis 17 der GNU GPL v3.

## Contact

fixsomebits is a private, non-commercial hobby project.
Website: [www.fixsomebits.net](https://www.fixsomebits.net) · E-Mail: [info@fixsomebits.net](mailto:info@fixsomebits.net)

## Changelog

See [CHANGELOG.md](CHANGELOG.md).
