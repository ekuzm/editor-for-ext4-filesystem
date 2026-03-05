# ext4tool

`ext4tool` is a coursework project for topic #8: analyzer and safe metadata editor for ext4 images.

## Features

- Open ext4 image files in read-only (default) or write mode.
- Parse and show primary superblock, backup superblock candidates, group descriptors, and inode data.
- Directory navigation and search:
  - by absolute path,
  - by inode,
  - by name.
- Safe editing workflow:
  - explicit write mode,
  - backup copy before each edit,
  - post-write verification.
- `ncurses` TUI as the main interface.

## Build

```bash
make
```

Binary path: `build/ext4tool`

## Run

```bash
./build/ext4tool --image /path/to/image.img --readonly
./build/ext4tool --image /path/to/image.img --write
```

## TUI keys

- `h` help
- `s` superblock view
- `b` backup superblock scan
- `g` group descriptor by index
- `i` inode by number
- `l` list directory (`/path` or `inode:N`)
- `p` find inode by absolute path
- `f` find path by inode
- `n` find by name
- `e` edit metadata (`super` or `inode`)
- `q` quit

## Notes and safety

- Use ext4 image files only (not mounted live partitions).
- Write operations are blocked in readonly mode.
- Unknown ext4 incompat feature bits force readonly mode.
- On each edit in write mode, the tool creates `<image>.<timestamp>.bak`.
