# mconv

Command-line wrapper around `ffmpeg` for media conversion.

## Requirements

* `ffmpeg` available in `$PATH`
* A C compiler (`gcc` or `clang`) to build from source

## Build

```sh
git clone https://github.com/Kunaiko/mconv.git
cd mconv
gcc -std=c99 -Wall -Wextra -O2 main.c -o mconv
```

## Usage

```sh
mconv [OPTIONS] <input> <output>
```

### Options

| Flag                      | Description |
| :---                      | :--- |
| `-h`, `--help`            | Show help and exit |
| `-n`, `--dry-run`         | Print the `ffmpeg` command without running it |
| `-f`, `--force`           | Force overwrite if output exists |
| `-s`, `--single-audio`    | Keep only the first audio track (default: keep all) |
| `-c`, `--copy`            | Copy streams without re-encoding |

### Examples

```sh
mconv input.mkv output.mp4
mconv track.wav track.flac
mconv -n input.webm output.mp4
```

## License

GNU GPLv3. See [LICENSE](LICENSE) for full terms.
