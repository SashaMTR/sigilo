#ifndef SIG_OTA_SERVER_H
#define SIG_OTA_SERVER_H
#include <stddef.h>
// Serves the IPA over plain HTTP on 127.0.0.1 and returns the loopback URL in url_out.
int sig_ota_start(const char *ipa_path, const char *bundle_id, const char *version, const char *title, char *url_out, size_t url_len);
void sig_ota_stop(void);
int sig_ota_delivered(void);
#endif
