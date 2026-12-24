#include <DriverKit/DriverKit.h>
#include <USBDriverKit/USBDriverKit.h>
#include "DongleReceiver.h"

kern_return_t IMPL(DongleReceiver, Start) {
    kern_return_t ret = Start(provider, SUPERDISPATCH);
    if (ret != kIOReturnSuccess) return ret;

    auto device = OSDynamicCast(IOUSBHostDevice, provider);
    if (!device) return kIOReturnBadArgument;

    ret = device->Open(this, 0, 0);
    if (ret != kIOReturnSuccess) return ret;

    ret = kIOReturnNotFound;
    if (auto config = device->CopyConfigurationDescriptor((uint8_t)0)) {
        ret = device->SetConfiguration(config->bConfigurationValue, true);
        IOUSBHostFreeDescriptor(config);
    }
    if (ret != kIOReturnSuccess) device->Close(this, 0);
    return ret;
}

kern_return_t IMPL(DongleReceiver, Stop) {
    if (auto device = OSDynamicCast(IOUSBHostDevice, provider)) device->Close(this, 0);
    return Stop(provider, SUPERDISPATCH);
}
