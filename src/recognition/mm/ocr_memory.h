#ifndef DWL_CTL_OCR_MEMORY_H
#define DWL_CTL_OCR_MEMORY_H

#include <stddef.h>
#include <json-c/json.h>
#include <sqlite3.h>

typedef struct {
    sqlite3 *db;
} OcrMemory;

int ocr_memory_open(OcrMemory *memory,
                    const char *directory,
                    char *errbuf,
                    size_t errlen);
void ocr_memory_close(OcrMemory *memory);

int ocr_memory_get(OcrMemory *memory,
                   const char *image_sha256,
                   const char *model,
                   json_object **result,
                   char *errbuf,
                   size_t errlen);
int ocr_memory_put(OcrMemory *memory,
                   const char *image_sha256,
                   const char *model,
                   json_object *result,
                   char *errbuf,
                   size_t errlen);
int ocr_memory_invalidate(OcrMemory *memory,
                          const char *image_sha256,
                          const char *model,
                          char *errbuf,
                          size_t errlen);

int ocr_memory_record_feedback(OcrMemory *memory,
                               const char *image_sha256,
                               const char *model,
                               const char *task_id,
                               const char *outcome,
                               const char *label_guess,
                               const char *corrected_text,
                               char *errbuf,
                               size_t errlen);
int ocr_memory_learning_summary(OcrMemory *memory,
                                json_object **summary,
                                char *errbuf,
                                size_t errlen);

int ocr_memory_sha256(const unsigned char *data,
                      size_t data_len,
                      char hex_digest[65]);

#endif
