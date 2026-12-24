#define _POSIX_C_SOURCE 200809L

#include "ocr_memory.h"

#include <openssl/evp.h>

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define OCR_MEMORY_SCHEMA_VERSION 1
#define OCR_LEARNING_MIN_IMAGES 3

static void set_err(char *errbuf, size_t errlen, const char *message) {
    if (errbuf && errlen) {
        snprintf(errbuf, errlen, "%s", message ? message : "memory operation failed");
    }
}

static void set_db_err(OcrMemory *memory, char *errbuf, size_t errlen,
                       const char *operation) {
    char message[512];
    snprintf(message, sizeof(message), "%s: %s", operation,
             memory && memory->db ? sqlite3_errmsg(memory->db) : "database unavailable");
    set_err(errbuf, errlen, message);
}

static int ensure_private_directory(const char *path, char *errbuf, size_t errlen) {
    size_t len = strlen(path);
    if (len == 0 || len >= 4096) {
        set_err(errbuf, errlen, "memory directory path is empty or too long");
        return -1;
    }
    char *copy = malloc(len + 1u);
    if (!copy) {
        set_err(errbuf, errlen, "out of memory preparing memory directory");
        return -1;
    }
    memcpy(copy, path, len + 1u);
    while (len > 1 && copy[len - 1u] == '/') {
        copy[--len] = '\0';
    }

    char *cursor = copy + (copy[0] == '/' ? 1 : 0);
    for (;;) {
        while (*cursor && *cursor != '/') {
            cursor++;
        }
        char saved = *cursor;
        *cursor = '\0';
        if (copy[0] && mkdir(copy, 0700) != 0 && errno != EEXIST) {
            char message[512];
            snprintf(message, sizeof(message), "could not create memory directory '%s': %s",
                     copy, strerror(errno));
            set_err(errbuf, errlen, message);
            free(copy);
            return -1;
        }
        if (saved == '\0') {
            break;
        }
        *cursor = saved;
        cursor++;
    }
    free(copy);
    return 0;
}

static int exec_sql(OcrMemory *memory, const char *sql, char *errbuf, size_t errlen) {
    char *sqlite_error = NULL;
    int result = sqlite3_exec(memory->db, sql, NULL, NULL, &sqlite_error);
    if (result != SQLITE_OK) {
        set_err(errbuf, errlen, sqlite_error ? sqlite_error : sqlite3_errmsg(memory->db));
        sqlite3_free(sqlite_error);
        return -1;
    }
    return 0;
}

int ocr_memory_open(OcrMemory *memory,
                    const char *directory,
                    char *errbuf,
                    size_t errlen) {
    if (!memory || !directory || !directory[0]) {
        set_err(errbuf, errlen, "memory output and directory are required");
        return -1;
    }
    memory->db = NULL;
    if (ensure_private_directory(directory, errbuf, errlen) < 0) {
        return -1;
    }

    char path[4096];
    int written = snprintf(path, sizeof(path), "%s/%s", directory, "ocr-memory.sqlite3");
    if (written < 0 || (size_t)written >= sizeof(path)) {
        set_err(errbuf, errlen, "memory database path is too long");
        return -1;
    }
    int status = sqlite3_open_v2(path, &memory->db,
                                 SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE |
                                     SQLITE_OPEN_FULLMUTEX,
                                 NULL);
    if (status != SQLITE_OK) {
        set_db_err(memory, errbuf, errlen, "could not open OCR memory");
        ocr_memory_close(memory);
        return -1;
    }
    sqlite3_busy_timeout(memory->db, 5000);
    (void)chmod(path, 0600);

    int schema_version = 0;
    sqlite3_stmt *version_stmt = NULL;
    if (sqlite3_prepare_v2(memory->db, "PRAGMA user_version", -1,
                          &version_stmt, NULL) != SQLITE_OK ||
        sqlite3_step(version_stmt) != SQLITE_ROW) {
        if (version_stmt) sqlite3_finalize(version_stmt);
        set_db_err(memory, errbuf, errlen, "could not read memory schema version");
        ocr_memory_close(memory);
        return -1;
    }
    schema_version = sqlite3_column_int(version_stmt, 0);
    sqlite3_finalize(version_stmt);
    if (schema_version > OCR_MEMORY_SCHEMA_VERSION) {
        set_err(errbuf, errlen, "OCR memory database was created by a newer version");
        ocr_memory_close(memory);
        return -1;
    }

    const char *schema =
        "CREATE TABLE IF NOT EXISTS ocr_cache ("
        "  image_sha256 TEXT NOT NULL,"
        "  model TEXT NOT NULL,"
        "  result_json TEXT NOT NULL,"
        "  created_at TEXT NOT NULL DEFAULT (strftime('%Y-%m-%dT%H:%M:%fZ','now')),"
        "  updated_at TEXT NOT NULL DEFAULT (strftime('%Y-%m-%dT%H:%M:%fZ','now')),"
        "  PRIMARY KEY (image_sha256, model)"
        ");"
        "CREATE TABLE IF NOT EXISTS ocr_feedback ("
        "  image_sha256 TEXT NOT NULL,"
        "  model TEXT NOT NULL,"
        "  task_id TEXT NOT NULL,"
        "  outcome TEXT NOT NULL CHECK (outcome IN ('success','failure')),"
        "  label_guess TEXT,"
        "  corrected_text TEXT,"
        "  created_at TEXT NOT NULL DEFAULT (strftime('%Y-%m-%dT%H:%M:%fZ','now')),"
        "  PRIMARY KEY (image_sha256, model, task_id)"
        ");"
        "CREATE INDEX IF NOT EXISTS ocr_feedback_label_idx "
        "  ON ocr_feedback(label_guess, outcome);"
        "PRAGMA user_version=1;";
    if (exec_sql(memory, schema, errbuf, errlen) < 0) {
        ocr_memory_close(memory);
        return -1;
    }
    return 0;
}

void ocr_memory_close(OcrMemory *memory) {
    if (!memory || !memory->db) {
        return;
    }
    sqlite3_close(memory->db);
    memory->db = NULL;
}

int ocr_memory_sha256(const unsigned char *data,
                      size_t data_len,
                      char hex_digest[65]) {
    static const char digits[] = "0123456789abcdef";
    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned int digest_len = 0;
    if ((!data && data_len != 0) || !hex_digest ||
        EVP_Digest(data, data_len, digest, &digest_len, EVP_sha256(), NULL) != 1 ||
        digest_len != 32) {
        return -1;
    }
    for (size_t i = 0; i < digest_len; i++) {
        hex_digest[i * 2u] = digits[digest[i] >> 4u];
        hex_digest[i * 2u + 1u] = digits[digest[i] & 0x0fu];
    }
    hex_digest[64] = '\0';
    return 0;
}

static int valid_result_json(json_object *result) {
    json_object *schema_version = NULL;
    json_object *coordinate_space = NULL;
    json_object *text = NULL;
    json_object *elements = NULL;
    json_object *colors = NULL;
    return result && json_object_is_type(result, json_type_object) &&
           json_object_object_get_ex(result, "schema_version", &schema_version) &&
           json_object_is_type(schema_version, json_type_int) &&
           json_object_get_int(schema_version) == 2 &&
           json_object_object_get_ex(result, "coordinate_space", &coordinate_space) &&
           json_object_is_type(coordinate_space, json_type_string) &&
           strcmp(json_object_get_string(coordinate_space), "normalized_1000") == 0 &&
           json_object_object_get_ex(result, "ocr_text", &text) &&
           json_object_is_type(text, json_type_string) &&
           json_object_object_get_ex(result, "elements", &elements) &&
           json_object_is_type(elements, json_type_array) &&
           json_object_object_get_ex(result, "colors", &colors) &&
           json_object_is_type(colors, json_type_array);
}

int ocr_memory_get(OcrMemory *memory,
                   const char *image_sha256,
                   const char *model,
                   json_object **result,
                   char *errbuf,
                   size_t errlen) {
    if (!memory || !memory->db || !image_sha256 || !model || !result) {
        set_err(errbuf, errlen, "invalid OCR memory lookup arguments");
        return -1;
    }
    *result = NULL;
    sqlite3_stmt *statement = NULL;
    const char *sql =
        "SELECT result_json FROM ocr_cache WHERE image_sha256=?1 AND model=?2";
    if (sqlite3_prepare_v2(memory->db, sql, -1, &statement, NULL) != SQLITE_OK) {
        set_db_err(memory, errbuf, errlen, "could not prepare OCR memory lookup");
        return -1;
    }
    sqlite3_bind_text(statement, 1, image_sha256, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(statement, 2, model, -1, SQLITE_TRANSIENT);
    int status = sqlite3_step(statement);
    if (status == SQLITE_DONE) {
        sqlite3_finalize(statement);
        return 0;
    }
    if (status != SQLITE_ROW) {
        set_db_err(memory, errbuf, errlen, "could not read OCR memory");
        sqlite3_finalize(statement);
        return -1;
    }
    const char *json = (const char *)sqlite3_column_text(statement, 0);
    json_object *parsed = json ? json_tokener_parse(json) : NULL;
    sqlite3_finalize(statement);
    if (!valid_result_json(parsed)) {
        if (parsed) json_object_put(parsed);
        set_err(errbuf, errlen, "OCR memory entry has an invalid result shape");
        return -1;
    }
    *result = parsed;
    return 1;
}

int ocr_memory_put(OcrMemory *memory,
                   const char *image_sha256,
                   const char *model,
                   json_object *result,
                   char *errbuf,
                   size_t errlen) {
    if (!memory || !memory->db || !image_sha256 || !model ||
        !valid_result_json(result)) {
        set_err(errbuf, errlen, "invalid OCR memory record arguments");
        return -1;
    }
    const char *json = json_object_to_json_string_ext(result, JSON_C_TO_STRING_PLAIN);
    if (!json) {
        set_err(errbuf, errlen, "could not serialize OCR memory result");
        return -1;
    }
    sqlite3_stmt *statement = NULL;
    const char *sql =
        "INSERT INTO ocr_cache(image_sha256,model,result_json) VALUES(?1,?2,?3) "
        "ON CONFLICT(image_sha256,model) DO UPDATE SET "
        "result_json=excluded.result_json, "
        "updated_at=strftime('%Y-%m-%dT%H:%M:%fZ','now')";
    if (sqlite3_prepare_v2(memory->db, sql, -1, &statement, NULL) != SQLITE_OK) {
        set_db_err(memory, errbuf, errlen, "could not prepare OCR memory write");
        return -1;
    }
    sqlite3_bind_text(statement, 1, image_sha256, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(statement, 2, model, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(statement, 3, json, -1, SQLITE_TRANSIENT);
    int status = sqlite3_step(statement);
    sqlite3_finalize(statement);
    if (status != SQLITE_DONE) {
        set_db_err(memory, errbuf, errlen, "could not save OCR memory");
        return -1;
    }
    return 0;
}

int ocr_memory_invalidate(OcrMemory *memory,
                          const char *image_sha256,
                          const char *model,
                          char *errbuf,
                          size_t errlen) {
    if (!memory || !memory->db || !image_sha256 || !model) {
        set_err(errbuf, errlen, "invalid OCR memory invalidation arguments");
        return -1;
    }
    sqlite3_stmt *statement = NULL;
    if (sqlite3_prepare_v2(memory->db,
                          "DELETE FROM ocr_cache WHERE image_sha256=?1 AND model=?2",
                          -1, &statement, NULL) != SQLITE_OK) {
        set_db_err(memory, errbuf, errlen, "could not prepare OCR memory invalidation");
        return -1;
    }
    sqlite3_bind_text(statement, 1, image_sha256, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(statement, 2, model, -1, SQLITE_TRANSIENT);
    int status = sqlite3_step(statement);
    sqlite3_finalize(statement);
    if (status != SQLITE_DONE) {
        set_db_err(memory, errbuf, errlen, "could not invalidate OCR memory");
        return -1;
    }
    return 0;
}

int ocr_memory_record_feedback(OcrMemory *memory,
                               const char *image_sha256,
                               const char *model,
                               const char *task_id,
                               const char *outcome,
                               const char *label_guess,
                               const char *corrected_text,
                               char *errbuf,
                               size_t errlen) {
    if (!memory || !memory->db || !image_sha256 || !model || !task_id ||
        !task_id[0] || !outcome ||
        (strcmp(outcome, "success") != 0 && strcmp(outcome, "failure") != 0)) {
        set_err(errbuf, errlen, "invalid OCR feedback record");
        return -1;
    }
    sqlite3_stmt *statement = NULL;
    const char *sql =
        "INSERT INTO ocr_feedback(image_sha256,model,task_id,outcome,label_guess,corrected_text) "
        "VALUES(?1,?2,?3,?4,?5,?6) "
        "ON CONFLICT(image_sha256,model,task_id) DO UPDATE SET "
        "outcome=excluded.outcome,label_guess=excluded.label_guess,"
        "corrected_text=excluded.corrected_text";
    if (sqlite3_prepare_v2(memory->db, sql, -1, &statement, NULL) != SQLITE_OK) {
        set_db_err(memory, errbuf, errlen, "could not prepare OCR feedback write");
        return -1;
    }
    sqlite3_bind_text(statement, 1, image_sha256, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(statement, 2, model, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(statement, 3, task_id, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(statement, 4, outcome, -1, SQLITE_TRANSIENT);
    if (label_guess && label_guess[0]) {
        sqlite3_bind_text(statement, 5, label_guess, -1, SQLITE_TRANSIENT);
    } else {
        sqlite3_bind_null(statement, 5);
    }
    if (corrected_text) {
        sqlite3_bind_text(statement, 6, corrected_text, -1, SQLITE_TRANSIENT);
    } else {
        sqlite3_bind_null(statement, 6);
    }
    int status = sqlite3_step(statement);
    sqlite3_finalize(statement);
    if (status != SQLITE_DONE) {
        set_db_err(memory, errbuf, errlen, "could not save OCR feedback");
        return -1;
    }
    return 0;
}

int ocr_memory_learning_summary(OcrMemory *memory,
                                json_object **summary,
                                char *errbuf,
                                size_t errlen) {
    if (!memory || !memory->db || !summary) {
        set_err(errbuf, errlen, "invalid learning summary arguments");
        return -1;
    }
    *summary = NULL;
    json_object *root = json_object_new_object();
    json_object *candidates = json_object_new_array();
    if (!root || !candidates) {
        if (root) json_object_put(root);
        if (candidates) json_object_put(candidates);
        set_err(errbuf, errlen, "out of memory creating learning summary");
        return -1;
    }

    sqlite3_stmt *statement = NULL;
    const char *sql =
        "SELECT label_guess, "
        "COUNT(DISTINCT CASE WHEN outcome='success' THEN image_sha256 END), "
        "SUM(CASE WHEN outcome='success' THEN 1 ELSE 0 END) "
        "FROM ocr_feedback WHERE label_guess IS NOT NULL AND label_guess<>'' "
        "GROUP BY label_guess ORDER BY label_guess";
    if (sqlite3_prepare_v2(memory->db, sql, -1, &statement, NULL) != SQLITE_OK) {
        json_object_put(root);
        json_object_put(candidates);
        set_db_err(memory, errbuf, errlen, "could not prepare learning summary");
        return -1;
    }

    int status;
    size_t candidate_count = 0;
    while ((status = sqlite3_step(statement)) == SQLITE_ROW) {
        const char *label = (const char *)sqlite3_column_text(statement, 0);
        int support = sqlite3_column_int(statement, 1);
        int successes = sqlite3_column_int(statement, 2);
        if (support < OCR_LEARNING_MIN_IMAGES || successes < OCR_LEARNING_MIN_IMAGES) {
            continue;
        }
        double confidence = 0.25 + 0.15 * support + 0.10 * successes;
        if (confidence > 0.90) {
            confidence = 0.90;
        }
        json_object *candidate = json_object_new_object();
        if (!candidate) {
            sqlite3_finalize(statement);
            json_object_put(root);
            json_object_put(candidates);
            set_err(errbuf, errlen, "out of memory creating learning candidate");
            return -1;
        }
        json_object_object_add(candidate, "label", json_object_new_string(label));
        json_object_object_add(candidate, "status", json_object_new_string("review_required"));
        json_object_object_add(candidate, "distinct_images", json_object_new_int(support));
        json_object_object_add(candidate, "positive_feedback", json_object_new_int(successes));
        json_object_object_add(candidate, "confidence", json_object_new_double(confidence));
        json_object_array_add(candidates, candidate);
        candidate_count++;
    }
    sqlite3_finalize(statement);
    if (status != SQLITE_DONE) {
        json_object_put(root);
        json_object_put(candidates);
        set_db_err(memory, errbuf, errlen, "could not read learning evidence");
        return -1;
    }

    json_object_object_add(root, "phase",
                           json_object_new_string(candidate_count ? "candidate" : "learning"));
    json_object_object_add(root, "minimum_distinct_images",
                           json_object_new_int(OCR_LEARNING_MIN_IMAGES));
    json_object_object_add(root, "automatic_promotion", json_object_new_boolean(0));
    json_object_object_add(root, "candidates", candidates);
    *summary = root;
    return 0;
}
