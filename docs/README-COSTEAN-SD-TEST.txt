Costean OS D1 1.0.0-costean.18  -- SD-card TEST (nothing is written to the miner's flash)

1. Format a card FAT32 (32 GB or less). Copy these 5 files to the ROOT of the card (no folder).
   To update from costean.17, replace only uramdisk.image.gz (and optionally this README).
2. Power the miner OFF, insert the card, power ON. Wait 3-4 minutes.
3. Open http://<miner IP>/  -- header subtitle is "VolcMiner D1 Mini Pre".
   Fixed in .18: The Schedule tab's "Save schedule & power settings" button
   now saves the schedule and power settings. If saving fails, the page shows
   an error. All costean.17 features remain. Existing settings are left as they
   are. Reload the web page if the old interface appears.

Roll back to costean.17: power off, put the costean.17 uramdisk.image.gz back on
the card, and power on.
Back to stock: power off, remove the card, power on -> stock firmware boots from flash.
