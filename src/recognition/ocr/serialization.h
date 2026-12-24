#ifndef DWL_CTL_OCR_SERIALIZATION_H
#define DWL_CTL_OCR_SERIALIZATION_H

#include <json-c/json.h>

int ocr_parse_model_reply(const char *text,
                          json_object **result,
                          char *errbuf,
                          size_t errlen);

#endif
