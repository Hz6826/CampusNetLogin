#include "MacActivationPolicy.h"

#import <AppKit/AppKit.h>

void setMacBackgroundMode(bool background) {
    const NSApplicationActivationPolicy policy = background
        ? NSApplicationActivationPolicyAccessory
        : NSApplicationActivationPolicyRegular;
    if ([NSApp activationPolicy] != policy) {
        [NSApp setActivationPolicy:policy];
    }
}
