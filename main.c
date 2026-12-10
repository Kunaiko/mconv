/*
 * mconv - A CLI wrapper around ffmpeg for media conversion
 * Copyright (C) 2026  Kunaiko
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

typedef struct {
    const char *input_path;
    const char *output_path;
    const char *video_codec;
    const char *audio_codec;
    bool dry_run;
    bool force;
    bool single_audio;
    bool copy;
} Config;

/**
 * is_option_like - Check whether a token looks like a CLI option flag
 * @s: Candidate argument string
 *
 * Returns true if @s is non-NULL and starts with '-' followed by at least
 * one character, or false otherwise.
 */
static bool is_option_like(const char *s)
{
    return s != NULL && s[0] == '-' && s[1] != '\0';
}

/**
 * has_option_value - Check whether a non-flag argument follows an option
 * @argc: Argument count from main
 * @argv: Argument vector from main
 * @idx: Index of the current option flag in @argv
 *
 * Returns true if a subsequent argument exists and does not look like an
 * option flag, or false otherwise.
 */
static bool has_option_value(int argc, char **argv, int idx)
{
    return idx + 1 < argc && !is_option_like(argv[idx + 1]);
}

/**
 * parse_opt_values - Validate and consume a value argument for an option
 * @argc: Argument count from main
 * @argv: Argument vector from main
 * @idx: Pointer to current option index in @argv (advanced on success)
 * @dest: Destination pointer updated with the parsed option value
 *
 * Returns 0 on success, or -1 if the argument is missing or looks like a flag.
 */
static int parse_opt_values(int argc, char **argv, int *idx, const char **dest)
{
    if (*idx + 1 >= argc) {
        fprintf(stderr, "Error, %s requires an argument\n", argv[*idx]);
        return -1;
    }
    if (!has_option_value(argc, argv, *idx)) {
        fprintf(stderr, "Error, %s missing value (got '%s')\n", argv[*idx], argv[*idx + 1]);
        return -1;
    }
    *dest = argv[++(*idx)];
    return 0;
}

/**
 * print_help - Print usage & help message
 *
 * returns 0 on success
 */
static int print_help(void)
{
    printf("mconv - command-line wrapper around ffmpeg for media conversion.\n"
           "\n"
           "Usage:\n"
           "mconv [options] <path_input> <path_output>\n"
           "\n"
           "Options:\n"
           "  \033[1m-h, --help\033[0m\n     Show this help message and exit\n"
           "  \033[1m-n, --dry-run\033[0m\n     Dry run (show command without running ffmpeg)\n"
           "  \033[1m-f, --force\033[0m\n     Force overwrite if output exists\n"
           "  \033[1m-s, --single-audio\033[0m\n     Keep only the first audio track (default: "
           "keep all)\n"
           "  \033[1m-c, --copy\033[0m\n     Copy streams without re-encoding\n"
           "  \033[1m-v, --video_codec\033[0m\n     Select video codec\n"
           "  \033[1m-a, --audio_codec\033[0m\n     Select audio codec\n"
           "\n"
           "Examples:\n"
           "   mconv song.mp3 song.wav\n"
           "   mconv video.mp4 video.mkv\n"
           "   mconv -v av1_nvenc video.mp4 video.mkv\n");
    return 0;
}

/**
 * parse_args - Parse CLI flags and positional paths into Config
 * @argc: Argument count from main
 * @argv: Argument vector from main
 * @cfg: Destination Config struct to populate
 *
 * returns 0 on sucess, 1 if help was shown, or -1 on invalid usage
 */
static int parse_args(int argc, char **argv, Config *cfg)
{
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            if (print_help() != 0) {
                return -1;
            }
            return 1;
        } else if (strcmp(argv[i], "-f") == 0 || strcmp(argv[i], "--force") == 0) {
            cfg->force = true;
        } else if (strcmp(argv[i], "-n") == 0 || strcmp(argv[i], "--dry-run") == 0) {
            cfg->dry_run = true;
        } else if (strcmp(argv[i], "-s") == 0 || strcmp(argv[i], "--single-audio") == 0) {
            cfg->single_audio = true;
        } else if (strcmp(argv[i], "-c") == 0 || strcmp(argv[i], "--copy") == 0) {
            cfg->copy = true;
        } else if (strcmp(argv[i], "-v") == 0 || strcmp(argv[i], "--video_codec") == 0) {
            if (parse_opt_values(argc, argv, &i, &cfg->video_codec) != 0) {
                return -1;
            }
        } else if (strcmp(argv[i], "-a") == 0 || strcmp(argv[i], "--audio_codec") == 0) {
            if (parse_opt_values(argc, argv, &i, &cfg->audio_codec) != 0) {
                return -1;
            }
        } else if (argv[i][0] == '-') {
            fprintf(stderr, "mconv: unknown option '%s'\n", argv[i]);
            fprintf(stderr, "Try 'mconv --help' for more information.\n");
            return -1;
        } else if (argv[i][0] == '\0') {
            fprintf(stderr, "mconv: empty path argument is not allowed\n");
            return -1;
        } else if (cfg->input_path == NULL) {
            cfg->input_path = argv[i];
        } else if (cfg->output_path == NULL) {
            cfg->output_path = argv[i];
        } else {
            fprintf(stderr, "mconv: unexpected extra argument '%s'\n", argv[i]);
            return -1;
        }
    }

    if (cfg->input_path == NULL || cfg->output_path == NULL) {
        fprintf(stderr, "mconv: missing input or output path\n");
        return -1;
    }
    return 0;
}

/**
 * check_input_file - Verify that the input file exists and can be read
 * @cfg: Configuration struct holding input_path
 *
 * Returns 0 if the file opens for reading, or -1 on error
 */
static int check_input_file(const Config *cfg)
{
    FILE *fp = fopen(cfg->input_path, "rb");

    if (!fp) {
        fprintf(stderr, "error: cannot open input '%s': %s\n", cfg->input_path, strerror(errno));
        return -1;
    }

    fclose(fp);
    return 0;
}

/**
 * push_arg - Append an argument to argv if room remains for it and trailing NULL
 * @argv: Argument array being populated
 * @cap: Total capacity of @argv in elements
 * @i: In/out current write index into @argv
 * @arg: Argument string pointer to append
 *
 * Returns 0 on success, or -1 on capacity overflow or if realloc fails.
 */
static int push_arg(const char ***argv, size_t *cap, size_t *i, const char *arg)
{
    if (*i + 2 > *cap) {
        if (*cap > SIZE_MAX / 2) {
            fprintf(stderr, "error: argument list capacity overflow\n");
            free(*argv);
            *argv = NULL;
            return -1;
        }
        size_t new_cap = *cap * 2;
        const char **tmp = realloc(*argv, new_cap * sizeof(*tmp));
        if (tmp == NULL) {
            perror("realloc");
            free(*argv);
            *argv = NULL;
            return -1;
        }
        *argv = tmp;
        *cap = new_cap;
    }

    (*argv)[*i] = arg;
    (*i)++;
    (*argv)[*i] = NULL;
    return 0;
}

/**
 * append_codec_args - Append stream copy or video/audio codec flags to argv
 * @argv: Pointer to the argument array being populated
 * @cap: Total capacity of *@argv in elements
 * @i: In/out current write index into *@argv
 * @cfg: Configuration struct holding copy mode and codec settings
 *
 * Returns 0 on success, or -1 if appending an argument fails.
 */
static int append_codec_args(const char ***argv, size_t *cap, size_t *i, const Config *cfg)
{
    if (cfg->copy) {
        if (push_arg(argv, cap, i, "-c") != 0)
            return -1;
        if (push_arg(argv, cap, i, "copy") != 0)
            return -1;
    } else {
        if (cfg->video_codec != NULL) {
            if (push_arg(argv, cap, i, "-c:v") != 0)
                return -1;
            if (push_arg(argv, cap, i, cfg->video_codec) != 0)
                return -1;
        }
        if (cfg->audio_codec != NULL) {
            if (push_arg(argv, cap, i, "-c:a") != 0)
                return -1;
            if (push_arg(argv, cap, i, cfg->audio_codec) != 0)
                return -1;
        }
    }
    return 0;
}

/**
 * append_stream_mapping - Append optional video and audio stream map flags
 * @argv: Pointer to the argument array being populated
 * @cap: Total capacity of *@argv in elements
 * @i: In/out current write index into *@argv
 * @cfg: Configuration struct holding conversion options
 *
 * Returns 0 on success, or -1 if appending an argument fails.
 */
static int append_stream_mapping(const char ***argv, size_t *cap, size_t *i, const Config *cfg)
{
    if (!cfg->single_audio) {
        if (push_arg(argv, cap, i, "-map") != 0)
            return -1;
        if (push_arg(argv, cap, i, "0:v?") != 0)
            return -1;
        if (push_arg(argv, cap, i, "-map") != 0)
            return -1;
        if (push_arg(argv, cap, i, "0:a?") != 0)
            return -1;
        return 0;
    }
    return 0;
}

/**
 * build_ffmpeg_argv - Populate the NULL-terminated argument vector for ffmpeg
 * @argv: Output array of argument strings to fill
 * @cap: Maximum number of elements @argv can hold (including trailing NULL)
 * @cfg: Configuration struct holding input/output paths and flags
 *
 * Returns 0 on success, or -1 if arguments are invalid or @argv is too small.
 */
static int build_ffmpeg_argv(const char ***argv, size_t *cap, const Config *cfg)
{
    size_t i = 0;

    if (argv == NULL || *argv == NULL || cfg == NULL || *cap < 2)
        return -1;

    if (push_arg(argv, cap, &i, "ffmpeg") != 0)
        return -1;
    if (cfg->force && push_arg(argv, cap, &i, "-y") != 0)
        return -1;
    if (push_arg(argv, cap, &i, "-i") != 0)
        return -1;
    if (push_arg(argv, cap, &i, cfg->input_path) != 0)
        return -1;
    if (append_stream_mapping(argv, cap, &i, cfg) != 0)
        return -1;
    if (append_codec_args(argv, cap, &i, cfg) != 0)
        return -1;
    if (push_arg(argv, cap, &i, cfg->output_path) != 0)
        return -1;
    (*argv)[i] = NULL;

    return 0;
}

/**
 * run_ffmpeg - Spawn a child process to run ffmpeg with configured flags
 * @cfg: Configuration struct holding input/output paths and flags
 *
 * Returns 0 on success, the ffmpeg exit code if it exits normally,
 * or 1 on fork/waitpid error, signal termination, or 127 if exec fails.
 */
static int run_ffmpeg(const Config *cfg)
{
    pid_t pid_son = fork();

    if (pid_son == 0) {
        size_t cap = 2;
        const char **argv = malloc(cap * sizeof(*argv));
        if (argv == NULL) {
            perror("malloc");
            _exit(1);
        }
        if (build_ffmpeg_argv(&argv, &cap, cfg) != 0) {
            fprintf(stderr, "error: failed to build ffmpeg arguments\n");
            _exit(1);
        }
        execvp("ffmpeg", (char *const *)argv);
        perror("ffmpeg");
        _exit(127);
    } else if (pid_son < 0) {
        perror("fork");
        return 1;
    }

    int status = 0;
    if (waitpid(pid_son, &status, 0) < 0) {
        perror("waitpid");
        return 1;
    }
    if (WIFEXITED(status))
        return WEXITSTATUS(status);
    else
        return 1;
}

/**
 * print_dry_run - Print command to ffmpeg
 * @cfg: Configuration struct holding input/output paths and flags
 *
 * Returns 0 on success or 1 on allocation or argument building error.
 */
static int print_dry_run(const Config *cfg)
{
    size_t cap = 2;
    const char **argv = malloc(cap * sizeof(*argv));
    if (argv == NULL) {
        perror("malloc");
        return 1;
    }
    if (build_ffmpeg_argv(&argv, &cap, cfg) != 0) {
        fprintf(stderr, "error: failed to build ffmpeg arguments\n");
        free(argv);
        return 1;
    }

    if (argv[0] != NULL) {
        printf("%s", argv[0]);
        for (int i = 1; argv[i] != NULL; i++) {
            putchar(' ');
            printf("%s", argv[i]);
        }
    }
    putchar('\n');

    free(argv);
    return 0;
}

int main(int argc, char **argv)
{
    Config cfg = {0};

    int status = parse_args(argc, argv, &cfg);

    if (status == 0) {
        if (check_input_file(&cfg))
            return 1;
        if (cfg.dry_run)
            return print_dry_run(&cfg);
        if (!cfg.force && access(cfg.output_path, F_OK) == 0) {
            fprintf(stderr, "error: output '%s' already exists (use -f to overwrite it)\n",
                    cfg.output_path);
            return 1;
        }
        return run_ffmpeg(&cfg);
    }
    if (status == 1)
        return 0;

    return 1;
}
