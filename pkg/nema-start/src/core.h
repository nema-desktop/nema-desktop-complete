/* Pure logic of Nema Start. No GTK here, so it can be tested anywhere. */
#pragma once
#include <glib.h>

#define MAX_EXPRESSION 200
#define MAX_FAVORITES 200
#define MAX_USAGE 1000

char *start_norm(const char *text);
char **start_tokenize(const char *query);
char *start_calculate(const char *query); /* NULL if it is not a sum */
const char *start_category(const char *categories);

typedef struct {
    char *id, *name_n, *generic_n, *comment_n, *exec_n;
    char **words, **keywords_n;
    const char *category;
} StartItem;

StartItem *start_item_new(const char *id, const char *name, const char *generic, const char *comment,
                          const char *const *keywords, const char *executable, const char *categories);
void start_item_free(StartItem *item);
int start_match_score(const StartItem *item, char **tokens); /* 0 = no match */
GPtrArray *start_default_favorites(const char *const *ids);

typedef struct { gint64 count, last; } StartUsage;
typedef struct {
    char *path;
    GPtrArray *favorites; /* NULL = not chosen yet */
    GHashTable *usage;    /* id -> StartUsage */
} StartState;

char *start_default_state_path(void);
StartState *start_state_new(const char *path); /* NULL = default path */
void start_state_free(StartState *s);
void start_state_save(const StartState *s);
gboolean start_state_toggle_favorite(StartState *s, const char *id);
void start_state_record_launch(StartState *s, const char *id, gint64 now); /* now < 0: current time */
GPtrArray *start_state_recent(const StartState *s, const char *const *valid, guint limit);
