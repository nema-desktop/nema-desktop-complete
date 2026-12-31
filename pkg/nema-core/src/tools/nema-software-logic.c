#include "nema-software-logic.h"

#include <stdint.h>
#include <string.h>

/* removing one of these, even as a dependency, can leave the computer unusable */
static const char *const PROTECTED[] = {
    "base", "bash", "coreutils", "glibc", "pacman", "sudo", "systemd", "polkit", "linux", "linux-lts",
    "linux-zen", "linux-hardened", "nema", "icewm", "xorg-server", "lightdm", "networkmanager",
    /* Debian, Ubuntu */
    "apt", "dpkg", "libc6", "login", "polkitd", "xserver-xorg-core", "network-manager", "ubuntu-minimal",
    /* Fedora */
    "dnf", "dnf5", "rpm", "kernel", "kernel-core", "NetworkManager", "xorg-x11-server-Xorg", NULL
};

static void package_free(gpointer data)
{
    NemaPackage *p = data;

    g_free(p->name);
    g_free(p->version);
    g_free(p->description);
    g_free(p);
}

static GPtrArray *packages_new(void)
{
    return g_ptr_array_new_with_free_func(package_free);
}

static NemaPackage *add(GPtrArray *list, const char *name, const char *version, gboolean installed,
                        const char *description)
{
    NemaPackage *p = g_new0(NemaPackage, 1);

    p->name = g_strdup(name);
    p->version = g_strdup(version);
    p->installed = installed;
    p->description = g_strdup(description);
    g_ptr_array_add(list, p);
    return p;
}

/* the words of a line, any blanks between them */
static GPtrArray *words_of(const char *line)
{
    GPtrArray *words = g_ptr_array_new_with_free_func(g_free);
    g_auto(GStrv) parts = g_strsplit_set(line, " \t\r\f\v", -1);

    for (gsize i = 0; parts[i] != NULL; i++)
        if (*parts[i] != '\0')
            g_ptr_array_add(words, g_strdup(parts[i]));
    return words;
}

GPtrArray *nema_parse_search(const char *text)
{
    GPtrArray *found = packages_new();
    g_auto(GStrv) lines = g_strsplit(text, "\n", -1);

    for (gsize i = 0; lines[i] != NULL; i++) {
        g_autoptr(GPtrArray) parts = NULL;
        const char *slash;

        if (g_ascii_isspace(lines[i][0])) {
            if (found->len > 0) {
                NemaPackage *last = g_ptr_array_index(found, found->len - 1);

                g_free(last->description);
                last->description = g_strstrip(g_strdup(lines[i]));
            }
            continue;
        }
        parts = words_of(lines[i]);
        if (parts->len >= 2 && (slash = strchr(g_ptr_array_index(parts, 0), '/')) != NULL)
            add(found, slash + 1, g_ptr_array_index(parts, 1), strstr(lines[i], "[installed") != NULL, "");
    }
    return found;
}

GPtrArray *nema_parse_table(const char *text, GHashTable *installed)
{
    GPtrArray *found = packages_new();
    g_autoptr(GHashTable) seen = g_hash_table_new(g_str_hash, g_str_equal);
    g_auto(GStrv) lines = g_strsplit(text, "\n", -1);

    for (gsize i = 0; lines[i] != NULL; i++) {
        g_auto(GStrv) parts = g_strsplit(lines[i], "\t", -1);
        NemaPackage *old;

        if (g_strv_length(parts) != 3 || *parts[0] == '\0')
            continue;
        old = g_hash_table_lookup(seen, parts[0]);
        if (old != NULL) { /* a later line wins and keeps the place of the first */
            g_free(old->version);
            g_free(old->description);
            old->version = g_strdup(parts[1]);
            old->description = g_strdup(parts[2]);
            continue;
        }
        old = add(found, parts[0], parts[1], installed != NULL && g_hash_table_contains(installed, parts[0]), parts[2]);
        g_hash_table_insert(seen, old->name, old);
    }
    return found;
}

static gboolean good_name(const char *name)
{
    static const char first[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789@_+";

    return name != NULL && *name != '\0' && strchr(first, name[0]) != NULL
           && name[strspn(name, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789@._+-")] == '\0';
}

static char **argv_of(const char *const *words)
{
    return g_strdupv((char **)words);
}

char **nema_package_argv(const char *action, const char *name, NemaManager pm)
{
    gboolean install = g_strcmp0(action, "install") == 0;

    if ((!install && g_strcmp0(action, "remove") != 0) || !good_name(name))
        return NULL;
    if (pm == NEMA_APT) {
        /* --no-remove: installing must never remove something else without asking */
        const char *const get[] = { "pkexec", "env", "DEBIAN_FRONTEND=noninteractive", "apt-get", "install",
                                    "--no-remove", "-y", "--", name, NULL };
        const char *const drop[] = { "pkexec", "env", "DEBIAN_FRONTEND=noninteractive", "apt-get", "remove",
                                     "-y", "--", name, NULL };

        return argv_of(install ? get : drop);
    }
    if (pm == NEMA_DNF) {
        const char *const argv[] = { "pkexec", "dnf", action, "-y", "--", name, NULL };

        return argv_of(argv);
    } else {
        /* never a partial sync (-Sy) */
        const char *const get[] = { "pkexec", "pacman", "-S", "--needed", "--noconfirm", "--", name, NULL };
        const char *const drop[] = { "pkexec", "pacman", "-Rs", "--noconfirm", "--", name, NULL };

        return argv_of(install ? get : drop);
    }
}

char **nema_preview_argv(const char *action, const char *name, NemaManager pm)
{
    g_auto(GStrv) real = nema_package_argv(action, name, pm);
    gboolean install;

    if (real == NULL)
        return NULL;
    install = strcmp(action, "install") == 0;
    if (pm == NEMA_DNF) {
        /* dnf only resolves as root; --assumeno prints the plan and changes nothing */
        const char *const argv[] = { "pkexec", "dnf", action, "--assumeno", "--", name, NULL };

        return argv_of(argv);
    }
    if (pm == NEMA_APT) {
        const char *const get[] = { "apt-get", "-s", "install", "--no-remove", "--", name, NULL };
        const char *const drop[] = { "apt-get", "-s", "remove", "--", name, NULL };

        return argv_of(install ? get : drop);
    } else {
        const char *const get[] = { "pacman", "-S", "--needed", "--print", "--print-format", "%n", "--", name, NULL };
        const char *const drop[] = { "pacman", "-Rs", "--print", "--print-format", "%n", "--", name, NULL };

        return argv_of(install ? get : drop);
    }
}

GPtrArray *nema_planned(const char *text, NemaManager pm)
{
    GPtrArray *names = g_ptr_array_new_with_free_func(g_free);

    if (pm == NEMA_DNF) {
        /* the rows of dnf's table: " name  arch  version  repository  size" */
        g_autoptr(GRegex) re = g_regex_new("^ +([A-Za-z0-9@._+-]+) +(?:x86_64|aarch64|i686|noarch) +\\S+",
                                           G_REGEX_MULTILINE, 0, NULL);
        g_autoptr(GMatchInfo) match = NULL;

        g_regex_match(re, text, 0, &match);
        while (g_match_info_matches(match)) {
            g_ptr_array_add(names, g_match_info_fetch(match, 1));
            g_match_info_next(match, NULL);
        }
    } else if (pm == NEMA_APT) {
        g_auto(GStrv) lines = g_strsplit(text, "\n", -1);

        for (gsize i = 0; lines[i] != NULL; i++) {
            g_autoptr(GPtrArray) w = words_of(lines[i]);

            if (w->len >= 2 && (strcmp(g_ptr_array_index(w, 0), "Inst") == 0 || strcmp(g_ptr_array_index(w, 0), "Remv") == 0)) {
                const char *name = g_ptr_array_index(w, 1);

                g_ptr_array_add(names, g_strndup(name, strcspn(name, ":")));
            }
        }
    } else {
        g_auto(GStrv) words = g_strsplit_set(text, " \t\r\n\f\v", -1);

        for (gsize i = 0; words[i] != NULL; i++)
            if (*words[i] != '\0')
                g_ptr_array_add(names, g_strdup(words[i]));
    }
    return names;
}

static int by_string(gconstpointer a, gconstpointer b)
{
    return strcmp(a, b);
}

char *nema_blocked(const char *action, const GPtrArray *packages)
{
    GList *found = NULL;
    GString *out = g_string_new(NULL);

    for (guint i = 0; strcmp(action, "remove") == 0 && i < packages->len; i++) {
        char *p = g_ptr_array_index(packages, i);

        if (g_strv_contains(PROTECTED, p) || g_str_has_prefix(p, "linux-image") || g_str_has_prefix(p, "linux-modules"))
            found = g_list_prepend(found, p);
    }
    found = g_list_sort(found, by_string);
    for (GList *l = found; l != NULL; l = l->next)
        g_string_append_printf(out, "%s%s", l == found ? "" : " ", (const char *)l->data);
    g_list_free(found);
    return g_string_free(out, FALSE);
}

/* the text with every regular expression sign escaped */
static void escape(GString *out, const char *text)
{
    for (; *text != '\0'; text++) {
        if (strchr("()[]{}?*+-|^$\\.&~# \t\n\r\v\f", *text) != NULL)
            g_string_append_c(out, '\\');
        g_string_append_c(out, *text);
    }
}

/* ^(a|b|c)$ */
static char *any_of(const GPtrArray *names)
{
    GString *out = g_string_new("^(");

    for (guint i = 0; i < names->len; i++) {
        if (i > 0)
            g_string_append_c(out, '|');
        escape(out, g_ptr_array_index(names, i));
    }
    g_string_append(out, ")$");
    return g_string_free(out, FALSE);
}

/* the same program under another name; names that do not exist are simply not listed */
static void add_names(GPtrArray *out, const char *name, NemaManager pm)
{
    const char *first = name, *second = NULL;

    if (pm == NEMA_APT && strcmp(name, "libreoffice-fresh") == 0)
        first = "libreoffice";
    else if (pm == NEMA_APT && strcmp(name, "libreoffice-fresh-ar") == 0)
        first = "libreoffice-l10n-ar";
    else if (pm == NEMA_APT && strcmp(name, "firefox") == 0)
        second = "firefox-esr";
    else if (pm == NEMA_DNF && strcmp(name, "libreoffice-fresh") == 0)
        first = "libreoffice";
    else if (pm == NEMA_DNF && strcmp(name, "libreoffice-fresh-ar") == 0)
        first = "libreoffice-langpack-ar";
    g_ptr_array_add(out, (gpointer)(uintptr_t)first);
    if (second != NULL)
        g_ptr_array_add(out, (gpointer)(uintptr_t)second);
}

static char *query(NemaQueryFn run, void *data, GPtrArray *argv)
{
    g_ptr_array_add(argv, NULL);
    return run((const char *const *)argv->pdata, data);
}

static GPtrArray *arguments(const char *const *fixed)
{
    GPtrArray *argv = g_ptr_array_new();

    for (gsize i = 0; fixed[i] != NULL; i++)
        g_ptr_array_add(argv, (gpointer)(uintptr_t)fixed[i]);
    return argv;
}

/* what is installed, on apt and dnf systems */
static GPtrArray *installed_packages(NemaManager pm, NemaQueryFn run, void *data)
{
    static const char *const dpkg[] = { "dpkg-query", "-W",
        "-f=${db:Status-Abbrev}\t${Package}\t${Version}\t${binary:Summary}\n", NULL };
    static const char *const rpm[] = { "rpm", "-qa", "--qf", "%{NAME}\t%{EVR}\t%{SUMMARY}\n", NULL };
    g_autofree char *text = run(pm == NEMA_APT ? dpkg : rpm, data);
    g_autoptr(GString) table = g_string_new(NULL);
    g_autoptr(GHashTable) names = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    g_auto(GStrv) lines = g_strsplit(text, "\n", -1);

    for (gsize i = 0; lines[i] != NULL; i++) {
        const char *line = lines[i];

        if (pm == NEMA_APT) {
            if (!g_str_has_prefix(line, "ii") || (line = strchr(line, '\t')) == NULL)
                continue;
            line++;
        }
        g_string_append_printf(table, "%s\n", line);
        g_hash_table_add(names, g_strndup(line, strcspn(line, "\t")));
    }
    return nema_parse_table(table->str, names);
}

static int by_package(gconstpointer a, gconstpointer b)
{
    const NemaPackage *x = *(NemaPackage *const *)a, *y = *(NemaPackage *const *)b;

    return strcmp(x->name, y->name);
}

/* keeps the packages that the question was about, and frees the others */
static GPtrArray *keep(GPtrArray *found, NemaFind kind, const GPtrArray *wanted)
{
    for (int i = (int)found->len - 1; i >= 0; i--) {
        const NemaPackage *p = g_ptr_array_index(found, i);
        gboolean stays = kind == NEMA_FIND_SEARCH || (kind == NEMA_FIND_INSTALLED && p->installed);

        for (guint k = 0; kind == NEMA_FIND_FEATURED && k < wanted->len; k++)
            stays |= strcmp(p->name, g_ptr_array_index(wanted, k)) == 0;
        if (!stays)
            g_ptr_array_remove_index(found, (guint)i);
    }
    return found;
}

GPtrArray *nema_find(NemaFind kind, const char *text, const char *const *names, NemaManager pm, NemaQueryFn run,
                     void *data)
{
    g_autoptr(GPtrArray) wanted = g_ptr_array_new();
    g_autoptr(GString) pattern = g_string_new(NULL);
    g_autofree char *group = NULL, *output = NULL, *glob = NULL;
    GPtrArray *argv = NULL, *found = NULL;

    for (gsize i = 0; kind == NEMA_FIND_FEATURED && names[i] != NULL; i++)
        add_names(wanted, names[i], pm);
    if (kind == NEMA_FIND_SEARCH)
        escape(pattern, text);
    if (kind == NEMA_FIND_FEATURED)
        group = any_of(wanted);

    if (pm == NEMA_PACMAN) {
        static const char *const ss[] = { "pacman", "-Ss", NULL };

        argv = arguments(ss);
        if (kind == NEMA_FIND_SEARCH) {
            g_ptr_array_add(argv, (gpointer)(uintptr_t)"--");
            g_ptr_array_add(argv, pattern->str);
        } else if (kind == NEMA_FIND_FEATURED) {
            g_ptr_array_add(argv, group);
        }
        output = query(run, data, argv);
        found = nema_parse_search(output);
    } else {
        GPtrArray *have = installed_packages(pm, run, data);
        g_autoptr(GHashTable) versions = g_hash_table_new(g_str_hash, g_str_equal);

        if (kind == NEMA_FIND_INSTALLED) {
            g_ptr_array_sort(have, by_package);
            return have;
        }
        for (guint i = 0; i < have->len; i++) {
            NemaPackage *p = g_ptr_array_index(have, i);

            g_hash_table_insert(versions, p->name, p->version);
        }
        if (pm == NEMA_APT) {
            static const char *const search[] = { "apt-cache", "search", NULL };
            g_auto(GStrv) lines = NULL;

            argv = arguments(search);
            g_ptr_array_add(argv, (gpointer)(uintptr_t)(kind == NEMA_FIND_SEARCH ? "--" : "--names-only"));
            g_ptr_array_add(argv, kind == NEMA_FIND_SEARCH ? pattern->str : group);
            output = query(run, data, argv);
            found = packages_new();
            lines = g_strsplit(output, "\n", -1);
            for (gsize i = 0; lines[i] != NULL; i++) {
                const char *dash = strstr(lines[i], " - ");
                g_autofree char *name = NULL;
                const char *version;

                if (*lines[i] == '\0')
                    continue;
                name = dash != NULL ? g_strndup(lines[i], (gsize)(dash - lines[i])) : g_strdup(lines[i]);
                version = g_hash_table_lookup(versions, name);
                add(found, name, version != NULL ? version : "", version != NULL, dash != NULL ? dash + 3 : "");
            }
        } else {
            static const char *const repo[] = { "dnf", "-q", "repoquery", "--latest-limit=1", "--qf",
                                                "%{name}\t%{evr}\t%{summary}\n", NULL };

            argv = arguments(repo);
            if (kind == NEMA_FIND_SEARCH) {
                GString *clean = g_string_new("*");

                for (const char *p = text; *p != '\0'; p++)
                    if (g_ascii_isalnum(*p) || strchr("@._+-", *p) != NULL)
                        g_string_append_c(clean, *p);
                g_string_append_c(clean, '*');
                glob = g_string_free(clean, FALSE);
                g_ptr_array_add(argv, glob);
            } else {
                for (guint i = 0; i < wanted->len; i++)
                    g_ptr_array_add(argv, g_ptr_array_index(wanted, i));
            }
            output = query(run, data, argv);
            found = nema_parse_table(output, versions);
        }
        g_ptr_array_unref(have);
    }
    g_ptr_array_free(argv, TRUE);
    return keep(found, kind, wanted);
}
