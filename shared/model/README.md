# Speech model

This folder holds the model files. Make `whistle_d4.cact` from the original
download, or copy it from `backup`. Files directly in this folder are ignored by
git; the one in `backup` is part of the repository.

| File | Size | Use |
|---|---|---|
| `whistle.cact` | 16.9 MB | original, only needed for trimming |
| `whistle_d4.cact` | 14,515,887 bytes | trimmed to 4 decoder layers, **flashed to the board at `0x210000`** |
| `backup/whistle_d4.cact` | 14,515,887 bytes | copy of the trimmed file this project was tested with, in case the original is no longer available or has changed |

**Steps:** [download and trim, or use the backup](../../01_stt_standalone/README.md#step-4-download-and-trim-the-speech-model-once-per-pc),
then [flash it](../../01_stt_standalone/README.md#step-8-flash-the-speech-model-once-per-board).
Packages 01, 03 and 04 use the same file.

To check your trimmed file, run this in the project folder:

```powershell
(Get-FileHash shared\model\whistle_d4.cact).Hash
```

Expected for the backup, and for a file trimmed from the December 2026 original (it
differs if the original is updated):

```
E2CCBE2D342A8438EC9A7610809AD095ACDBCC359B959202FE18DC4FEF66DBB1
```
