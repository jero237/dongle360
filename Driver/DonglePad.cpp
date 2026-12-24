#include <DriverKit/DriverKit.h>
#include <HIDDriverKit/HIDDriverKit.h>
#include "DonglePad.h"
#include "DongleSlot.h"
#include "Protocol.h"

struct DonglePad_IVars {
    DongleSlot *slot;
};

// Describes the report that x360::translate() writes, the way an Xbox Wireless Controller does.
static const uint8_t kDescriptor[] = {
    0x05, 0x01, 0x09, 0x05, 0xA1, 0x01, 0x85, 0x01,   // Gamepad, report 1
    // Bytes 1-8: left stick X and Y, right stick X and Y, 0...65535
    0x15, 0x00, 0x27, 0xFF, 0xFF, 0x00, 0x00, 0x75, 0x10, 0x95, 0x02,
    0x09, 0x01, 0xA1, 0x00, 0x09, 0x30, 0x09, 0x31, 0x81, 0x02, 0xC0,
    0x09, 0x01, 0xA1, 0x00, 0x09, 0x32, 0x09, 0x35, 0x81, 0x02, 0xC0,
    // Bytes 9-12: left and right trigger, 0...1023, 6 unused bits after each
    0x05, 0x02, 0x26, 0xFF, 0x03, 0x95, 0x01,
    0x09, 0xC5, 0x75, 0x0A, 0x81, 0x02, 0x75, 0x06, 0x81, 0x03,
    0x09, 0xC4, 0x75, 0x0A, 0x81, 0x02, 0x75, 0x06, 0x81, 0x03,
    // Byte 13: D-pad, 1...8 clockwise from up, anything else is released
    0x05, 0x01, 0x09, 0x39, 0x15, 0x01, 0x25, 0x08, 0x35, 0x00, 0x46, 0x3B, 0x01, 0x65, 0x14,
    0x75, 0x04, 0x81, 0x42, 0x81, 0x03, 0x45, 0x00, 0x65, 0x00,
    // Bytes 14-15: 15 buttons and an unused bit
    0x05, 0x09, 0x19, 0x01, 0x29, 0x0F, 0x15, 0x00, 0x25, 0x01,
    0x75, 0x01, 0x95, 0x0F, 0x81, 0x02, 0x95, 0x01, 0x81, 0x03,
    // Byte 16: Back and 7 unused bits
    0x05, 0x0C, 0x0A, 0x24, 0x02, 0x81, 0x02, 0x75, 0x07, 0x81, 0x03,
    // Report 3, from games: rumble, 8 bytes
    0x05, 0x0F, 0x09, 0x21, 0x85, 0x03, 0xA1, 0x02,
    0x09, 0x97, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x95, 0x08, 0x91, 0x02, 0xC0,
    0xC0,
};

bool DonglePad::init() {
    if (!super::init()) return false;
    ivars = IONewZero(DonglePad_IVars, 1);
    return ivars != nullptr;
}

void DonglePad::free() {
    if (ivars) {
        OSSafeReleaseNULL(ivars->slot);
        IOSafeDeleteNULL(ivars, DonglePad_IVars, 1);
    }
    super::free();
}

bool DonglePad::handleStart(IOService *provider) {
    ivars->slot = OSDynamicCast(DongleSlot, provider);
    if (!ivars->slot) return false;
    ivars->slot->retain();
    return super::handleStart(provider);
}

OSDictionary *DonglePad::newDeviceDescription() {
    auto description = OSDictionary::withCapacity(10);
    if (!description) return nullptr;
    // macOS picks its Xbox support by these two numbers: an Xbox Wireless Controller. That
    // support ignores controllers that say they are on USB, so we give no "Transport".
    OSDictionarySetUInt64Value(description, "VendorID", 0x045E);
    OSDictionarySetUInt64Value(description, "ProductID", 0x02FD);
    OSDictionarySetUInt64Value(description, "LocationID", 0x36000000 + ivars->slot->Number());
    OSDictionarySetStringValue(description, "Manufacturer", "Microsoft");
    OSDictionarySetStringValue(description, "Product", "Xbox 360 Wireless Controller");
    OSDictionarySetValue(description, "RegisterService", kOSBooleanTrue);
    return description;
}

OSData *DonglePad::newReportDescriptor() {
    return OSData::withBytes(kDescriptor, sizeof(kDescriptor));
}

// A game wants rumble.
kern_return_t DonglePad::setReport(IOMemoryDescriptor *report, IOHIDReportType reportType,
                                   IOOptionBits options, uint32_t completionTimeout,
                                   OSAction *action) {
    if (reportType != kIOHIDReportTypeOutput) return kIOReturnUnsupported;

    IOMemoryMap *map = nullptr;
    kern_return_t ret = report->CreateMapping(0, 0, 0, 0, 0, &map);
    if (ret != kIOReturnSuccess) return ret;
    uint64_t length = map->GetLength();
    uint8_t strong, weak;
    if (x360::readRumble((const uint8_t *)map->GetAddress(), length, &strong, &weak)) {
        ivars->slot->SetRumble(strong, weak);
    } else {
        ret = kIOReturnUnsupported;
    }
    OSSafeReleaseNULL(map);
    if (ret == kIOReturnSuccess && action) CompleteReport(action, ret, (uint32_t)length);
    return ret;
}
