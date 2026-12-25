#ifndef SIG_ZIP_H
#define SIG_ZIP_H
#include <stddef.h>
/* Progress callback: fraction in [0, 1]. Called from worker threads for zip. */
typedef void (*sig_progress_fn)(void *ctx, double fraction);
/* Extracts an IPA (zip) into dest_dir. 0 ok, <0 error. */
int sig_unzip(const char *zip_path, const char *dest_dir);
int sig_unzip_progress(const char *zip_path, const char *dest_dir, sig_progress_fn fn, void *ctx);
/* Creates an IPA from base_dir (arcnames relative to base_dir). 0 ok, <0 error. */
int sig_zip_dir(const char *base_dir, const char *out_zip);
int sig_zip_dir_progress(const char *base_dir, const char *out_zip, sig_progress_fn fn, void *ctx);
/* Same as sig_zip_dir_progress, but unchanged files not modified by signing are copied
   as raw compressed entries from src_zip (skips deflate, keeps original size). */
int sig_zip_dir_progress_src(const char *base_dir, const char *out_zip, const char *src_zip, sig_progress_fn fn, void *ctx);
/* Reads Payload/<App>.app/Info.plist from an IPA without extracting it (malloc'd). */
char *sig_read_app_info(const char *zip_path, size_t *out_n);
#endif
