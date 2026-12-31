/* JSON object files (settings written by the tools themselves or by hand). */
#ifndef NEMA_JSON_H
#define NEMA_JSON_H

#include <json-glib/json-glib.h>

/* The top level object of a file, or a new empty object when the file is
 * missing, damaged, too deeply nested or not an object. Never NULL. */
JsonObject *nema_json_load(const char *path);

/* Write atomically, creating the folder. */
gboolean nema_json_save(const char *path, JsonObject *object);

/* Member of type string, else NULL. */
const char *nema_json_string(JsonObject *object, const char *name);

#endif
