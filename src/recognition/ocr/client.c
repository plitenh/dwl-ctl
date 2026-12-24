#include "client.h"

#include <curl/curl.h>
#include <json-c/json.h>

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define OCR_MAX_IMAGE_BYTES (64u * 1024u * 1024u)
#define OCR_MAX_RESPONSE_BYTES (16u * 1024u * 1024u)

typedef struct {
    unsigned char *data;
    size_t len;
    size_t cap;
    size_t limit;
} CurlBuffer;

static void set_err(char *errbuf, size_t errlen, const char *message) {
    if (errbuf && errlen) {
        snprintf(errbuf, errlen, "%s", message ? message : "unknown error");
    }
}

static int curl_buffer_append(CurlBuffer *buffer, const void *data, size_t len) {
    if (len > buffer->limit - buffer->len) {
        return -1;
    }
    if (buffer->len + len + 1u < buffer->len) {
        return -1;
    }
    size_t required = buffer->len + len + 1u;
    if (required > buffer->cap) {
        size_t next = buffer->cap ? buffer->cap : 4096u;
        while (next < required) {
            if (next > SIZE_MAX / 2u) {
                next = required;
                break;
            }
            next *= 2u;
        }
        if (next > buffer->limit + 1u) {
            next = buffer->limit + 1u;
        }
        unsigned char *grown = realloc(buffer->data, next);
        if (!grown) {
            return -1;
        }
        buffer->data = grown;
        buffer->cap = next;
    }
    memcpy(buffer->data + buffer->len, data, len);
    buffer->len += len;
    buffer->data[buffer->len] = '\0';
    return 0;
}

static size_t ocr_curl_write_callback(char *data, size_t size, size_t nmemb, void *userdata) {
    CurlBuffer *buffer = userdata;
    if (size != 0 && nmemb > SIZE_MAX / size) {
        return 0;
    }
    size_t len = size * nmemb;
    return curl_buffer_append(buffer, data, len) == 0 ? len : 0;
}

static int copy_curl_mime(CURL *curl, char *mime_type, size_t mime_type_len) {
    if (!mime_type || mime_type_len == 0) {
        return 0;
    }
    mime_type[0] = '\0';
    char *content_type = NULL;
    if (curl_easy_getinfo(curl, CURLINFO_CONTENT_TYPE, &content_type) == CURLE_OK &&
        content_type && strncmp(content_type, "image/", 6) == 0) {
        snprintf(mime_type, mime_type_len, "%s", content_type);
    }
    if (mime_type[0] == '\0') {
        snprintf(mime_type, mime_type_len, "%s", "image/png");
    }
    return 0;
}

void ocr_buffer_free(OcrBuffer *buffer) {
    if (!buffer) {
        return;
    }
    free(buffer->data);
    buffer->data = NULL;
    buffer->len = 0;
}

static int path_has_extension(const char *path, const char *extension) {
    const char *dot = strrchr(path, '.');
    if (!dot) {
        return 0;
    }
    dot++;
    while (*dot && *extension) {
        if (tolower((unsigned char)*dot) != tolower((unsigned char)*extension)) {
            return 0;
        }
        dot++;
        extension++;
    }
    return *dot == '\0' && *extension == '\0';
}

static void mime_from_path(const char *path, char *mime_type, size_t mime_type_len) {
    const char *mime = "image/png";
    if (path_has_extension(path, "jpg") || path_has_extension(path, "jpeg")) {
        mime = "image/jpeg";
    } else if (path_has_extension(path, "webp")) {
        mime = "image/webp";
    } else if (path_has_extension(path, "gif")) {
        mime = "image/gif";
    } else if (path_has_extension(path, "bmp")) {
        mime = "image/bmp";
    }
    if (mime_type && mime_type_len) {
        snprintf(mime_type, mime_type_len, "%s", mime);
    }
}

int ocr_read_image_file(const char *path,
                        OcrBuffer *image,
                        char *mime_type,
                        size_t mime_type_len,
                        char *errbuf,
                        size_t errlen) {
    if (!path || !path[0] || !image) {
        set_err(errbuf, errlen, "image path and output buffer are required");
        return -1;
    }
    image->data = NULL;
    image->len = 0;
    FILE *file = fopen(path, "rb");
    if (!file) {
        char message[512];
        snprintf(message, sizeof(message), "could not open image '%s'", path);
        set_err(errbuf, errlen, message);
        return -1;
    }

    CurlBuffer contents = {.limit = OCR_MAX_IMAGE_BYTES};
    unsigned char chunk[16384];
    size_t count = 0;
    int failed = 0;
    while ((count = fread(chunk, 1, sizeof(chunk), file)) > 0) {
        if (curl_buffer_append(&contents, chunk, count) < 0) {
            failed = 1;
            break;
        }
    }
    if (ferror(file)) {
        failed = 1;
    }
    if (fclose(file) != 0) {
        failed = 1;
    }
    if (failed || contents.len == 0) {
        int empty = contents.len == 0 && !failed;
        free(contents.data);
        set_err(errbuf, errlen, empty ? "image file is empty" : "could not read image file");
        return -1;
    }
    image->data = contents.data;
    image->len = contents.len;
    mime_from_path(path, mime_type, mime_type_len);
    return 0;
}

int ocr_http_get_image(const char *url,
                       OcrBuffer *image,
                       char *mime_type,
                       size_t mime_type_len,
                       char *errbuf,
                       size_t errlen) {
    if (!url || !url[0] || !image) {
        set_err(errbuf, errlen, "image URL and output buffer are required");
        return -1;
    }
    image->data = NULL;
    image->len = 0;

    CurlBuffer response = {.limit = OCR_MAX_IMAGE_BYTES};
    CURL *curl = curl_easy_init();
    if (!curl) {
        set_err(errbuf, errlen, "could not initialize libcurl");
        return -1;
    }

    char curl_error[CURL_ERROR_SIZE] = {0};
    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 8L);
    curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 30L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 120L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "dwl-ctl/1.0");
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, curl_error);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, ocr_curl_write_callback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);

    CURLcode code = curl_easy_perform(curl);
    if (code != CURLE_OK) {
        char message[512];
        snprintf(message,
                 sizeof(message),
                 "image download failed: %s",
                 curl_error[0] ? curl_error : curl_easy_strerror(code));
        set_err(errbuf, errlen, message);
        free(response.data);
        curl_easy_cleanup(curl);
        return -1;
    }

    copy_curl_mime(curl, mime_type, mime_type_len);
    curl_easy_cleanup(curl);
    image->data = response.data;
    image->len = response.len;
    if (image->len == 0) {
        ocr_buffer_free(image);
        set_err(errbuf, errlen, "image download returned an empty body");
        return -1;
    }
    return 0;
}

static char *base64_encode(const unsigned char *input, size_t input_len) {
    static const char alphabet[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    if (input_len > (SIZE_MAX - 1u) / 4u * 3u) {
        return NULL;
    }
    size_t output_len = ((input_len + 2u) / 3u) * 4u;
    char *output = malloc(output_len + 1u);
    if (!output) {
        return NULL;
    }

    size_t in = 0;
    size_t out = 0;
    while (in + 3u <= input_len) {
        uint32_t value = ((uint32_t)input[in] << 16u) |
                         ((uint32_t)input[in + 1u] << 8u) |
                         (uint32_t)input[in + 2u];
        output[out++] = alphabet[(value >> 18u) & 0x3fu];
        output[out++] = alphabet[(value >> 12u) & 0x3fu];
        output[out++] = alphabet[(value >> 6u) & 0x3fu];
        output[out++] = alphabet[value & 0x3fu];
        in += 3u;
    }
    if (in < input_len) {
        uint32_t value = (uint32_t)input[in] << 16u;
        output[out++] = alphabet[(value >> 18u) & 0x3fu];
        if (in + 1u < input_len) {
            value |= (uint32_t)input[in + 1u] << 8u;
            output[out++] = alphabet[(value >> 12u) & 0x3fu];
            output[out++] = alphabet[(value >> 6u) & 0x3fu];
            output[out++] = '=';
        } else {
            output[out++] = alphabet[(value >> 12u) & 0x3fu];
            output[out++] = '=';
            output[out++] = '=';
        }
    }
    output[out] = '\0';
    return output;
}

static char *make_data_url(const unsigned char *image,
                           size_t image_len,
                           const char *mime_type) {
    const char *mime = mime_type && strncmp(mime_type, "image/", 6) == 0
                           ? mime_type
                           : "image/png";
    char *encoded = base64_encode(image, image_len);
    if (!encoded) {
        return NULL;
    }
    size_t prefix_len = strlen("data:") + strlen(mime) + strlen(";base64,");
    size_t encoded_len = strlen(encoded);
    if (prefix_len > SIZE_MAX - encoded_len - 1u) {
        free(encoded);
        return NULL;
    }
    char *data_url = malloc(prefix_len + encoded_len + 1u);
    if (!data_url) {
        free(encoded);
        return NULL;
    }
    snprintf(data_url, prefix_len + 1u, "data:%s;base64,", mime);
    memcpy(data_url + prefix_len, encoded, encoded_len + 1u);
    free(encoded);
    return data_url;
}

static char *make_completion_url(const char *base_url) {
    size_t len = strlen(base_url);
    while (len > 0 && base_url[len - 1u] == '/') {
        len--;
    }
    static const char suffix[] = "/chat/completions";
    if (len > SIZE_MAX - sizeof(suffix)) {
        return NULL;
    }
    char *url = malloc(len + sizeof(suffix));
    if (!url) {
        return NULL;
    }
    memcpy(url, base_url, len);
    memcpy(url + len, suffix, sizeof(suffix));
    return url;
}

static json_object *make_request(const char *model,
                                 const char *data_url) {
    json_object *root = json_object_new_object();
    json_object *messages = json_object_new_array();
    json_object *system_message = json_object_new_object();
    json_object *user_message = json_object_new_object();
    json_object *content = json_object_new_array();
    json_object *text_item = json_object_new_object();
    json_object *image_item = json_object_new_object();
    json_object *image_url = json_object_new_object();

    if (!root || !messages || !system_message || !user_message || !content ||
        !text_item || !image_item || !image_url) {
        if (root) json_object_put(root);
        if (messages) json_object_put(messages);
        if (system_message) json_object_put(system_message);
        if (user_message) json_object_put(user_message);
        if (content) json_object_put(content);
        if (text_item) json_object_put(text_item);
        if (image_item) json_object_put(image_item);
        if (image_url) json_object_put(image_url);
        return NULL;
    }

    json_object_object_add(root, "model", json_object_new_string(model));
    json_object_object_add(root, "temperature", json_object_new_int(0));
    json_object_object_add(root, "max_tokens", json_object_new_int(8192));

    json_object_object_add(system_message, "role", json_object_new_string("system"));
    json_object_object_add(
        system_message, "content",
        json_object_new_string(
            "You are an OCR and visual UI recognition engine. Read all visible text "
            "and identify visible interface elements that can be targeted. Return "
            "one valid JSON object only, without Markdown. Use exactly this shape: "
            "{\"ocr_text\":\"all recognized text in reading order\","
            "\"elements\":[{\"text\":\"visible label\","
            "\"kind\":\"text|button|input|link|icon|other\","
            "\"bbox_1000\":[x1,y1,x2,y2],\"confidence\":0.0}],"
            "\"colors\":[]}. Coordinates are integers normalized to 0..1000 "
            "relative to the full image, with origin at the top-left and exclusive "
            "right/bottom edges. Include a separate element for each distinct "
            "readable or actionable region. Every element must have a non-empty "
            "positive-size bbox_1000. confidence is optional and must be 0..1. "
            "Do not infer process IDs, hidden state, or off-screen content. "
            "If nothing is readable, return empty ocr_text and elements."));
    json_object_array_add(messages, system_message);

    json_object_object_add(text_item, "type", json_object_new_string("text"));
    json_object_object_add(
        text_item, "text",
        json_object_new_string(
            "Transcribe visible text and localize visible text or UI elements. "
            "Return the required structured JSON."));
    json_object_array_add(content, text_item);

    json_object_object_add(image_url, "url", json_object_new_string(data_url));
    json_object_object_add(image_item, "type", json_object_new_string("image_url"));
    json_object_object_add(image_item, "image_url", image_url);
    json_object_array_add(content, image_item);
    json_object_object_add(user_message, "role", json_object_new_string("user"));
    json_object_object_add(user_message, "content", content);
    json_object_array_add(messages, user_message);
    json_object_object_add(root, "messages", messages);
    return root;
}

static int append_text_content(json_object *content, CurlBuffer *text) {
    if (json_object_is_type(content, json_type_string)) {
        const char *value = json_object_get_string(content);
        return curl_buffer_append(text, value, strlen(value));
    }
    if (!json_object_is_type(content, json_type_array)) {
        return -1;
    }
    size_t count = json_object_array_length(content);
    for (size_t i = 0; i < count; i++) {
        json_object *item = json_object_array_get_idx(content, i);
        json_object *type = NULL;
        json_object *value = NULL;
        if (json_object_is_type(item, json_type_object) &&
            json_object_object_get_ex(item, "type", &type) &&
            json_object_object_get_ex(item, "text", &value) &&
            json_object_is_type(value, json_type_string) &&
            json_object_is_type(type, json_type_string) &&
            strcmp(json_object_get_string(type), "text") == 0) {
            if (curl_buffer_append(text, json_object_get_string(value),
                                   strlen(json_object_get_string(value))) < 0) {
                return -1;
            }
        }
    }
    return text->len > 0 ? 0 : -1;
}

static int extract_reply(const unsigned char *response,
                         size_t response_len,
                         char **reply,
                         char *errbuf,
                         size_t errlen) {
    json_tokener *tokener = json_tokener_new();
    if (!tokener) {
        set_err(errbuf, errlen, "out of memory parsing model response");
        return -1;
    }
    json_object *root = json_tokener_parse_ex(tokener, (const char *)response,
                                              (int)response_len);
    enum json_tokener_error parse_error = json_tokener_get_error(tokener);
    json_tokener_free(tokener);
    if (!root || parse_error != json_tokener_success) {
        if (root) json_object_put(root);
        set_err(errbuf, errlen, "SGLang returned invalid JSON");
        return -1;
    }

    json_object *choices = NULL;
    json_object *choice = NULL;
    json_object *message = NULL;
    json_object *content = NULL;
    if (!json_object_object_get_ex(root, "choices", &choices) ||
        !json_object_is_type(choices, json_type_array) ||
        json_object_array_length(choices) == 0 ||
        !(choice = json_object_array_get_idx(choices, 0)) ||
        !json_object_object_get_ex(choice, "message", &message) ||
        !json_object_object_get_ex(message, "content", &content)) {
        json_object_put(root);
        set_err(errbuf, errlen, "SGLang response has no choices[0].message.content");
        return -1;
    }

    CurlBuffer text = {.limit = OCR_MAX_RESPONSE_BYTES};
    if (append_text_content(content, &text) < 0) {
        free(text.data);
        json_object_put(root);
        set_err(errbuf, errlen, "SGLang message content is not text");
        return -1;
    }
    json_object_put(root);
    *reply = (char *)text.data;
    return 0;
}

int ocr_call_sglang(const char *base_url,
                    const char *model,
                    const unsigned char *image,
                    size_t image_len,
                    const char *mime_type,
                    char **reply,
                    char *errbuf,
                    size_t errlen) {
    if (!base_url || !base_url[0] || !model || !model[0] ||
        !image || image_len == 0 || !reply) {
        set_err(errbuf, errlen, "base URL, model, image, and reply output are required");
        return -1;
    }
    *reply = NULL;

    char *data_url = make_data_url(image, image_len, mime_type);
    char *url = make_completion_url(base_url);
    if (!data_url || !url) {
        free(data_url);
        free(url);
        set_err(errbuf, errlen, "out of memory preparing SGLang request");
        return -1;
    }
    json_object *payload = make_request(model, data_url);
    free(data_url);
    if (!payload) {
        free(url);
        set_err(errbuf, errlen, "out of memory building SGLang request");
        return -1;
    }
    const char *payload_text = json_object_to_json_string_ext(payload, JSON_C_TO_STRING_PLAIN);
    if (!payload_text) {
        json_object_put(payload);
        free(url);
        set_err(errbuf, errlen, "could not serialize SGLang request");
        return -1;
    }

    struct curl_slist *headers = NULL;
    headers = curl_slist_append(headers, "Content-Type: application/json");
    CURL *curl = curl_easy_init();
    if (!headers || !curl) {
        if (headers) curl_slist_free_all(headers);
        if (curl) curl_easy_cleanup(curl);
        json_object_put(payload);
        free(url);
        set_err(errbuf, errlen, "could not initialize SGLang HTTP request");
        return -1;
    }

    CurlBuffer response = {.limit = OCR_MAX_RESPONSE_BYTES};
    char curl_error[CURL_ERROR_SIZE] = {0};
    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_POST, 1L);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, payload_text);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE_LARGE, (curl_off_t)strlen(payload_text));
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 4L);
    curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 30L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 600L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "dwl-ctl/1.0");
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, curl_error);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, ocr_curl_write_callback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);

    CURLcode code = curl_easy_perform(curl);
    long status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    int result = 0;
    if (code != CURLE_OK) {
        char message[768];
        if (status >= 400 && response.data) {
            snprintf(message, sizeof(message), "SGLang HTTP %ld: %.500s", status,
                     (const char *)response.data);
        } else {
            snprintf(message, sizeof(message), "SGLang request failed: %s",
                     curl_error[0] ? curl_error : curl_easy_strerror(code));
        }
        set_err(errbuf, errlen, message);
        result = -1;
    } else if (response.len == 0) {
        set_err(errbuf, errlen, "SGLang returned an empty response");
        result = -1;
    } else {
        result = extract_reply(response.data, response.len, reply, errbuf, errlen);
    }

    free(response.data);
    curl_easy_cleanup(curl);
    curl_slist_free_all(headers);
    json_object_put(payload);
    free(url);
    return result;
}

int ocr_call_text_model(const char *base_url,
                        const char *model,
                        const char *system_prompt,
                        const char *user_prompt,
                        char **reply,
                        char *errbuf,
                        size_t errlen) {
    if (!base_url || !base_url[0] || !model || !model[0] ||
        !system_prompt || !user_prompt || !reply) {
        set_err(errbuf, errlen,
                "base URL, model, prompts, and reply output are required");
        return -1;
    }
    *reply = NULL;

    json_object *root = json_object_new_object();
    json_object *messages = json_object_new_array();
    json_object *system_message = json_object_new_object();
    json_object *user_message = json_object_new_object();
    if (!root || !messages || !system_message || !user_message) {
        if (root) json_object_put(root);
        if (messages) json_object_put(messages);
        if (system_message) json_object_put(system_message);
        if (user_message) json_object_put(user_message);
        set_err(errbuf, errlen, "out of memory building text model request");
        return -1;
    }
    json_object_object_add(root, "model", json_object_new_string(model));
    json_object_object_add(root, "temperature", json_object_new_int(0));
    json_object_object_add(root, "max_tokens", json_object_new_int(4096));
    json_object_object_add(system_message, "role", json_object_new_string("system"));
    json_object_object_add(system_message, "content",
                           json_object_new_string(system_prompt));
    json_object_object_add(user_message, "role", json_object_new_string("user"));
    json_object_object_add(user_message, "content",
                           json_object_new_string(user_prompt));
    json_object_array_add(messages, system_message);
    json_object_array_add(messages, user_message);
    json_object_object_add(root, "messages", messages);

    const char *payload_text =
        json_object_to_json_string_ext(root, JSON_C_TO_STRING_PLAIN);
    char *url = make_completion_url(base_url);
    if (!payload_text || !url) {
        json_object_put(root);
        free(url);
        set_err(errbuf, errlen, "could not serialize text model request");
        return -1;
    }

    struct curl_slist *headers = NULL;
    headers = curl_slist_append(headers, "Content-Type: application/json");
    CURL *curl = curl_easy_init();
    if (!headers || !curl) {
        if (headers) curl_slist_free_all(headers);
        if (curl) curl_easy_cleanup(curl);
        json_object_put(root);
        free(url);
        set_err(errbuf, errlen, "could not initialize text model HTTP request");
        return -1;
    }

    CurlBuffer response = {.limit = OCR_MAX_RESPONSE_BYTES};
    char curl_error[CURL_ERROR_SIZE] = {0};
    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_POST, 1L);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, payload_text);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE_LARGE,
                     (curl_off_t)strlen(payload_text));
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 4L);
    curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 30L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 600L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "dwl-ctl/1.0");
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, curl_error);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, ocr_curl_write_callback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response);

    CURLcode code = curl_easy_perform(curl);
    long status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    int result = 0;
    if (code != CURLE_OK) {
        char message[768];
        if (status >= 400 && response.data) {
            snprintf(message, sizeof(message), "model HTTP %ld: %.500s", status,
                     (const char *)response.data);
        } else {
            snprintf(message, sizeof(message), "model request failed: %s",
                     curl_error[0] ? curl_error : curl_easy_strerror(code));
        }
        set_err(errbuf, errlen, message);
        result = -1;
    } else if (response.len == 0) {
        set_err(errbuf, errlen, "model returned an empty response");
        result = -1;
    } else {
        result = extract_reply(response.data, response.len, reply,
                               errbuf, errlen);
    }

    free(response.data);
    curl_easy_cleanup(curl);
    curl_slist_free_all(headers);
    json_object_put(root);
    free(url);
    return result;
}
