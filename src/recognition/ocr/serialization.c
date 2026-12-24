#include "serialization.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void set_err(char *errbuf, size_t errlen, const char *message) {
    if (errbuf && errlen) {
        snprintf(errbuf, errlen, "%s", message ? message : "invalid model reply");
    }
}

static char *trimmed_copy(const char *text) {
    const char *source = text ? text : "";
    size_t source_len = strlen(source);
    char *copy = malloc(source_len + 1u);
    if (!copy) {
        return NULL;
    }
    memcpy(copy, source, source_len + 1u);
    char *start = copy;
    while (*start && isspace((unsigned char)*start)) {
        start++;
    }
    char *end = start + strlen(start);
    while (end > start && isspace((unsigned char)end[-1])) {
        *--end = '\0';
    }
    if (start != copy) {
        memmove(copy, start, (size_t)(end - start) + 1u);
    }

    size_t len = strlen(copy);
    if (len >= 3 && strncmp(copy, "```", 3) == 0) {
        char *body = strchr(copy, '\n');
        if (body) {
            body++;
            char *closing = strrchr(body, '`');
            if (closing && closing - body >= 2 &&
                closing[-1] == '`' && closing[-2] == '`') {
                closing[-2] = '\0';
            }
            while (*body && isspace((unsigned char)*body)) {
                body++;
            }
            size_t body_len = strlen(body);
            while (body_len > 0 && isspace((unsigned char)body[body_len - 1u])) {
                body[--body_len] = '\0';
            }
            memmove(copy, body, body_len + 1u);
        }
    }
    return copy;
}

static int object_string(json_object *object,
                         const char *key,
                         const char **value) {
    json_object *member = NULL;
    if (!json_object_object_get_ex(object, key, &member) ||
        !json_object_is_type(member, json_type_string)) {
        return 0;
    }
    *value = json_object_get_string(member);
    return 1;
}

static int recognized_element_kind(const char *kind) {
    static const char *const allowed[] = {
        "text", "button", "input", "link", "icon", "other",
    };
    if (!kind || !kind[0]) {
        return 0;
    }
    for (size_t i = 0; i < sizeof(allowed) / sizeof(allowed[0]); i++) {
        if (strcmp(kind, allowed[i]) == 0) {
            return 1;
        }
    }
    return 0;
}

static int parse_hex_rgb(const char *hex, int rgb[3]) {
    if (!hex) {
        return -1;
    }
    if (hex[0] == '#') {
        hex++;
    }
    size_t len = strlen(hex);
    if (len == 3) {
        for (size_t i = 0; i < 3; i++) {
            int digit = isdigit((unsigned char)hex[i])
                            ? hex[i] - '0'
                            : (tolower((unsigned char)hex[i]) >= 'a' &&
                               tolower((unsigned char)hex[i]) <= 'f')
                                  ? tolower((unsigned char)hex[i]) - 'a' + 10
                                  : -1;
            if (digit < 0) {
                return -1;
            }
            rgb[i] = digit * 17;
        }
        return 0;
    }
    if (len != 6) {
        return -1;
    }
    for (size_t i = 0; i < 3; i++) {
        int value = 0;
        for (size_t j = 0; j < 2; j++) {
            unsigned char ch = (unsigned char)hex[i * 2u + j];
            int digit = isdigit(ch) ? ch - '0' :
                        (tolower(ch) >= 'a' && tolower(ch) <= 'f')
                            ? tolower(ch) - 'a' + 10
                            : -1;
            if (digit < 0) {
                return -1;
            }
            value = value * 16 + digit;
        }
        rgb[i] = value;
    }
    return 0;
}

static int normalize_color(json_object *source,
                           size_t index,
                           json_object **normalized,
                           char *errbuf,
                           size_t errlen) {
    if (!json_object_is_type(source, json_type_object)) {
        set_err(errbuf, errlen, "model colors entries must be objects");
        return -1;
    }

    char generated_name[48];
    snprintf(generated_name, sizeof(generated_name), "color_%zu", index);
    const char *name = NULL;
    const char *hex = NULL;
    object_string(source, "name", &name);
    object_string(source, "hex", &hex);
    if (!name || !name[0]) {
        name = generated_name;
    }
    if (hex) {
        while (isspace((unsigned char)*hex)) {
            hex++;
        }
    }

    int rgb[3] = {0, 0, 0};
    json_object *rgb_source = NULL;
    if (json_object_object_get_ex(source, "rgb", &rgb_source) &&
        !json_object_is_type(rgb_source, json_type_null)) {
        if (!json_object_is_type(rgb_source, json_type_array) ||
            json_object_array_length(rgb_source) != 3) {
            set_err(errbuf, errlen, "model color rgb must contain three channels");
            return -1;
        }
        for (size_t i = 0; i < 3; i++) {
            json_object *channel = json_object_array_get_idx(rgb_source, i);
            if (!json_object_is_type(channel, json_type_int)) {
                set_err(errbuf, errlen, "model color rgb channels must be integers");
                return -1;
            }
            int value = json_object_get_int(channel);
            if (value < 0 || value > 255) {
                set_err(errbuf, errlen, "model color rgb channels must be in 0..255");
                return -1;
            }
            rgb[i] = value;
        }
    } else if (parse_hex_rgb(hex, rgb) < 0) {
        set_err(errbuf, errlen, "model color needs rgb or a valid 3/6 digit hex value");
        return -1;
    }

    json_object *count_source = NULL;
    int count = 1;
    if (json_object_object_get_ex(source, "count", &count_source) &&
        !json_object_is_type(count_source, json_type_null) &&
        json_object_get_int(count_source) != 0) {
        count = json_object_get_int(count_source);
        if (count < 1) {
            set_err(errbuf, errlen, "model color count must be positive");
            return -1;
        }
    }

    json_object *rgb_array = json_object_new_array();
    json_object *result = json_object_new_object();
    if (!rgb_array || !result) {
        if (rgb_array) json_object_put(rgb_array);
        if (result) json_object_put(result);
        set_err(errbuf, errlen, "out of memory serializing model color");
        return -1;
    }
    for (size_t i = 0; i < 3; i++) {
        json_object_array_add(rgb_array, json_object_new_int(rgb[i]));
    }
    json_object_object_add(result, "name", json_object_new_string(name));
    json_object_object_add(result, "hex",
                           json_object_new_string(hex && hex[0] ? hex : "#000000"));
    json_object_object_add(result, "rgb", rgb_array);
    json_object_object_add(result, "count", json_object_new_int(count));
    *normalized = result;
    return 0;
}

static int is_hex(unsigned char ch) {
    return isdigit(ch) || (tolower(ch) >= 'a' && tolower(ch) <= 'f');
}

static int add_extracted_colors(const char *text,
                                json_object *colors,
                                char *errbuf,
                                size_t errlen) {
    size_t length = strlen(text);
    for (size_t i = 0; i < length; i++) {
        if (text[i] != '#') {
            continue;
        }
        size_t end = i + 1u;
        while (end < length && is_hex((unsigned char)text[end])) {
            end++;
        }
        size_t digits = end - i - 1u;
        int boundary = end == length ||
                       (!isalnum((unsigned char)text[end]) && text[end] != '_');
        if ((digits != 3u && digits != 6u) || !boundary) {
            continue;
        }

        char hex[8];
        if (digits == 3u) {
            hex[0] = '#';
            for (size_t j = 0; j < 3; j++) {
                unsigned char ch = (unsigned char)text[i + j + 1u];
                ch = (unsigned char)toupper(ch);
                hex[1u + j * 2u] = (char)ch;
                hex[2u + j * 2u] = (char)ch;
            }
            hex[7] = '\0';
        } else {
            hex[0] = '#';
            for (size_t j = 0; j < 6; j++) {
                hex[j + 1u] = (char)toupper((unsigned char)text[i + j + 1u]);
            }
            hex[7] = '\0';
        }
        int rgb[3];
        if (parse_hex_rgb(hex, rgb) < 0) {
            continue;
        }

        json_object *entry = json_object_new_object();
        json_object *rgb_array = json_object_new_array();
        if (!entry || !rgb_array) {
            if (entry) json_object_put(entry);
            if (rgb_array) json_object_put(rgb_array);
            set_err(errbuf, errlen, "out of memory extracting color tokens");
            return -1;
        }
        for (size_t j = 0; j < 3; j++) {
            json_object_array_add(rgb_array, json_object_new_int(rgb[j]));
        }
        json_object_object_add(entry, "name", json_object_new_string(hex));
        json_object_object_add(entry, "hex", json_object_new_string(hex));
        json_object_object_add(entry, "rgb", rgb_array);
        json_object_object_add(entry, "count", json_object_new_int(1));
        json_object_array_add(colors, entry);
        i = end - 1u;
    }
    return 0;
}

int ocr_parse_model_reply(const char *text,
                          json_object **result,
                          char *errbuf,
                          size_t errlen) {
    if (!text || !result) {
        set_err(errbuf, errlen, "model reply and result output are required");
        return -1;
    }
    *result = NULL;
    char *normalized_text = trimmed_copy(text);
    if (!normalized_text) {
        set_err(errbuf, errlen, "out of memory parsing model reply");
        return -1;
    }

    json_object *payload = json_tokener_parse(normalized_text);
    if (!payload) {
        char *start = strchr(normalized_text, '{');
        char *end = strrchr(normalized_text, '}');
        if (start && end && end > start) {
            char saved = end[1];
            end[1] = '\0';
            payload = json_tokener_parse(start);
            end[1] = saved;
        }
    }

    json_object *text_source = NULL;
    json_object *elements_source = NULL;
    json_object *colors_source = NULL;
    int has_text = 0;
    int has_elements = 0;
    int has_colors = 0;
    if (payload && json_object_is_type(payload, json_type_object)) {
        has_text = json_object_object_get_ex(payload, "ocr_text", &text_source) ||
                   json_object_object_get_ex(payload, "text", &text_source);
        has_elements = json_object_object_get_ex(payload, "elements", &elements_source);
        has_colors = json_object_object_get_ex(payload, "colors", &colors_source);
    }
    int structured = has_text || has_elements || has_colors;

    const char *ocr_text = normalized_text;
    if (structured) {
        if (text_source && !json_object_is_type(text_source, json_type_string)) {
            set_err(errbuf, errlen, "model ocr_text must be a string");
            goto fail;
        }
        if (elements_source &&
            !json_object_is_type(elements_source, json_type_array)) {
            set_err(errbuf, errlen, "model elements must be an array");
            goto fail;
        }
        if (colors_source &&
            !json_object_is_type(colors_source, json_type_array)) {
            set_err(errbuf, errlen, "model colors must be an array");
            goto fail;
        }
        if (text_source) {
            ocr_text = json_object_get_string(text_source);
        }
    } else if (payload) {
        json_object_put(payload);
        payload = NULL;
    }

    json_object *output = json_object_new_object();
    json_object *elements = json_object_new_array();
    json_object *colors = json_object_new_array();
    if (!output || !elements || !colors) {
        if (output) json_object_put(output);
        if (elements) json_object_put(elements);
        if (colors) json_object_put(colors);
        set_err(errbuf, errlen, "out of memory serializing OCR result");
        goto fail;
    }

    if (structured && elements_source) {
        size_t count = json_object_array_length(elements_source);
        for (size_t i = 0; i < count; i++) {
            json_object *source = json_object_array_get_idx(elements_source, i);
            json_object *bbox = NULL;
            json_object *text_value = NULL;
            json_object *kind_value = NULL;
            json_object *confidence_value = NULL;
            if (!json_object_is_type(source, json_type_object) ||
                !json_object_object_get_ex(source, "bbox_1000", &bbox) ||
                !json_object_is_type(bbox, json_type_array) ||
                json_object_array_length(bbox) != 4) {
                json_object_put(output);
                json_object_put(elements);
                json_object_put(colors);
                set_err(errbuf, errlen,
                        "each model element needs bbox_1000 [x1,y1,x2,y2]");
                goto fail;
            }

            int coordinates[4];
            for (size_t j = 0; j < 4; j++) {
                json_object *coordinate = json_object_array_get_idx(bbox, j);
                if (!json_object_is_type(coordinate, json_type_int)) {
                    json_object_put(output);
                    json_object_put(elements);
                    json_object_put(colors);
                    set_err(errbuf, errlen, "bbox_1000 coordinates must be integers");
                    goto fail;
                }
                coordinates[j] = json_object_get_int(coordinate);
                if (coordinates[j] < 0 || coordinates[j] > 1000) {
                    json_object_put(output);
                    json_object_put(elements);
                    json_object_put(colors);
                    set_err(errbuf, errlen, "bbox_1000 coordinates must be in 0..1000");
                    goto fail;
                }
            }
            if (coordinates[0] >= coordinates[2] ||
                coordinates[1] >= coordinates[3]) {
                json_object_put(output);
                json_object_put(elements);
                json_object_put(colors);
                set_err(errbuf, errlen, "bbox_1000 must have positive width and height");
                goto fail;
            }

            json_object_object_get_ex(source, "text", &text_value);
            json_object_object_get_ex(source, "kind", &kind_value);
            json_object_object_get_ex(source, "confidence", &confidence_value);
            if ((text_value && !json_object_is_type(text_value, json_type_string)) ||
                (kind_value && !json_object_is_type(kind_value, json_type_string)) ||
                (confidence_value &&
                 (!json_object_is_type(confidence_value, json_type_double) &&
                  !json_object_is_type(confidence_value, json_type_int)))) {
                json_object_put(output);
                json_object_put(elements);
                json_object_put(colors);
                set_err(errbuf, errlen,
                        "element text/kind must be strings and confidence a number");
                goto fail;
            }
            if (confidence_value) {
                double confidence = json_object_get_double(confidence_value);
                if (!isfinite(confidence) || confidence < 0.0 || confidence > 1.0) {
                    json_object_put(output);
                    json_object_put(elements);
                    json_object_put(colors);
                    set_err(errbuf, errlen, "element confidence must be in 0..1");
                    goto fail;
                }
            }

            json_object *normalized = json_object_new_object();
            json_object *normalized_bbox = json_object_new_array();
            if (!normalized || !normalized_bbox) {
                if (normalized) json_object_put(normalized);
                if (normalized_bbox) json_object_put(normalized_bbox);
                json_object_put(output);
                json_object_put(elements);
                json_object_put(colors);
                set_err(errbuf, errlen, "out of memory serializing OCR element");
                goto fail;
            }
            for (size_t j = 0; j < 4; j++) {
                json_object_array_add(normalized_bbox,
                                      json_object_new_int(coordinates[j]));
            }
            json_object_object_add(normalized, "text",
                                   json_object_new_string(text_value
                                                              ? json_object_get_string(text_value)
                                                              : ""));
            const char *kind = kind_value ? json_object_get_string(kind_value)
                                          : "text";
            json_object_object_add(normalized, "kind",
                                   json_object_new_string(
                                       recognized_element_kind(kind)
                                           ? kind
                                           : "other"));
            json_object_object_add(normalized, "bbox_1000", normalized_bbox);
            if (confidence_value) {
                json_object_object_add(normalized, "confidence",
                                       json_object_new_double(
                                           json_object_get_double(confidence_value)));
            }
            json_object_array_add(elements, normalized);
        }
    }

    if (structured && colors_source) {
        size_t count = json_object_array_length(colors_source);
        for (size_t i = 0; i < count; i++) {
            json_object *color = NULL;
            if (normalize_color(json_object_array_get_idx(colors_source, i), i,
                                &color, errbuf, errlen) < 0) {
                json_object_put(output);
                json_object_put(elements);
                json_object_put(colors);
                goto fail;
            }
            json_object_array_add(colors, color);
        }
    } else if (add_extracted_colors(ocr_text, colors, errbuf, errlen) < 0) {
        json_object_put(output);
        json_object_put(elements);
        json_object_put(colors);
        goto fail;
    }

    if (structured && !text_source && elements_source) {
        size_t capacity = 1u;
        size_t text_len = 0;
        size_t count = json_object_array_length(elements);
        for (size_t i = 0; i < count; i++) {
            json_object *item = json_object_array_get_idx(elements, i);
            json_object *item_text = NULL;
            json_object_object_get_ex(item, "text", &item_text);
            size_t len = strlen(json_object_get_string(item_text));
            if (len > SIZE_MAX - capacity - 1u) {
                json_object_put(output);
                json_object_put(elements);
                json_object_put(colors);
                set_err(errbuf, errlen, "OCR text is too large");
                goto fail;
            }
            capacity += len + (i ? 1u : 0u);
            text_len += len + (i ? 1u : 0u);
        }
        char *joined = malloc(capacity);
        if (!joined) {
            json_object_put(output);
            json_object_put(elements);
            json_object_put(colors);
            set_err(errbuf, errlen, "out of memory joining OCR element text");
            goto fail;
        }
        joined[0] = '\0';
        for (size_t i = 0; i < count; i++) {
            json_object *item = json_object_array_get_idx(elements, i);
            json_object *item_text = NULL;
            json_object_object_get_ex(item, "text", &item_text);
            if (i) {
                strcat(joined, "\n");
            }
            strcat(joined, json_object_get_string(item_text));
        }
        ocr_text = joined;
        json_object_object_add(output, "ocr_text", json_object_new_string_len(
                                                       ocr_text, (int)text_len));
        free(joined);
    } else {
        json_object_object_add(output, "ocr_text", json_object_new_string(ocr_text));
    }
    json_object_object_add(output, "schema_version", json_object_new_int(2));
    json_object_object_add(output, "coordinate_space",
                           json_object_new_string("normalized_1000"));
    json_object_object_add(output, "elements", elements);
    json_object_object_add(output, "colors", colors);
    if (payload) json_object_put(payload);
    free(normalized_text);
    *result = output;
    return 0;

fail:
    if (payload) json_object_put(payload);
    free(normalized_text);
    return -1;
}
