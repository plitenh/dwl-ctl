#ifndef DWL_CTL_OCR_CLIENT_H
#define DWL_CTL_OCR_CLIENT_H

#include <stddef.h>

typedef struct {
    unsigned char *data;
    size_t len;
} OcrBuffer;

void ocr_buffer_free(OcrBuffer *buffer);

int ocr_read_image_file(const char *path,
                        OcrBuffer *image,
                        char *mime_type,
                        size_t mime_type_len,
                        char *errbuf,
                        size_t errlen);

int ocr_http_get_image(const char *url,
                       OcrBuffer *image,
                       char *mime_type,
                       size_t mime_type_len,
                       char *errbuf,
                       size_t errlen);

int ocr_call_sglang(const char *base_url,
                    const char *model,
                    const unsigned char *image,
                    size_t image_len,
                    const char *mime_type,
                    char **reply,
                    char *errbuf,
                    size_t errlen);

int ocr_call_text_model(const char *base_url,
                        const char *model,
                        const char *system_prompt,
                        const char *user_prompt,
                        char **reply,
                        char *errbuf,
                        size_t errlen);

#endif
