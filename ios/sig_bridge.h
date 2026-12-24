#ifndef SIG_BRIDGE_H
#define SIG_BRIDGE_H
#import <Foundation/Foundation.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
int zsign(NSString *app, NSString *prov, NSString *key, NSString *pass, NSString *entitlement,
          NSString *bundleid, NSString *displayname, NSString *bundleversion,
          bool adhoc, bool excludeprovion, void (^completionHandler)(BOOL success));
bool InjectDyLib(NSString *filePath, NSString *dylibPath, bool weakInject);
bool sig_p12_check(const char *file, const char *pass, char *err, size_t errlen);
#ifdef __cplusplus
}
#endif
#endif
