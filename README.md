# Switch homebrew apps

| Folder | App | What it does |
|---|---|---|
| `snake/` | Snake | The classic game |
| `speedtest/` | Speed Test | Ping, download and upload speed |
| `sysinfo/` | System Info | Battery, storage, firmware, network, uptime |
| `controller/` | Controller Tester | Live buttons and sticks, drift check |
| `storage/` | Storage Cleaner | Finds big and leftover install files to delete |
| `files/` | Files | Browse the SD card and read text/log files (read-only) |
| `timer/` | Timer | Clock, stopwatch and countdown timer with alarm |
| `calculator/` | Calculator | Touchscreen calculator |
| `notes/` | Notes | Quick notes, saved to /switch/notes/ |
| `common/` | - | Shared Switch-style interface used by every app |

Every push builds all apps on GitHub. Open the **Actions** tab, click the latest
run, and download the `*-nro` files under **Artifacts**. Copy the .nro files to
`/switch/` on your SD card.
