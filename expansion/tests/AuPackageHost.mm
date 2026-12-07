// SPDX-License-Identifier: GPL-2.0-or-later
#include "NativePackageHost.h"
#import <AppKit/AppKit.h>
#import <AudioToolbox/AudioToolbox.h>
#import <AudioUnit/AUCocoaUIView.h>
#import <CoreAudioKit/AUGenericView.h>

using namespace package_host;
namespace {
void ok(OSStatus result, const char* action) {
    check(result == noErr, std::string(action) + " status=" + std::to_string(result));
}
NSData* asData(const Bytes& bytes) {
    return [NSData dataWithBytes:bytes.data() length:bytes.size()];
}
Bytes getBytes(NSData* data) {
    check(data && [data length] > 0, "empty state data");
    auto ptr = static_cast<const char*>([data bytes]);
    return {ptr,ptr+[data length]};
}
NSDictionary* getClassInfo(AudioUnit unit) {
    CFPropertyListRef value = nullptr;
    UInt32 size = sizeof(value);
    ok(AudioUnitGetProperty(unit,kAudioUnitProperty_ClassInfo,kAudioUnitScope_Global,0,&value,&size),"get class info");
    check(value && CFGetTypeID(value) == CFDictionaryGetTypeID(), "class info dictionary");
    return [(NSDictionary*)value autorelease];
}
void restore(AudioUnit unit, const Bytes& bytes, bool project) {
    NSDictionary* dict = [NSPropertyListSerialization propertyListWithData:asData(bytes)
        options:NSPropertyListImmutable format:nullptr error:nullptr];
    check([dict isKindOfClass:[NSDictionary class]], "invalid preset/project property list");
    CFPropertyListRef value = (CFDictionaryRef)dict;
    ok(AudioUnitSetProperty(unit,project ? kAudioUnitProperty_ClassInfoFromDocument : kAudioUnitProperty_ClassInfo,
                            kAudioUnitScope_Global,0,&value,sizeof(value)), "restore class info");
}
void checkEditor(AudioUnit unit, const fs::path& expected) {
    // The Steinberg AU wrapper may advertise a Cocoa view factory even when
    // the nested controller offers no IPlugView. Instantiate the view factory.
    AudioUnitCocoaViewInfo viewInfo{};
    UInt32 size = sizeof(viewInfo);
    ok(AudioUnitGetProperty(unit,kAudioUnitProperty_CocoaUI,kAudioUnitScope_Global,0,&viewInfo,&size), "Cocoa UI factory");
    NSURL* url = [(NSURL*)viewInfo.mCocoaAUViewBundleLocation autorelease];
    NSString* name = [(NSString*)viewInfo.mCocoaAUViewClass[0] autorelease];
    check(url && name, "missing view bundle location or class");
    check(fs::equivalent([[url path] fileSystemRepresentation],expected), "registered AU path mismatch");
    NSBundle* bundle = [NSBundle bundleWithURL:url];
    check([bundle load], "load Cocoa view bundle");
    Class cls = [bundle classNamed:name];
    if (!cls) cls = NSClassFromString(name);
    check(cls && [cls instancesRespondToSelector:@selector(uiViewForAudioUnit:withSize:)], "view factory class");
    id<AUCocoaUIBase> factory = [[(id)[cls alloc] init] autorelease];
    std::cout << "AU call custom Cocoa factory\n";
    NSView* view = [factory uiViewForAudioUnit:unit withSize:NSMakeSize(600,400)];
    std::cout << "AU create system generic view\n";
    AUGenericView* generic = [[[AUGenericView alloc] initWithAudioUnit:unit] autorelease];
    check(generic != nil, "generic AU parameter view unavailable");
    std::cout << "registered_component=" << [[url path] fileSystemRepresentation]
              << " custom_view=" << (view ? "created" : "unavailable") << " AUGenericView=created\n";
}

void render(AudioUnit unit, const Run& run) {
    Audio audio;
    std::array<float,Block> left{},right{};
    struct StereoList { UInt32 count; AudioBuffer buffer[2]; } list{};
    static_assert(offsetof(StereoList,buffer) == offsetof(AudioBufferList,mBuffers));
    list.count = 2;
    for (int b = 0; b < Blocks; ++b) {
        if (b == 0) ok(MusicDeviceMIDIEvent(unit,0x90,60,102,0), "note on");
        if (b == Blocks/2) ok(MusicDeviceMIDIEvent(unit,0x80,60,0,0), "note off");
        AudioTimeStamp stamp{};
        stamp.mFlags = kAudioTimeStampSampleTimeValid;
        stamp.mSampleTime = b*Block;
        left.fill(0); right.fill(0);
        list.buffer[0] = {1,UInt32(sizeof(left)),left.data()};
        list.buffer[1] = {1,UInt32(sizeof(right)),right.data()};
        AudioUnitRenderActionFlags flags = 0;
        ok(AudioUnitRender(unit,&flags,&stamp,0,Block,reinterpret_cast<AudioBufferList*>(&list)), "render");
        check(list.buffer[0].mDataByteSize == sizeof(left) && list.buffer[1].mDataByteSize == sizeof(right),
              "short AU audio buffer");
        audio.append(static_cast<float*>(list.buffer[0].mData), static_cast<float*>(list.buffer[1].mData));
    }
    audio.finish(run,"au");
}
}

int main(int argc,char** argv) {
    @autoreleasepool {
        try {
            std::cout << std::unitbuf;
            Run run(argc,argv);
            std::cout << "AU open AppKit session\n";
            [NSApplication sharedApplication];
            AudioComponentDescription desc{};
            desc.componentType = kAudioUnitType_MusicDevice;
            desc.componentSubType = 0x5873326b; // Xs2k
            desc.componentManufacturer = 0x50686f73; // Phos
            auto component = AudioComponentFindNext(nullptr,&desc);
            check(component && !AudioComponentFindNext(component,&desc), "expected one registered Xsynth 2000 AU");
            AudioUnit unit = nullptr;
            std::cout << "AU instantiate component\n";
            ok(AudioComponentInstanceNew(component,&unit),"instantiate AU");
            AudioStreamBasicDescription stream{};
            stream.mSampleRate = Rate;
            stream.mFormatID = kAudioFormatLinearPCM;
            stream.mFormatFlags = kAudioFormatFlagsNativeFloatPacked | kAudioFormatFlagIsNonInterleaved;
            stream.mBytesPerPacket = stream.mBytesPerFrame = sizeof(float);
            stream.mFramesPerPacket = 1;
            stream.mChannelsPerFrame = 2;
            stream.mBitsPerChannel = 32;
            ok(AudioUnitSetProperty(unit,kAudioUnitProperty_StreamFormat,kAudioUnitScope_Output,0,&stream,sizeof(stream)), "format");
            UInt32 maxFrames = Block;
            ok(AudioUnitSetProperty(unit,kAudioUnitProperty_MaximumFramesPerSlice,kAudioUnitScope_Global,0,&maxFrames,sizeof(maxFrames)), "maximum frames");
            std::cout << "AU initialize stream\n";
            ok(AudioUnitInitialize(unit),"initialize");
            std::cout << "AU read initial class info\n";
            auto original = getClassInfo(unit);
            auto before = getBytes([original objectForKey:@"Processor State"]);
            auto document = run.evidence/"au-project.plist";
            if (run.capture) {
                auto preset = read(run.preset);
                size_t flag = protectionOffset(before);
                for (char value : {char(!before[flag]),before[flag]}) {
                    auto initial = before;
                    initial[flag] = value;
                    NSMutableDictionary* initialDict = [NSMutableDictionary dictionaryWithDictionary:original];
                    [initialDict setObject:asData(initial) forKey:@"Processor State"];
                    CFPropertyListRef initialValue = (CFDictionaryRef)initialDict;
                    ok(AudioUnitSetProperty(unit,kAudioUnitProperty_ClassInfo,kAudioUnitScope_Global,0,&initialValue,sizeof(initialValue)), "initial protection state");
                    std::cout << "AU load preset with PROTECT=" << int(value) << '\n';
                    restore(unit,preset,false);
                    auto actual = getBytes([getClassInfo(unit) objectForKey:@"Processor State"]);
                    check(actual != initial && actual[protectionOffset(actual)] == value, "factory preset sound or protection");
                }
                std::cout << "factory_preserves_protect=off,on\n";
            } else {
                restore(unit,read(document),true);
            }
            auto dict = getClassInfo(unit);
            auto processor = getBytes([dict objectForKey:@"Processor State"]);
            check(before != processor, "preset/project left default processor state");
            compareOrSave(run,"au-processor.bin",processor);
            if (run.capture) {
                auto data = [NSPropertyListSerialization dataWithPropertyList:dict format:NSPropertyListBinaryFormat_v1_0
                    options:0 error:nullptr];
                write(document,getBytes(data));
            }
            UInt32 size = 0;
            ok(AudioUnitGetPropertyInfo(unit,kAudioUnitProperty_ParameterList,kAudioUnitScope_Global,0,&size,nullptr), "parameter list");
            check(size > 0 && size % sizeof(AudioUnitParameterID) == 0, "empty parameter list");
            std::cout << "host_parameters=" << size/sizeof(AudioUnitParameterID) << '\n';
            std::cout << "AU render stereo\n";
            render(unit,run);
            std::cout << "AU instantiate editor\n";
            @autoreleasepool { checkEditor(unit,run.bundle); }
            std::cout << "AU dispose\n";
            ok(AudioUnitUninitialize(unit),"uninitialize");
            ok(AudioComponentInstanceDispose(unit),"dispose");
            return 0;
        } catch (const std::exception& e) {
            std::cerr << "FAIL " << e.what() << '\n'; return 1;
        }
    }
}
