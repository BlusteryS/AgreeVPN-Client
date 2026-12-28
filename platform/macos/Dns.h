#pragma once
#include <SystemConfiguration/SystemConfiguration.h>

class Dns {
    SCDynamicStoreRef store = nullptr;

  public:
    bool enable() {
        reset();
        store = SCDynamicStoreCreate(nullptr, CFSTR("AgreeVPN"), nullptr, nullptr);
        if (!store)
            return false;
        const void *servers[] = {CFSTR("172.31.253.1")};
        const void *domains[] = {CFSTR("")};
        auto addresses = CFArrayCreate(nullptr, servers, 1, &kCFTypeArrayCallBacks);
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
        if (!ok) {
            CFRelease(store);
            store = nullptr;
        }
        return ok;
    }
    void reset() {
        if (store) {
            SCDynamicStoreRemoveValue(store, CFSTR("State:/Network/Service/AgreeVPN/DNS"));
            CFRelease(store);
            store = nullptr;
        }
    }
    ~Dns() { reset(); }
};
