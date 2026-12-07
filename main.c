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

#include <stdio.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <sys/wait.h>

typedef struct {
    const char *input_path;
    const char *output_path;
    bool dry_run;
    bool force;
    bool single_audio;
    bool copy;
} Config;

int parse_args(int argc, char **argv, Config *cfg);
int check_input_file(const Config *cfg);
static int run_ffmpeg(const Config *cfg);
static int print_dry_run(const Config *cfg);
static int print_help(void);

int main(int argc, char **argv)
{
    Config cfg = {0};

    int status = parse_args(argc, argv, &cfg);

    if(status == 0)
    {
        if(check_input_file(&cfg))  return 1;
        if(cfg.dry_run)             return print_dry_run(&cfg);
        if(!cfg.force && access(cfg.output_path, F_OK) == 0)
        {
            fprintf(stderr, "error: output '%s' already exists (use -f to overwrite it)\n", cfg.output_path);
            return 1;
        }
        return run_ffmpeg(&cfg);
    }
    if(status == 1) return 0;
    else return 1;
}

/**
 * parse_args - Parse CLI flags and positional paths into Config
 * @argc: Argument count from main
 * @argv: Argument vector from main
 * @cfg: Destination Config struct to populate
 *
 * returns 0 on sucess, 1 if help was shown, or 2 on invalid usage
 */
int parse_args(int argc, char **argv, Config *cfg)
{
    for(int i = 1; i < argc; i++)
    {
        if(strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0)                return print_help();
        else if(strcmp(argv[i], "-f") == 0 || strcmp(argv[i], "--force") == 0)          cfg->force = true;
        else if(strcmp(argv[i], "-n") == 0 || strcmp(argv[i], "--dry-run") == 0)        cfg->dry_run = true;
        else if(strcmp(argv[i], "-s") == 0 || strcmp(argv[i], "--single-audio") == 0)   cfg->single_audio = true;
        else if(strcmp(argv[i], "-c") == 0 || strcmp(argv[i], "--copy") == 0)           cfg->copy = true;
        else if(argv[i][0] == '-')
        {
            fprintf(stderr, "mconv: unknown option '%s'\n", argv[i]);
            fprintf(stderr, "Try 'mconv --help' for more information.\n");
            return 2;
        }
        else if(cfg->input_path == NULL)    cfg->input_path = argv[i];
        else if(cfg->output_path == NULL)   cfg->output_path = argv[i];
        else 
        {
            fprintf(stderr, "mconv: unexpected extra argument '%s'\n", argv[i]);
            return 2;
        }
    }

    if(cfg->input_path == NULL || cfg->output_path == NULL)
    {
        fprintf(stderr, "mconv: missing input or output path\n");
        return 2;
    }
    return 0;
}

/**
 * check_input_file - Verify that the input file exists and can be read
 * @cfg: Configuration struct holding input_path
 *
 * Returns 0 if the file opens for reading, or 1 on error
 */
int check_input_file(const Config *cfg)
{
    FILE *fp = fopen(cfg->input_path, "rb");

    if(!fp)
    {
        fprintf(stderr, "error: cannot open input '%s': %s\n", cfg->input_path, strerror(errno));
        return 1;
    }

    fclose(fp);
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

    if(pid_son == 0)
    {
        const char *argv[10];
        int i = 0;

        argv[i++] = "ffmpeg";
        if(cfg->force) argv[i++] = "-y";
        argv[i++] = "-i";
        argv[i++] = cfg->input_path;
        if(!cfg->single_audio)
        {
            argv[i++] = "-map";
            argv[i++] = "0:a";
        }
        if(cfg->copy)
        {
            argv[i++] = "-c";
            argv[i++] = "copy";
        }
        argv[i++] = cfg->output_path;
        argv[i] = NULL;
        execvp("ffmpeg", (char *const *)argv);
        perror("ffmpeg");
        _exit(127);
    } 
    else if(pid_son < 0)
    {
        perror("fork");
        return 1;
    }

    int status = 0;
    if(waitpid(pid_son, &status, 0) < 0)
    {
        perror("waitpid");
        return 1;
    }
    if(WIFEXITED(status)) return WEXITSTATUS(status);
    else return 1;
}

/**
 * print_dry_run - Print command to ffmpeg
 * @cfg: Configuration struct holding input/output paths and flags
 *
 * returns 0 on success
 */
static int print_dry_run(const Config *cfg)
{
    printf("ffmpeg");
    if(cfg->force)          printf(" -y");
    if(!cfg->single_audio)  printf(" -map 0:a");
    if(cfg->copy)           printf(" -c copy");
    printf(" -i %s %s\n", cfg->input_path, cfg->output_path);

    return 0;
}

/** 
 * print_help - Print usage & help message
 */
static int print_help(void)
{
    printf(
            "mconv - command-line wrapper around ffmpeg for media conversion.\n"
            "\n"
            "Usage:\n"
            "mconv [options] <path_input> <path_output>\n"
            "\n"
            "Options:\n"
            "  \033[1m-h, --help\033[0m\n     Show this help message and exit\n"
            "  \033[1m-n, --dry-run\033[0m\n     Dry run (show command without running ffmpeg)\n"
            "  \033[1m-f, --force\033[0m\n     Force overwrite if output exists\n"
            "  \033[1m-s, --single-audio\033[0m\n     Keep only the first audio track (default: keep all)\n"
            "  \033[1m-c, --copy\033[0m\n     Copy streams without re-encoding\n"
            "\n"
            "Examples:\n"
            "   mconv song.mp3 song.wav\n"
            "   mconv video.mp4 video.mkv\n"
          );
    return 1;
}
