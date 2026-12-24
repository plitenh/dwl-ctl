#define _POSIX_C_SOURCE 200809L

#include "client.h"
#include "serialization.h"
#include "ocr_memory.h"

#include <curl/curl.h>
#include <json-c/json.h>

#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define DEFAULT_BASE_URL "http://127.0.0.1:30000/v1"
#define DEFAULT_MODEL "PaddleOCR-VL-1.6"
#define DEFAULT_OUTPUT "outputs/ocr_colors.json"

typedef struct {
    const char *base_url;
    const char *model;
    const char *image_url;
    const char *image_file;
    const char *output;
    const char *memory_dir;
    const char *feedback;
    const char *label_guess;
    const char *corrected_text;
    const char *task_id;
    int pid;
    int screen_width;
    int screen_height;
    int pid_set;
    int parse_sample;
    int image_url_set;
    int memory_enabled;
    int memory_dir_set;
} Options;

static void usage(FILE *stream, const char *program) {
    fprintf(stream,
            "Usage: %s [--base-url URL] [--model NAME] [--image-url URL] "
            "[--image-file PATH] [--output PATH] [--memory-dir DIR|--no-memory] "
            "[--feedback success|failure] [--label-guess NAME] "
            "[--corrected-text TEXT] [--task-id ID] [--pid PID] "
            "[--screen-width PX] [--screen-height PX] [--parse-sample]\n"
            "Send an image to a local OpenAI-compatible model endpoint and "
            "write normalized OCR/color JSON.\n",
            program);
}

static int parse_positive_int(const char *text, int *value) {
    if (!text || !text[0]) {
        return -1;
    }
    char *end = NULL;
    errno = 0;
    long parsed = strtol(text, &end, 10);
    if (errno || !end || *end || parsed <= 0 || parsed > INT_MAX) {
        return -1;
    }
    *value = (int)parsed;
    return 0;
}

static int parse_args(int argc, char **argv, Options *options) {
    *options = (Options){
        .base_url = DEFAULT_BASE_URL,
        .model = DEFAULT_MODEL,
        .image_url = NULL,
        .image_file = NULL,
        .output = DEFAULT_OUTPUT,
        .memory_dir = NULL,
        .feedback = NULL,
        .label_guess = NULL,
        .corrected_text = NULL,
        .task_id = NULL,
        .pid = 0,
        .screen_width = 2560,
        .screen_height = 1440,
        .pid_set = 0,
        .parse_sample = 0,
        .image_url_set = 0,
        .memory_enabled = 1,
        .memory_dir_set = 0,
    };
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            usage(stdout, argv[0]);
            return 1;
        }
        if (strcmp(argv[i], "--parse-sample") == 0) {
            options->parse_sample = 1;
            continue;
        }
        if (strcmp(argv[i], "--no-memory") == 0) {
            options->memory_enabled = 0;
            continue;
        }
        const char **target = NULL;
        if (strcmp(argv[i], "--base-url") == 0) {
            target = &options->base_url;
        } else if (strcmp(argv[i], "--model") == 0) {
            target = &options->model;
        } else if (strcmp(argv[i], "--image-url") == 0) {
            target = &options->image_url;
            options->image_url_set = 1;
        } else if (strcmp(argv[i], "--image-file") == 0) {
            target = &options->image_file;
        } else if (strcmp(argv[i], "--output") == 0) {
            target = &options->output;
        } else if (strcmp(argv[i], "--memory-dir") == 0) {
            target = &options->memory_dir;
            options->memory_dir_set = 1;
        } else if (strcmp(argv[i], "--feedback") == 0) {
            target = &options->feedback;
        } else if (strcmp(argv[i], "--label-guess") == 0) {
            target = &options->label_guess;
        } else if (strcmp(argv[i], "--corrected-text") == 0) {
            target = &options->corrected_text;
        } else if (strcmp(argv[i], "--task-id") == 0) {
            target = &options->task_id;
        } else if (strcmp(argv[i], "--pid") == 0) {
            if (++i >= argc ||
                parse_positive_int(argv[i], &options->pid) < 0) {
                fprintf(stderr, "--pid must be a positive integer\n");
                return -1;
            }
            options->pid_set = 1;
            continue;
        } else if (strcmp(argv[i], "--screen-width") == 0) {
            if (++i >= argc ||
                parse_positive_int(argv[i], &options->screen_width) < 0) {
                fprintf(stderr, "--screen-width must be a positive integer\n");
                return -1;
            }
            continue;
        } else if (strcmp(argv[i], "--screen-height") == 0) {
            if (++i >= argc ||
                parse_positive_int(argv[i], &options->screen_height) < 0) {
                fprintf(stderr, "--screen-height must be a positive integer\n");
                return -1;
            }
            continue;
        } else {
            fprintf(stderr, "unknown argument: %s\n", argv[i]);
            usage(stderr, argv[0]);
            return -1;
        }
        if (++i >= argc) {
            fprintf(stderr, "missing value for %s\n", argv[i - 1]);
            usage(stderr, argv[0]);
            return -1;
        }
        *target = argv[i];
    }
    if (options->image_file && options->image_url_set) {
        fprintf(stderr, "--image-file and --image-url cannot be used together\n");
        return -1;
    }
    if (!options->parse_sample && !options->image_file &&
        !options->image_url_set) {
        fprintf(stderr, "provide a pre-captured image with --image-file or --image-url\n");
        return -1;
    }
    if (options->feedback &&
        strcmp(options->feedback, "success") != 0 &&
        strcmp(options->feedback, "failure") != 0) {
        fprintf(stderr, "--feedback must be success or failure\n");
        return -1;
    }
    if ((options->label_guess || options->corrected_text) && !options->feedback) {
        fprintf(stderr, "--label-guess and --corrected-text require --feedback\n");
        return -1;
    }
    if (options->feedback && !options->memory_enabled) {
        fprintf(stderr, "--feedback cannot be stored when --no-memory is set\n");
        return -1;
    }
    if (options->memory_dir_set && !options->memory_enabled) {
        fprintf(stderr, "--memory-dir and --no-memory cannot be used together\n");
        return -1;
    }
    return 0;
}

static json_object *make_final_result(const char *model,
                                     const char *image_url,
                                     json_object *parsed,
                                     const Options *options) {
    json_object *result = json_object_new_object();
    json_object *screen_size = json_object_new_object();
    json_object *schema_version = NULL;
    json_object *coordinate_space = NULL;
    json_object *ocr_text = NULL;
    json_object *elements = NULL;
    json_object *colors = NULL;
    if (!result ||
        !screen_size ||
        !json_object_object_get_ex(parsed, "schema_version", &schema_version) ||
        !json_object_object_get_ex(parsed, "coordinate_space", &coordinate_space) ||
        !json_object_object_get_ex(parsed, "ocr_text", &ocr_text) ||
        !json_object_object_get_ex(parsed, "elements", &elements) ||
        !json_object_object_get_ex(parsed, "colors", &colors)) {
        if (result) json_object_put(result);
        if (screen_size) json_object_put(screen_size);
        return NULL;
    }
    json_object_object_add(screen_size, "width",
                           json_object_new_int(options->screen_width));
    json_object_object_add(screen_size, "height",
                           json_object_new_int(options->screen_height));
    json_object_object_add(result, "model", json_object_new_string(model));
    json_object_object_add(result, "image_url", json_object_new_string(image_url));
    json_object_object_add(result, "schema_version", json_object_get(schema_version));
    json_object_object_add(result, "coordinate_space",
                           json_object_get(coordinate_space));
    if (options->pid_set) {
        json_object_object_add(result, "pid", json_object_new_int(options->pid));
    } else {
        json_object_object_add(result, "pid", json_object_new_null());
    }
    json_object_object_add(result, "screen_size", screen_size);
    json_object_object_add(result, "ocr_text", json_object_get(ocr_text));
    json_object_object_add(result, "elements", json_object_get(elements));
    json_object_object_add(result, "colors", json_object_get(colors));
    return result;
}

static int make_parent_directories(const char *path) {
    char *copy = malloc(strlen(path) + 1u);
    if (!copy) {
        return -1;
    }
    strcpy(copy, path);
    char *slash = strrchr(copy, '/');
    if (!slash) {
        free(copy);
        return 0;
    }
    *slash = '\0';
    for (char *cursor = copy + (copy[0] == '/' ? 1 : 0);; cursor++) {
        if (*cursor != '/' && *cursor != '\0') {
            continue;
        }
        char saved = *cursor;
        *cursor = '\0';
        if (copy[0] != '\0' && mkdir(copy, 0775) != 0 && errno != EEXIST) {
            fprintf(stderr, "could not create output directory '%s': %s\n",
                    copy, strerror(errno));
            free(copy);
            return -1;
        }
        *cursor = saved;
        if (saved == '\0') {
            break;
        }
    }
    free(copy);
    return 0;
}

static int write_json(const char *path, json_object *result) {
    if (make_parent_directories(path) < 0) {
        return -1;
    }
    FILE *file = fopen(path, "wb");
    if (!file) {
        fprintf(stderr, "could not open output '%s': %s\n", path, strerror(errno));
        return -1;
    }
    const char *text = json_object_to_json_string_ext(
        result, JSON_C_TO_STRING_PRETTY | JSON_C_TO_STRING_SPACED);
    size_t len = text ? strlen(text) : 0;
    int failed = !text || fwrite(text, 1, len, file) != len;
    if (!failed && fputc('\n', file) == EOF) {
        failed = 1;
    }
    if (fclose(file) != 0) {
        failed = 1;
    }
    if (failed) {
        fprintf(stderr, "could not write output '%s'\n", path);
        return -1;
    }
    return 0;
}

static char *default_memory_directory(void) {
    const char *state_home = getenv("XDG_STATE_HOME");
    const char *home = getenv("HOME");
    const char *base = state_home && state_home[0] ? state_home : home;
    const char *suffix = state_home && state_home[0]
                             ? "/dwl-ctl"
                             : "/.local/state/dwl-ctl";
    if (!base || !base[0]) {
        return NULL;
    }
    size_t base_len = strlen(base);
    size_t suffix_len = strlen(suffix);
    if (base_len > SIZE_MAX - suffix_len - 1u) {
        return NULL;
    }
    char *path = malloc(base_len + suffix_len + 1u);
    if (!path) {
        return NULL;
    }
    memcpy(path, base, base_len);
    memcpy(path + base_len, suffix, suffix_len + 1u);
    return path;
}

static char *memory_model_key(const char *model) {
    static const char prefix[] = "ocr-result-v2:";
    size_t model_len = strlen(model);
    if (model_len > SIZE_MAX - sizeof(prefix)) {
        return NULL;
    }
    char *key = malloc(sizeof(prefix) + model_len);
    if (!key) {
        return NULL;
    }
    memcpy(key, prefix, sizeof(prefix) - 1u);
    memcpy(key + sizeof(prefix) - 1u, model, model_len + 1u);
    return key;
}

static void make_task_id(char *buffer, size_t buffer_len) {
    struct timespec now = {0};
    clock_gettime(CLOCK_REALTIME, &now);
    snprintf(buffer, buffer_len, "run-%ld-%ld-%ld",
             (long)getpid(), (long)now.tv_sec, now.tv_nsec);
}

static void report_learning(json_object *summary) {
    if (!summary) {
        return;
    }
    json_object *phase = NULL;
    json_object *candidates = NULL;
    const char *phase_name = "learning";
    size_t candidate_count = 0;
    if (json_object_object_get_ex(summary, "phase", &phase) &&
        json_object_is_type(phase, json_type_string)) {
        phase_name = json_object_get_string(phase);
    }
    if (json_object_object_get_ex(summary, "candidates", &candidates) &&
        json_object_is_type(candidates, json_type_array)) {
        candidate_count = json_object_array_length(candidates);
    }
    fprintf(stderr, "[learning] phase=%s candidates=%zu; candidates require review\n",
            phase_name, candidate_count);
    if (candidate_count) {
        fprintf(stderr, "%s\n", json_object_to_json_string_ext(
                                    summary, JSON_C_TO_STRING_PLAIN));
    }
}

int main(int argc, char **argv) {
    Options options;
    int parsed_args = parse_args(argc, argv, &options);
    if (parsed_args > 0) {
        return 0;
    }
    if (parsed_args < 0) {
        return 2;
    }

    char error[1024] = {0};
    json_object *parsed = NULL;
    json_object *result = NULL;
    json_object *learning_summary = NULL;
    const char *model = options.model;
    const char *image_url = options.image_file ? options.image_file : options.image_url;
    OcrBuffer image = {0};
    char mime_type[128] = "image/png";
    char *reply = NULL;
    char *owned_memory_dir = NULL;
    char *memory_key = NULL;
    const char *memory_dir = options.memory_dir;
    char image_sha256[65] = {0};
    char generated_task_id[128] = {0};
    OcrMemory memory = {0};
    int curl_initialized = 0;
    int memory_opened = 0;
    int memory_enabled = options.memory_enabled &&
                         (!options.parse_sample || options.memory_dir_set ||
                          options.feedback);
    int cache_hit = 0;
    int status = 1;
    const char *sample_reply =
        "{\"ocr_text\":\"Sign in\\nUsername\\nPassword\\nContinue\","
        "\"elements\":["
        "{\"text\":\"Sign in\",\"kind\":\"text\","
        "\"bbox_1000\":[420,160,590,205],\"confidence\":0.98},"
        "{\"text\":\"Username\",\"kind\":\"input\","
        "\"bbox_1000\":[300,330,700,390],\"confidence\":0.94},"
        "{\"text\":\"Password\",\"kind\":\"input\","
        "\"bbox_1000\":[300,430,700,490],\"confidence\":0.96},"
        "{\"text\":\"Continue\",\"kind\":\"button\","
        "\"bbox_1000\":[400,560,600,620],\"confidence\":0.97}],"
        "\"colors\":[{\"name\":\"blue\",\"hex\":\"#2468AC\","
        "\"rgb\":[36,104,172],\"count\":1}]}";

    if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) {
        fprintf(stderr, "could not initialize libcurl\n");
        goto done;
    }
    curl_initialized = 1;
    if (options.parse_sample) {
        model = "sample";
        image_url = "sample";
        if (memory_enabled &&
            ocr_memory_sha256((const unsigned char *)sample_reply,
                              strlen(sample_reply), image_sha256) < 0) {
            fprintf(stderr, "could not hash offline sample\n");
            goto done;
        }
    } else {
        int image_status = options.image_file
                               ? ocr_read_image_file(options.image_file, &image,
                                                     mime_type, sizeof(mime_type),
                                                     error, sizeof(error))
                               : ocr_http_get_image(options.image_url, &image,
                                                    mime_type, sizeof(mime_type),
                                                    error, sizeof(error));
        if (image_status < 0) {
            fprintf(stderr, "%s\n", error);
            goto done;
        }
        if (memory_enabled &&
            ocr_memory_sha256(image.data, image.len, image_sha256) < 0) {
            fprintf(stderr, "could not fingerprint image for OCR memory\n");
            goto done;
        }
    }

    if (memory_enabled) {
        memory_key = memory_model_key(model);
        if (!memory_key) {
            fprintf(stderr, "could not allocate OCR memory model key\n");
            goto done;
        }
        if (!memory_dir) {
            owned_memory_dir = default_memory_directory();
            memory_dir = owned_memory_dir;
        }
        if (!memory_dir || !memory_dir[0]) {
            fprintf(stderr,
                    "OCR memory needs HOME or XDG_STATE_HOME; pass --memory-dir "
                    "or use --no-memory\n");
            goto done;
        }
        if (ocr_memory_open(&memory, memory_dir, error, sizeof(error)) < 0) {
            fprintf(stderr, "%s\n", error);
            goto done;
        }
        memory_opened = 1;
        int cache_status = ocr_memory_get(&memory, image_sha256, memory_key, &parsed,
                                          error, sizeof(error));
        if (cache_status < 0) {
            fprintf(stderr, "%s\n", error);
            goto done;
        }
        cache_hit = cache_status == 1;
        fprintf(stderr, "[memory] OCR cache %s\n", cache_hit ? "hit" : "miss");
    }

    if (!parsed) {
        if (options.parse_sample) {
            if (ocr_parse_model_reply(sample_reply, &parsed, error, sizeof(error)) < 0) {
                fprintf(stderr, "OCR parse failed: %s\n", error);
                goto done;
            }
        } else {
            if (ocr_call_sglang(options.base_url, options.model, image.data, image.len,
                                mime_type, &reply, error, sizeof(error)) < 0) {
                fprintf(stderr, "%s\n", error);
                goto done;
            }
            if (ocr_parse_model_reply(reply, &parsed, error, sizeof(error)) < 0) {
                fprintf(stderr, "OCR response normalization failed: %s\n", error);
                goto done;
            }
        }
    }

    if (options.corrected_text) {
        json_object *corrected = NULL;
        if (ocr_parse_model_reply(options.corrected_text, &corrected,
                                  error, sizeof(error)) < 0) {
            fprintf(stderr, "corrected OCR text is invalid: %s\n", error);
            goto done;
        }
        json_object *corrected_ocr_text = NULL;
        if (!json_object_object_get_ex(corrected, "ocr_text",
                                       &corrected_ocr_text) ||
            !json_object_is_type(corrected_ocr_text, json_type_string)) {
            json_object_put(corrected);
            fprintf(stderr, "corrected OCR text did not normalize to a string\n");
            goto done;
        }
        json_object_object_add(parsed, "ocr_text",
                               json_object_get(corrected_ocr_text));
        json_object_put(corrected);
    }

    if (memory_opened) {
        if (options.feedback && strcmp(options.feedback, "failure") == 0 &&
            !options.corrected_text) {
            if (ocr_memory_invalidate(&memory, image_sha256, memory_key,
                                      error, sizeof(error)) < 0) {
                fprintf(stderr, "%s\n", error);
                goto done;
            }
        } else if (ocr_memory_put(&memory, image_sha256, memory_key, parsed,
                                  error, sizeof(error)) < 0) {
            fprintf(stderr, "%s\n", error);
            goto done;
        }
        if (options.feedback) {
            const char *task_id = options.task_id;
            if (!task_id) {
                make_task_id(generated_task_id, sizeof(generated_task_id));
                task_id = generated_task_id;
            }
            if (ocr_memory_record_feedback(&memory, image_sha256, memory_key, task_id,
                                           options.feedback, options.label_guess,
                                           options.corrected_text,
                                           error, sizeof(error)) < 0) {
                fprintf(stderr, "%s\n", error);
                goto done;
            }
            if (ocr_memory_learning_summary(&memory, &learning_summary,
                                            error, sizeof(error)) < 0) {
                fprintf(stderr, "%s\n", error);
                goto done;
            }
            report_learning(learning_summary);
        }
    }

    result = make_final_result(model, image_url, parsed, &options);
    if (!result) {
        fprintf(stderr, "could not assemble OCR output JSON\n");
        goto done;
    }

    if (write_json(options.output, result) == 0) {
        puts(json_object_to_json_string_ext(
            result, JSON_C_TO_STRING_PRETTY | JSON_C_TO_STRING_SPACED));
        status = 0;
    }
done:
    if (result) json_object_put(result);
    if (parsed) json_object_put(parsed);
    if (learning_summary) json_object_put(learning_summary);
    free(reply);
    free(memory_key);
    ocr_buffer_free(&image);
    if (memory_opened) ocr_memory_close(&memory);
    free(owned_memory_dir);
    if (curl_initialized) curl_global_cleanup();
    return status;
}
