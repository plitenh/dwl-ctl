#include "plan.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static void set_err(char *errbuf, size_t errlen, const char *message) {
    if (errbuf && errlen) {
        snprintf(errbuf, errlen, "%s", message ? message : "decision failed");
    }
}

int dwl_decision_validate_recognition(json_object *recognition,
                                      json_object **elements_out,
                                      json_object **pid_out,
                                      int *width_out,
                                      int *height_out,
                                      char *errbuf,
                                      size_t errlen) {
    json_object *version = NULL;
    json_object *space = NULL;
    json_object *elements = NULL;
    json_object *screen_size = NULL;
    json_object *pid = NULL;
    json_object *width = NULL;
    json_object *height = NULL;
    if (!recognition || !json_object_is_type(recognition, json_type_object) ||
        !json_object_object_get_ex(recognition, "schema_version", &version) ||
        !json_object_is_type(version, json_type_int) ||
        json_object_get_int(version) != 2 ||
        !json_object_object_get_ex(recognition, "coordinate_space", &space) ||
        !json_object_is_type(space, json_type_string) ||
        strcmp(json_object_get_string(space), "normalized_1000") != 0 ||
        !json_object_object_get_ex(recognition, "elements", &elements) ||
        !json_object_is_type(elements, json_type_array) ||
        !json_object_object_get_ex(recognition, "pid", &pid) ||
        (!json_object_is_type(pid, json_type_null) &&
         (!json_object_is_type(pid, json_type_int) ||
          json_object_get_int64(pid) < 1)) ||
        !json_object_object_get_ex(recognition, "screen_size", &screen_size) ||
        !json_object_is_type(screen_size, json_type_object) ||
        !json_object_object_get_ex(screen_size, "width", &width) ||
        !json_object_object_get_ex(screen_size, "height", &height) ||
        !json_object_is_type(width, json_type_int) ||
        !json_object_is_type(height, json_type_int) ||
        json_object_get_int(width) <= 0 ||
        json_object_get_int(height) <= 0) {
        set_err(errbuf, errlen,
                "input must be a schema-v2 OCR result with normalized elements and screen_size");
        return -1;
    }
    for (size_t i = 0; i < json_object_array_length(elements); i++) {
        json_object *element = json_object_array_get_idx(elements, i);
        json_object *bbox = NULL;
        if (!element || !json_object_is_type(element, json_type_object) ||
            !json_object_object_get_ex(element, "bbox_1000", &bbox) ||
            !json_object_is_type(bbox, json_type_array) ||
            json_object_array_length(bbox) != 4) {
            set_err(errbuf, errlen, "recognition element has no valid bbox_1000");
            return -1;
        }
        int coordinates[4];
        for (size_t j = 0; j < 4; j++) {
            json_object *coordinate = json_object_array_get_idx(bbox, j);
            if (!json_object_is_type(coordinate, json_type_int)) {
                set_err(errbuf, errlen,
                        "recognition bbox_1000 coordinates must be integers");
                return -1;
            }
            coordinates[j] = json_object_get_int(coordinate);
            if (coordinates[j] < 0 || coordinates[j] > 1000) {
                set_err(errbuf, errlen,
                        "recognition bbox_1000 coordinates must be in 0..1000");
                return -1;
            }
        }
        if (coordinates[0] >= coordinates[2] ||
            coordinates[1] >= coordinates[3]) {
            set_err(errbuf, errlen, "recognition bbox_1000 has zero area");
            return -1;
        }
    }
    *elements_out = elements;
    *pid_out = pid;
    *width_out = json_object_get_int(width);
    *height_out = json_object_get_int(height);
    return 0;
}

static int element_center(json_object *elements,
                          size_t index,
                          int screen_width,
                          int screen_height,
                          int *x_out,
                          int *y_out) {
    json_object *element = json_object_array_get_idx(elements, index);
    json_object *bbox = NULL;
    if (!element || !json_object_object_get_ex(element, "bbox_1000", &bbox) ||
        !json_object_is_type(bbox, json_type_array) ||
        json_object_array_length(bbox) != 4) {
        return -1;
    }
    int x1 = json_object_get_int(json_object_array_get_idx(bbox, 0));
    int y1 = json_object_get_int(json_object_array_get_idx(bbox, 1));
    int x2 = json_object_get_int(json_object_array_get_idx(bbox, 2));
    int y2 = json_object_get_int(json_object_array_get_idx(bbox, 3));
    *x_out = (int)(((long long)x1 + x2) * screen_width / 2000);
    *y_out = (int)(((long long)y1 + y2) * screen_height / 2000);
    if (*x_out >= screen_width) *x_out = screen_width - 1;
    if (*y_out >= screen_height) *y_out = screen_height - 1;
    return 0;
}

json_object *dwl_decision_normalize_reply(const char *reply,
                                          const char *model,
                                          const char *goal,
                                          json_object *elements,
                                          json_object *pid,
                                          int screen_width,
                                          int screen_height,
                                          char *errbuf,
                                          size_t errlen) {
    json_object *payload = json_tokener_parse(reply);
    json_object *status = NULL;
    json_object *reason = NULL;
    json_object *response = NULL;
    json_object *actions_source = NULL;
    if (!payload || !json_object_is_type(payload, json_type_object) ||
        !json_object_object_get_ex(payload, "status", &status) ||
        !json_object_is_type(status, json_type_string) ||
        !json_object_object_get_ex(payload, "reason", &reason) ||
        !json_object_is_type(reason, json_type_string) ||
        !json_object_object_get_ex(payload, "actions", &actions_source) ||
        !json_object_is_type(actions_source, json_type_array)) {
        if (payload) json_object_put(payload);
        set_err(errbuf, errlen,
                "Qwen decision must contain string status/reason and an actions array");
        return NULL;
    }
    const char *status_text = json_object_get_string(status);
    if (strcmp(status_text, "ready") != 0 &&
        strcmp(status_text, "respond") != 0 &&
        strcmp(status_text, "needs_clarification") != 0 &&
        strcmp(status_text, "no_action") != 0) {
        json_object_put(payload);
        set_err(errbuf, errlen, "decision status is not supported");
        return NULL;
    }

    size_t action_count = json_object_array_length(actions_source);
    if (strcmp(status_text, "ready") == 0 && action_count == 0) {
        json_object_put(payload);
        set_err(errbuf, errlen, "ready decisions must include at least one action");
        return NULL;
    }
    if (strcmp(status_text, "ready") != 0 && action_count != 0) {
        json_object_put(payload);
        set_err(errbuf, errlen,
                "non-ready decisions must not include executable actions");
        return NULL;
    }
    if (strcmp(status_text, "respond") == 0 &&
        (!json_object_object_get_ex(payload, "response", &response) ||
         !json_object_is_type(response, json_type_string))) {
        json_object_put(payload);
        set_err(errbuf, errlen, "respond decisions need a string response");
        return NULL;
    }
    json_object *actions = json_object_new_array();
    json_object *result = json_object_new_object();
    if (!actions || !result) {
        if (actions) json_object_put(actions);
        if (result) json_object_put(result);
        json_object_put(payload);
        set_err(errbuf, errlen, "out of memory normalizing decision");
        return NULL;
    }

    for (size_t i = 0; i < action_count; i++) {
        json_object *source = json_object_array_get_idx(actions_source, i);
        json_object *type = NULL;
        json_object *index = NULL;
        json_object *text = NULL;
        json_object *key = NULL;
        if (!json_object_is_type(source, json_type_object) ||
            !json_object_object_get_ex(source, "type", &type) ||
            !json_object_is_type(type, json_type_string)) {
            set_err(errbuf, errlen, "each decision action needs a string type");
            goto invalid;
        }
        const char *type_text = json_object_get_string(type);
        json_object *action = json_object_new_object();
        if (!action) {
            set_err(errbuf, errlen, "out of memory normalizing decision action");
            goto invalid;
        }
        json_object_object_add(action, "type", json_object_new_string(type_text));

        if (strcmp(type_text, "click") == 0 ||
            strcmp(type_text, "type_text") == 0) {
            if (!json_object_object_get_ex(source, "element_index", &index) ||
                !json_object_is_type(index, json_type_int) ||
                json_object_get_int64(index) < 0 ||
                (uint64_t)json_object_get_int64(index) >=
                    json_object_array_length(elements)) {
                json_object_put(action);
                set_err(errbuf, errlen,
                        "decision action references an invalid element_index");
                goto invalid;
            }
            size_t element_index = (size_t)json_object_get_int64(index);
            int x = 0;
            int y = 0;
            if (element_center(elements, element_index, screen_width, screen_height,
                               &x, &y) < 0) {
                json_object_put(action);
                set_err(errbuf, errlen, "decision target has no valid bbox_1000");
                goto invalid;
            }
            json_object_object_add(action, "element_index",
                                   json_object_new_int64((int64_t)element_index));
            json_object_object_add(action, "x", json_object_new_int(x));
            json_object_object_add(action, "y", json_object_new_int(y));
            if (strcmp(type_text, "type_text") == 0) {
                if (!json_object_object_get_ex(source, "text", &text) ||
                    !json_object_is_type(text, json_type_string)) {
                    json_object_put(action);
                    set_err(errbuf, errlen,
                            "type_text action needs a string text field");
                    goto invalid;
                }
                json_object_object_add(action, "text", json_object_get(text));
            }
        } else if (strcmp(type_text, "press_key") == 0) {
            if (!json_object_object_get_ex(source, "key", &key) ||
                !json_object_is_type(key, json_type_string)) {
                json_object_put(action);
                set_err(errbuf, errlen,
                        "press_key action needs a string key field");
                goto invalid;
            }
            json_object_object_add(action, "key", json_object_get(key));
        } else if (strcmp(type_text, "wait") != 0) {
            json_object_put(action);
            set_err(errbuf, errlen, "decision action type is not supported");
            goto invalid;
        }
        json_object_array_add(actions, action);
    }

    json_object_object_add(result, "schema_version", json_object_new_int(1));
    json_object_object_add(result, "model", json_object_new_string(model));
    json_object_object_add(result, "goal", json_object_new_string(goal));
    json_object_object_add(result, "pid", json_object_get(pid));
    json_object_object_add(result, "status", json_object_get(status));
    json_object_object_add(result, "reason", json_object_get(reason));
    if (response) {
        json_object_object_add(result, "response", json_object_get(response));
    }
    json_object_object_add(result, "screen_size", json_object_new_object());
    json_object_object_add(json_object_object_get(result, "screen_size"), "width",
                           json_object_new_int(screen_width));
    json_object_object_add(json_object_object_get(result, "screen_size"), "height",
                           json_object_new_int(screen_height));
    json_object_object_add(result, "actions", actions);
    json_object_object_add(result, "review_required", json_object_new_boolean(1));
    json_object_put(payload);
    return result;

invalid:
    json_object_put(actions);
    json_object_put(result);
    json_object_put(payload);
    return NULL;
}
