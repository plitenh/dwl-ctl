#ifndef DWL_CTL_DECISION_PLAN_H
#define DWL_CTL_DECISION_PLAN_H

#include <json-c/json.h>

#include <stddef.h>

int dwl_decision_validate_recognition(json_object *recognition,
                                      json_object **elements_out,
                                      json_object **pid_out,
                                      int *width_out,
                                      int *height_out,
                                      char *errbuf,
                                      size_t errlen);

json_object *dwl_decision_normalize_reply(const char *reply,
                                          const char *model,
                                          const char *goal,
                                          json_object *elements,
                                          json_object *pid,
                                          int screen_width,
                                          int screen_height,
                                          char *errbuf,
                                          size_t errlen);

#endif
