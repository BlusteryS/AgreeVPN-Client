#pragma once
#include <SystemConfiguration/SystemConfiguration.h>

class Dns {
    SCDynamicStoreRef store = nullptr;

  public:
    bool enable() {
        store = SCDynamicStoreCreate(nullptr, CFSTR("AgreeVPN"), nullptr, nullptr);
        if (!store)
            return false;
        const void *servers[] = {CFSTR("1.1.1.1"), CFSTR("8.8.8.8")};
        const void *domains[] = {CFSTR("")};
        auto addresses = CFArrayCreate(nullptr, servers, 2, &kCFTypeArrayCallBacks);
        auto matches = CFArrayCreate(nullptr, domains, 1, &kCFTypeArrayCallBacks);
        const void *keys[] = {kSCPropNetDNSServerAddresses, kSCPropNetDNSSupplementalMatchDomains};
        const void *values[] = {addresses, matches};
        auto config = CFDictionaryCreate(nullptr, keys, values, 2, &kCFTypeDictionaryKeyCallBacks,
                                         &kCFTypeDictionaryValueCallBacks);
        auto ok =
            SCDynamicStoreAddTemporaryValue(store, CFSTR("State:/Network/Service/AgreeVPN/DNS"), config);
        CFRelease(config);
        CFRelease(addresses);
        CFRelease(matches);
        return ok;
    }
    ~Dns() {
        if (store)
            CFRelease(store);
    }
};
