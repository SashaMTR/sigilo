#ifndef SIG_ZIP_H
#define SIG_ZIP_H
#include <stddef.h>
/* Extracts an IPA (zip) into dest_dir. 0 ok, <0 error. */
int sig_unzip(const char *zip_path, const char *dest_dir);
/* Creates an IPA from base_dir (arcnames relative to base_dir). 0 ok, <0 error. */
int sig_zip_dir(const char *base_dir, const char *out_zip);
/* Reads Payload/<App>.app/Info.plist from an IPA without extracting it (malloc'd). */
char *sig_read_app_info(const char *zip_path, size_t *out_n);
#endif
