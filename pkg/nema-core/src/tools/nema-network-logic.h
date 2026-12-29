/* Reading nmcli -t output and building its commands. */
#ifndef NEMA_NETWORK_LOGIC_H
#define NEMA_NETWORK_LOGIC_H

#include <glib.h>

typedef struct {
    char *ssid;
    gboolean used, secure;
    long signal;
} NemaWifi;

typedef struct {
    char *uuid, *name; /* wired: name of the connection; wifi: the device */
} NemaLink;

/* Split one line at ':'; ':' and '\' inside a value are escaped with '\'. */
GPtrArray *nema_nmcli_fields(const char *line);
/* IN-USE,SIGNAL,SECURITY,SSID: one NemaWifi per network, connected first. */
GPtrArray *nema_parse_wifi(const char *text);
/* UUID,TYPE,DEVICE,NAME of active connections; two arrays of NemaLink. */
void nema_parse_active(const char *text, GPtrArray **wired, GPtrArray **wifi);
gboolean nema_needs_password(const char *error);
/* The connect command (static strings and ssid are not copied). A password is
 * only announced with --ask: it goes to standard input. */
GPtrArray *nema_connect_argv(const char *ssid, gboolean with_password);

#endif
