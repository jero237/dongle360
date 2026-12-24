#include <DriverKit/DriverKit.h>
#include <os/log.h>
#include <USBDriverKit/USBDriverKit.h>
#include "DongleSlot.h"
#include "DonglePad.h"
#include "Protocol.h"

struct DongleSlot_IVars {
    IODispatchQueue *queue;           // everything below is only touched on this queue
    IOUSBHostInterface *interface;
    IOUSBHostPipe *inPipe, *outPipe;
    IOBufferMemoryDescriptor *inBuffer, *outBuffer, *reportBuffer;
    uint8_t *in, *out, *report;       // the bytes inside those buffers
    OSAction *readDone, *writeDone;
    DonglePad *pad;                   // only while a controller is connected
    uint32_t number;                  // 0...3
    bool stopping;

    // Commands waiting to be sent. Only the newest of each kind matters.
    bool writing, askPresence, sendLight, sendRumble;
    uint8_t strong, weak;
};

bool DongleSlot::init() {
    if (!super::init()) return false;
    ivars = IONewZero(DongleSlot_IVars, 1);
    return ivars != nullptr;
}

void DongleSlot::free() {
    if (ivars) {
        OSSafeReleaseNULL(ivars->pad);
        OSSafeReleaseNULL(ivars->readDone);
        OSSafeReleaseNULL(ivars->writeDone);
        OSSafeReleaseNULL(ivars->inBuffer);
        OSSafeReleaseNULL(ivars->outBuffer);
        OSSafeReleaseNULL(ivars->reportBuffer);
        OSSafeReleaseNULL(ivars->inPipe);
        OSSafeReleaseNULL(ivars->outPipe);
        OSSafeReleaseNULL(ivars->interface);
        OSSafeReleaseNULL(ivars->queue);
        IOSafeDeleteNULL(ivars, DongleSlot_IVars, 1);
    }
    super::free();
}

uint32_t DongleSlot::Number() { return ivars->number; }

// MARK: - Start and stop

kern_return_t IMPL(DongleSlot, Start) {
    kern_return_t ret = Start(provider, SUPERDISPATCH);
    if (ret != kIOReturnSuccess) return ret;

    ret = OpenPipes(provider);
    if (ret != kIOReturnSuccess) {
        if (ivars->interface) ivars->interface->Close(this, 0);
        return ret;
    }
    Read();
    ivars->askPresence = true;   // a controller may already be on
    Write();
    return kIOReturnSuccess;
}

kern_return_t DongleSlot::OpenPipes(IOService *provider) {
    auto interface = OSDynamicCast(IOUSBHostInterface, provider);
    if (!interface) return kIOReturnBadArgument;

    kern_return_t ret = CopyDispatchQueue(kIOServiceDefaultQueueName, &ivars->queue);
    if (ret != kIOReturnSuccess) return ret;
    ret = interface->Open(this, 0, nullptr);
    if (ret != kIOReturnSuccess) return ret;
    interface->retain();
    ivars->interface = interface;

    // Find the slot's two endpoints: one for packets in, one for commands out.
    auto config = interface->CopyConfigurationDescriptor();
    if (!config) return kIOReturnNotFound;
    if (auto description = interface->GetInterfaceDescriptor(config)) {
        ivars->number = (description->bInterfaceNumber / 2) % 4;   // odd ones are headsets
        const IOUSBDescriptorHeader *last = nullptr;
        while (auto endpoint = IOUSBGetNextEndpointDescriptor(config, description, last)) {
            bool isIn = IOUSBGetEndpointDirection(endpoint) == kIOUSBEndpointDirectionIn;
            auto pipe = isIn ? &ivars->inPipe : &ivars->outPipe;
            if (!*pipe) interface->CopyPipe(IOUSBGetEndpointAddress(endpoint), pipe);
            last = (const IOUSBDescriptorHeader *)endpoint;
        }
    }
    IOUSBHostFreeDescriptor(config);
    if (!ivars->inPipe || !ivars->outPipe) return kIOReturnNotFound;

    // Three buffers, reused forever. 64 bytes is the most a slot can send at once.
    IOAddressSegment range = {};
    ret = interface->CreateIOBuffer(kIOMemoryDirectionInOut, 64, &ivars->inBuffer);
    if (ret != kIOReturnSuccess) return ret;
    ivars->inBuffer->GetAddressRange(&range);
    ivars->in = (uint8_t *)range.address;

    ret = interface->CreateIOBuffer(kIOMemoryDirectionInOut, x360::kCommandSize, &ivars->outBuffer);
    if (ret != kIOReturnSuccess) return ret;
    ivars->outBuffer->GetAddressRange(&range);
    ivars->out = (uint8_t *)range.address;

    ret = IOBufferMemoryDescriptor::Create(kIOMemoryDirectionInOut, x360::kReportSize, 0,
                                           &ivars->reportBuffer);
    if (ret != kIOReturnSuccess) return ret;
    ivars->reportBuffer->SetLength(x360::kReportSize);
    ivars->reportBuffer->GetAddressRange(&range);
    ivars->report = (uint8_t *)range.address;

    ret = CreateActionReadDone(0, &ivars->readDone);
    if (ret != kIOReturnSuccess) return ret;
    return CreateActionWriteDone(0, &ivars->writeDone);
}

kern_return_t IMPL(DongleSlot, Stop) {
    ivars->stopping = true;
    OSSafeReleaseNULL(ivars->pad);   // macOS already removed it; it also holds on to us

    // Finish only once no read or write can call back into us.
    __block _Atomic uint32_t waiting = 1;
    void (^finish)(void) = ^{
        if (__c11_atomic_fetch_sub(&waiting, 1U, __ATOMIC_ACQ_REL) > 1) return;
        if (ivars->interface) ivars->interface->Close(this, 0);
        Stop(provider, SUPERDISPATCH);
        this->release();
    };
    this->retain();
    if (ivars->inPipe) ivars->inPipe->Abort(0, kIOReturnAborted, this);
    if (ivars->outPipe) ivars->outPipe->Abort(0, kIOReturnAborted, this);
    OSAction *actions[] = {ivars->readDone, ivars->writeDone};
    for (OSAction *action : actions) {
        if (!action) continue;
        __c11_atomic_fetch_add(&waiting, 1U, __ATOMIC_ACQ_REL);
        if (action->Cancel(finish) != kIOReturnSuccess) finish();
    }
    finish();
    return kIOReturnSuccess;
}

// MARK: - Packets in

void DongleSlot::Read() {
    if (ivars->stopping) return;
    if (ivars->inPipe->AsyncIO(ivars->inBuffer, 64, ivars->readDone, 0) != kIOReturnSuccess) {
        ReadLater();
    }
}

// Reads can fail when the Mac sleeps or the dongle is being unplugged. Keep trying, slowly,
// until it works again or macOS stops us.
void DongleSlot::ReadLater() {
    this->retain();
    ivars->queue->DispatchAsync(^{
        IOSleep(100);
        Read();
        this->release();
    });
}

void IMPL(DongleSlot, ReadDone) {
    if (ivars->stopping) return;
    if (status != kIOReturnSuccess) {
        os_log(OS_LOG_DEFAULT, "dongle360: slot %u read error 0x%x", ivars->number + 1, status);
        ivars->inPipe->ClearStall(false);
        ReadLater();
        return;
    }
    switch (x360::read(ivars->in, actualByteCount)) {
        case x360::Event::Input:
            Connect();   // a controller that sends input is connected
            if (ivars->pad) {
                x360::translate(ivars->report, ivars->in);
                ivars->pad->handleReport(completionTimestamp, ivars->reportBuffer, x360::kReportSize);
            }
            break;
        case x360::Event::Connected: Connect(); break;
        case x360::Event::Disconnected: Disconnect(); break;
        case x360::Event::None: break;
    }
    Read();
}

void DongleSlot::Connect() {
    if (ivars->pad) return;
    IOService *service = nullptr;
    if (Create(this, "PadProperties", &service) != kIOReturnSuccess) return;
    ivars->pad = OSDynamicCast(DonglePad, service);
    if (!ivars->pad) {
        OSSafeReleaseNULL(service);
        return;
    }
    os_log(OS_LOG_DEFAULT, "dongle360: controller %u connected", ivars->number + 1);
    ivars->sendLight = true;
    Write();
}

void DongleSlot::Disconnect() {
    if (!ivars->pad) return;
    ivars->pad->Terminate(0);
    OSSafeReleaseNULL(ivars->pad);
    ivars->sendLight = ivars->sendRumble = false;
    os_log(OS_LOG_DEFAULT, "dongle360: controller %u disconnected", ivars->number + 1);
}

// MARK: - Commands out

void DongleSlot::SetRumble(uint8_t strong, uint8_t weak) {
    this->retain();
    ivars->queue->DispatchAsync(^{
        ivars->strong = strong;
        ivars->weak = weak;
        ivars->sendRumble = true;
        Write();
        this->release();
    });
}

void DongleSlot::Write() {
    if (ivars->stopping || ivars->writing) return;
    if (ivars->askPresence) {
        ivars->askPresence = false;
        x360::askPresence(ivars->out);
    } else if (ivars->sendLight) {
        ivars->sendLight = false;
        x360::light(ivars->out, ivars->number);
    } else if (ivars->sendRumble) {
        ivars->sendRumble = false;
        x360::rumble(ivars->out, ivars->strong, ivars->weak);
    } else {
        return;
    }
    ivars->writing = ivars->outPipe->AsyncIO(ivars->outBuffer, x360::kCommandSize,
                                             ivars->writeDone, 0) == kIOReturnSuccess;
}

void IMPL(DongleSlot, WriteDone) {
    ivars->writing = false;
    if (status == kIOReturnSuccess) Write();
}
