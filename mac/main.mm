// Backdrop on macOS: what shared/core.cpp decides, done with what the Mac has. The picture sits in a window of its own just above the
// desktop picture and below the icons, one for each screen; the Mac's own video decoder draws it. The window with the library is the same
// page as on Windows, in the system's WebKit, and only exists while it is open.
#import <AVFoundation/AVFoundation.h>
#import <Carbon/Carbon.h>
#import <Cocoa/Cocoa.h>
#import <CoreImage/CoreImage.h>
#import <IOKit/ps/IOPowerSources.h>
#import <ImageIO/ImageIO.h>
#import <QuartzCore/QuartzCore.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#import <WebKit/WebKit.h>
#include <dlfcn.h>
#include <libproc.h>
#include <mach/mach_time.h>
#include <sys/sysctl.h>
#include <memory>
#include "../shared/core.h"
#include "../shared/line.h"
#include "../src/look.h"
#include "../src/version.h"
using bd::Settings;

static std::unique_ptr<bd::Core> core; static const bool test = getenv("BACKDROP_TEST") != nullptr;
static NSString* Ns(const std::string& s) { return [NSString stringWithUTF8String:s.c_str()] ?: @""; }
static std::string Str(NSString* s) { return s ? s.UTF8String : ""; }
static NSURL* File(const std::string& s) { return [NSURL fileURLWithFileSystemRepresentation:s.c_str() isDirectory:NO relativeToURL:nil]; }
static std::string Of(const Settings& s, const char* k, const char* d = "") { auto i = s.find(k); return i == s.end() ? d : i->second; }
static void Main(dispatch_block_t f) { dispatch_async(dispatch_get_main_queue(), f); }
static NSColor* Plain(NSColor* c, NSAppearanceName n) { __block NSColor* o = nil; [[NSAppearance appearanceNamed:n] performAsCurrentDrawingAppearance:^{ o = [c colorUsingColorSpace:NSColorSpace.sRGBColorSpace]; }]; return o ?: NSColor.systemBlueColor; }

/* ---------- colours ---------- */
static CIContext* Colours() { static CIContext* c = [CIContext contextWithOptions:@{kCIContextWorkingColorSpace: NSNull.null, kCIContextOutputColorSpace: NSNull.null, kCIContextCacheIntermediates: @NO}]; return c; }          // the steps are meant for the colours as they are stored, like in the page's own preview
static CIImage* Tinted(CIImage* im, const std::vector<Step>& steps) {
  for (auto& s : steps) {
    CIFilter* f = [CIFilter filterWithName:@"CIColorMatrix"]; const float* m = s.m; [f setValue:im forKey:kCIInputImageKey];
    [f setValue:[CIVector vectorWithX:m[0] Y:m[1] Z:m[2] W:0] forKey:@"inputRVector"]; [f setValue:[CIVector vectorWithX:m[4] Y:m[5] Z:m[6] W:0] forKey:@"inputGVector"]; [f setValue:[CIVector vectorWithX:m[8] Y:m[9] Z:m[10] W:0] forKey:@"inputBVector"];
    [f setValue:[CIVector vectorWithX:0 Y:0 Z:0 W:1] forKey:@"inputAVector"]; [f setValue:[CIVector vectorWithX:m[3] Y:m[7] Z:m[11] W:0] forKey:@"inputBiasVector"]; im = [f.outputImage imageByApplyingFilter:@"CIColorClamp"];
  }
  return im;
}

/* ---------- one wallpaper on one screen ---------- */
@interface BDShow : NSObject
- (void)start:(const std::string&)file dress:(const Settings&)d size:(CGSize)size scale:(CGFloat)scale done:(void (^)(NSString* bad))done;
- (void)dress:(const Settings&)d;
- (void)go:(bool)on;
- (void)end;
@end
@implementation BDShow {
 @public CALayer* box;
  CALayer *turn, *picture; AVPlayerLayer *film, *oldFilm; AVQueuePlayer *player, *oldPlayer; AVPlayerLooper *looper, *oldLooper; AVURLAsset* asset; CGSize natural, room; CGFloat sharp; Settings dress; std::string from, look; bool going, over, told, watching, loaded; int version; void (^report)(NSString*);
}
- (void)tell:(NSString*)bad { if (told || over) return; told = true; report(bad); }
- (void)start:(const std::string&)file dress:(const Settings&)d size:(CGSize)size scale:(CGFloat)scale done:(void (^)(NSString*))done {
  from = file; dress = d; room = size; sharp = scale; report = done; box = [CALayer layer]; box.frame = CGRectMake(0, 0, size.width, size.height); box.masksToBounds = YES; box.backgroundColor = CGColorGetConstantColor(kCGColorBlack); box.opacity = 0; turn = [CALayer layer]; turn.frame = box.bounds; [box addSublayer:turn];
  if (bd::IsPicture(file)) return [self load];
  asset = [AVURLAsset URLAssetWithURL:File(file) options:@{AVURLAssetPreferPreciseDurationAndTimingKey: @YES}]; __weak BDShow* me = self;
  [asset loadValuesAsynchronouslyForKeys:@[@"playable", @"tracks", @"duration"] completionHandler:^{ Main(^{ BDShow* b = me; if (b) b->loaded = true; [b film]; }); }];
}
- (void)unwatch { if (!watching) return; watching = false; [film removeObserver:self forKeyPath:@"readyForDisplay"]; [looper removeObserver:self forKeyPath:@"status"]; [player removeObserver:self forKeyPath:@"currentItem.status"]; }
- (void)dropOld { [oldLooper disableLooping]; [oldPlayer pause]; [oldPlayer removeAllItems]; oldFilm.player = nil; [oldFilm removeFromSuperlayer]; oldFilm = nil; oldPlayer = nil; oldLooper = nil; }
/* the same video once more, from where it is now: the one that plays goes when the other one shows. Taking the colours off one that plays turns it black */
- (void)again {
  [self unwatch]; if (oldPlayer) { [looper disableLooping]; [player removeAllItems]; film.player = nil; [film removeFromSuperlayer]; } else { oldFilm = film; oldPlayer = player; oldLooper = looper; } film = nil; looper = nil; [self film];
}
- (void)film {
  if (over) return; AVAssetTrack* t = [asset tracksWithMediaType:AVMediaTypeVideo].firstObject; if (!t || !asset.playable) return [self tell:@"this Mac can't play it"];
  CGSize s = CGSizeApplyAffineTransform(t.naturalSize, t.preferredTransform); natural = CGSizeMake(fabs(s.width), fabs(s.height));
  AVPlayerItem* item = [AVPlayerItem playerItemWithAsset:asset]; player = [AVQueuePlayer queuePlayerWithItems:@[]]; player.preventsDisplaySleepDuringVideoPlayback = NO; player.allowsExternalPlayback = NO; player.automaticallyWaitsToMinimizeStalling = NO; player.muted = YES;
  __weak BDShow* me = self;
  [self tint:^(AVVideoComposition* c) {
    BDShow* b = me; if (!b || b->over) return; item.videoComposition = c; b->looper = [AVPlayerLooper playerLooperWithPlayer:b->player templateItem:item]; if (b->oldPlayer) [b->player seekToTime:b->oldPlayer.currentTime toleranceBefore:kCMTimeZero toleranceAfter:kCMTimeZero]; b->film = [AVPlayerLayer playerLayerWithPlayer:b->player]; b->film.videoGravity = AVLayerVideoGravityResize; [b->turn addSublayer:b->film]; [b place];
    b->watching = true; [b->film addObserver:b forKeyPath:@"readyForDisplay" options:NSKeyValueObservingOptionInitial context:nil]; [b->looper addObserver:b forKeyPath:@"status" options:NSKeyValueObservingOptionInitial context:nil]; [b->player addObserver:b forKeyPath:@"currentItem.status" options:0 context:nil]; [b run];
  }];
}
- (void)observeValueForKeyPath:(NSString*)k ofObject:(id)o change:(NSDictionary*)c context:(void*)x {
  __weak BDShow* me = self;
  Main(^{ BDShow* b = me; if (!b || b->over) return; if (b->looper.status == AVPlayerLooperStatusFailed || b->player.currentItem.status == AVPlayerItemStatusFailed) return [b tell:(b->looper.error ?: b->player.currentItem.error).localizedDescription ?: @"it stopped"]; if (b->film.readyForDisplay) { [b tell:nil]; [b dropOld]; } });
}
/* the colours of a video are changed on their way to the screen, and only if there is something to change */
- (void)tint:(void (^)(AVVideoComposition*))then {
  look = Of(dress, "look"); auto steps = ParseLook(look); if (steps.empty()) return then(nil); int mine = ++version; __weak BDShow* me = self;
  [AVVideoComposition videoCompositionWithAsset:asset applyingCIFiltersWithHandler:^(AVAsynchronousCIImageFilteringRequest* r) { [r finishWithImage:Tinted(r.sourceImage, steps) context:Colours()]; }
                              completionHandler:^(AVVideoComposition* c, NSError*) { Main(^{ BDShow* b = me; if (b && !b->over && b->version == mine) then(c); }); }];
}
- (void)load {                                                        // a picture, no larger than this screen can show
  look = Of(dress, "look"); auto steps = ParseLook(look); int mine = ++version; std::string f = from; double most = std::max(room.width, room.height) * sharp * std::clamp(atof(Of(dress, "zoom", "100").c_str()) / 100, 1., 2.); __weak BDShow* me = self;
  dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
    CGImageSourceRef s = CGImageSourceCreateWithURL((__bridge CFURLRef)File(f), nil); CGImageRef im = nil;
    if (s) { im = CGImageSourceCreateThumbnailAtIndex(s, 0, (__bridge CFDictionaryRef)@{(id)kCGImageSourceCreateThumbnailFromImageAlways: @YES, (id)kCGImageSourceCreateThumbnailWithTransform: @YES, (id)kCGImageSourceThumbnailMaxPixelSize: @(most * 1.8), (id)kCGImageSourceShouldCacheImmediately: @YES}); CFRelease(s); }
    if (im && !steps.empty()) { CIImage* t = Tinted([CIImage imageWithCGImage:im options:@{kCIImageColorSpace: NSNull.null}], steps); CGColorSpaceRef srgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB); CGImageRef n = [[CIContext contextWithOptions:@{kCIContextWorkingColorSpace: NSNull.null}] createCGImage:t fromRect:t.extent format:kCIFormatRGBA8 colorSpace:nil]; if (n) { CGImageRef tagged = CGImageCreateCopyWithColorSpace(n, srgb); CGImageRelease(im); im = tagged ?: CGImageRetain(n); CGImageRelease(n); } CGColorSpaceRelease(srgb); }
    Main(^{
      BDShow* b = me; if (b && !b->over && b->version == mine) { if (!im) [b tell:@"the picture can't be read"]; else { b->natural = CGSizeMake(CGImageGetWidth(im), CGImageGetHeight(im)); if (!b->picture) { b->picture = [CALayer layer]; b->picture.contentsGravity = kCAGravityResize; b->picture.minificationFilter = kCAFilterTrilinear; [b->turn addSublayer:b->picture]; } [CATransaction begin]; [CATransaction setDisableActions:YES]; b->picture.contents = (__bridge id)im; [CATransaction commit]; [b place]; [b tell:nil]; } }
      if (im) CGImageRelease(im);
    });
  });
}
- (void)place {
  auto b = bd::Place(natural.width, natural.height, room.width, room.height, dress); [CATransaction begin]; [CATransaction setDisableActions:YES]; CALayer* l = film ?: picture; l.frame = CGRectMake(b.x, room.height - b.y - b.h, b.w, b.h); turn.affineTransform = Of(dress, "flip") == "1" ? CGAffineTransformMakeScale(-1, 1) : CGAffineTransformIdentity; [CATransaction commit];
}
- (void)run { if (!player) return; double v = atof(Of(dress, "vol", "0").c_str()); player.muted = v <= 0; player.volume = (float)(v / 100); if (going) player.rate = (float)(std::clamp(atof(Of(dress, "speed", "100").c_str()), 25., 200.) / 100); else [player pause]; }
- (void)dress:(const Settings&)d {
  dress = d; if (Of(d, "look") != look) { if (!asset) return [self load]; if (!loaded) return; if (!looper) return [self film]; if (ParseLook(Of(d, "look")).empty()) return [self again]; NSArray* items = looper.loopingPlayerItems; void (^set)(AVVideoComposition*) = ^(AVVideoComposition* c) { for (AVPlayerItem* i in items) i.videoComposition = c; }; [self tint:set]; } [self place]; [self run];
}
- (void)go:(bool)on { if (on == going) return; going = on; [self run]; }
- (void)end {
  if (over) return; over = true; [self unwatch]; [self dropOld];
  [asset cancelLoading]; [looper disableLooping]; [player pause]; [player removeAllItems]; film.player = nil; [box removeFromSuperlayer]; looper = nil; player = nil; asset = nil;
}
@end

/* ---------- one screen ---------- */
@interface BDDesk : NSObject { @public NSWindow* window; BDShow *on, *next; CGDirectDisplayID number; CGRect frame; CGFloat scale; int hz; bool may; } @end
@implementation BDDesk
- (instancetype)init:(NSScreen*)s {
  self = [super init]; number = [s.deviceDescription[@"NSScreenNumber"] unsignedIntValue]; frame = s.frame; scale = s.backingScaleFactor; hz = (int)s.maximumFramesPerSecond;
  window = [[NSWindow alloc] initWithContentRect:frame styleMask:NSWindowStyleMaskBorderless backing:NSBackingStoreBuffered defer:NO]; window.level = CGWindowLevelForKey(kCGDesktopWindowLevelKey); window.releasedWhenClosed = NO; window.ignoresMouseEvents = YES; window.hasShadow = NO; window.opaque = NO; window.backgroundColor = NSColor.clearColor; window.canHide = NO; window.excludedFromWindowsMenu = YES; window.animationBehavior = NSWindowAnimationBehaviorNone;
  window.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorStationary | NSWindowCollectionBehaviorIgnoresCycle | NSWindowCollectionBehaviorFullScreenNone; window.contentView.wantsLayer = YES; [window setFrame:frame display:NO]; return self;
}
- (void)swap:(const std::string&)how {                                 // the new one comes in above the old one, which ends once it can't be seen any more
  BDShow *was = on, *now = next; on = now; next = nil; CALayer* l = now->box; [CATransaction begin]; [CATransaction setDisableActions:YES]; [window.contentView.layer addSublayer:l]; l.opacity = 1; [CATransaction commit]; [window orderFrontRegardless]; [now go:may];
  bool calm = NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion; double t = how == "none" ? 0 : how == "slow" ? 2.2 : how == "slide" ? .65 : .7; if (!t) return [was end];
  CABasicAnimation* a; if (how == "slide" && !calm) { a = [CABasicAnimation animationWithKeyPath:@"transform.translation.x"]; a.fromValue = @(frame.size.width); a.toValue = @0; a.timingFunction = [CAMediaTimingFunction functionWithControlPoints:.16f :1 :.3f :1]; } else { a = [CABasicAnimation animationWithKeyPath:@"opacity"]; a.fromValue = @0; a.toValue = @1; }
  a.duration = t; [CATransaction begin]; [CATransaction setCompletionBlock:^{ [was end]; }]; [l addAnimation:a forKey:@"in"]; [CATransaction commit];
}
- (void)clear { [next end]; next = nil; BDShow* was = on; on = nil; if (!was) return; [was go:false]; NSWindow* w = window; BDDesk* me = self; [CATransaction begin]; [CATransaction setCompletionBlock:^{ [was end]; if (!me->on) [w orderOut:nil]; }]; was->box.opacity = 0; CABasicAnimation* a = [CABasicAnimation animationWithKeyPath:@"opacity"]; a.fromValue = @1; a.toValue = @0; a.duration = .4; [was->box addAnimation:a forKey:@"out"]; [CATransaction commit]; }
- (void)end { [next end]; [on end]; next = on = nil; [window close]; }
@end

/* ---------- the window ---------- */
@interface BDWeb : WKWebView { @public NSEvent* pressed; NSArray<NSURL*>* dropped; } @end
@implementation BDWeb
- (void)mouseDown:(NSEvent*)e { pressed = e; [super mouseDown:e]; }
- (BOOL)performDragOperation:(id<NSDraggingInfo>)d { dropped = [d.draggingPasteboard readObjectsForClasses:@[NSURL.class] options:@{NSPasteboardURLReadingFileURLsOnlyKey: @YES}]; return [super performDragOperation:d]; }
@end
@interface BDApp : NSObject <NSApplicationDelegate, NSWindowDelegate, NSMenuDelegate, WKScriptMessageHandler, WKNavigationDelegate>
- (void)open; - (void)page:(const std::string&)json; - (void)rebuild; - (void)menuChanged; - (bool)word:(const std::string&)w rest:(const std::string&)rest;
@end
static BDApp* app;

/* ---------- what the shared part asks for ---------- */
static const char* kAgent = "io.github.muknan.backdrop";
static std::string Agent() { return Str(NSHomeDirectory()) + "/Library/LaunchAgents/" + kAgent + ".plist"; }
static std::string Hex(NSColor* c, NSColor* with, double k) { c = [c blendedColorWithFraction:k ofColor:with]; char b[8]; snprintf(b, sizeof b, "#%02x%02x%02x", (int)lround(c.redComponent * 255), (int)lround(c.greenComponent * 255), (int)lround(c.blueComponent * 255)); return b; }
static OSStatus Pressed(EventHandlerCallRef, EventRef e, void*) { EventHotKeyID id; GetEventParameter(e, kEventParamDirectObject, typeEventHotKeyID, nullptr, sizeof id, nullptr, &id); static const char* names[]{"next", "prev", "pause", "open", "mute", "onoff"}; if (id.id < 6) core->Shortcut(names[id.id]); return noErr; }

struct Mac : bd::Os {
  NSMutableArray<BDDesk*>* desks = [NSMutableArray array]; NSTimer* timers[bd::T_COUNT]{}; std::map<std::string, EventHotKeyRef> keys; id<NSObject> awake; std::string coming; int waiting = 0, round = 0;
  std::string Name() override { return "mac"; }
  std::string Can() override { return "{\"front\":true,\"cover\":true,\"tray\":true}"; }
  std::string System() override { char m[64]{}; size_t n = sizeof m; sysctlbyname("hw.model", m, &n, nullptr, 0); return "macOS " + Str(NSProcessInfo.processInfo.operatingSystemVersionString) + ", " + m; }
  void After(bd::Timer t, int ms) override { [timers[t] invalidate]; timers[t] = [NSTimer timerWithTimeInterval:ms / 1000. repeats:NO block:^(NSTimer*) { timers[t] = nil; core->Tick(t); }]; timers[t].tolerance = ms / 10000.; [NSRunLoop.mainRunLoop addTimer:timers[t] forMode:NSRunLoopCommonModes]; }
  void Never(bd::Timer t) override { [timers[t] invalidate]; timers[t] = nil; }
  std::vector<bd::Screen> Screens() override { std::vector<bd::Screen> o; for (BDDesk* d in desks) o.push_back({(int)lround(d->frame.size.width * d->scale), (int)lround(d->frame.size.height * d->scale), d->hz, o.empty(), d->window.visible && !(d->window.occlusionState & NSWindowOcclusionStateVisible)}); return o; }
  void Look() { NSMutableArray* now = [NSMutableArray array]; for (NSScreen* s in NSScreen.screens) [now addObject:[[BDDesk alloc] init:s]]; for (BDDesk* d in desks) [d end]; [desks setArray:now]; }

  static Settings For(const Settings& d, bool first) { Settings o = d; if (!first) o["vol"] = "0"; return o; }          // sound comes from one screen only
  void Show(const std::string& file, const Settings& d) override {
    const std::string f = file; Drop(); coming = f; waiting = (int)desks.count; int mine = ++round; std::string how = Of(d, "change", "fade"); bool first = true;
    for (BDDesk* k in desks) {
      k->next = [[BDShow alloc] init];
      [k->next start:f dress:For(d, first) size:k->frame.size scale:k->scale done:^(NSString* bad) { if (mine != round) return; if (bad) { round++; coming.clear(); return core->Failed(f, Str(bad)); } if (--waiting) return; coming.clear(); for (BDDesk* x in desks) [x swap:how]; core->Ready(f); }]; first = false;
    }
  }
  void Drop() override { round++; coming.clear(); for (BDDesk* k in desks) { [k->next end]; k->next = nil; } }
  void Dress(const Settings& d) override { bool first = true; for (BDDesk* k in desks) { [(coming.empty() ? k->on : k->next) dress:For(d, first)]; first = false; } }
  void Run(const std::vector<bool>& may) override {
    size_t i = 0; bool any = false; for (BDDesk* k in desks) { k->may = i < may.size() && may[i]; any |= k->may && k->on; [k->on go:k->may]; i++; }
    if (any && !awake) awake = [NSProcessInfo.processInfo beginActivityWithOptions:NSActivityUserInitiatedAllowingIdleSystemSleep reason:@"The wallpaper plays"]; else if (!any && awake) { [NSProcessInfo.processInfo endActivity:awake]; awake = nil; }
  }
  void Clear() override { round++; coming.clear(); for (BDDesk* k in desks) [k clear]; }

  void Page(const std::string& j) override { [app page:j]; }
  bool Window(const std::string& w, const std::string& rest) override { return [app word:w rest:rest]; }
  void OpenWindow() override { [app open]; }
  std::string Looks() override {
    NSAppearanceName n = [NSApp.effectiveAppearance bestMatchFromAppearancesWithNames:@[NSAppearanceNameAqua, NSAppearanceNameDarkAqua]]; NSColor *a = NSColor.controlAccentColor, *w = [NSColor colorWithSRGBRed:1 green:1 blue:1 alpha:1], *k = [NSColor colorWithSRGBRed:0 green:0 blue:0 alpha:1]; bool dark = [[NSUserDefaults.standardUserDefaults stringForKey:@"AppleInterfaceStyle"] isEqual:@"Dark"] || (!NSApp.appearance && [n isEqual:NSAppearanceNameDarkAqua]);
    return std::string("{\"dark\":") + (dark ? "true" : "false") + ",\"onDark\":\"" + Hex(Plain(a, NSAppearanceNameDarkAqua), w, .35) + "\",\"onLight\":\"" + Hex(Plain(a, NSAppearanceNameAqua), k, .12) + "\"}";
  }
  void Changed() override { [app menuChanged]; }
  void Quit() override { [NSApp terminate:nil]; }
  void Go(const std::string& u) override { [NSWorkspace.sharedWorkspace openURL:[NSURL URLWithString:Ns(u)]]; }
  void Reveal(const std::string& f) override { [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[File(f)]]; }
  void Still(const std::string& file, const std::string& pic, std::function<void(bool)> done) override {
    const std::string from = file, to = pic;                          // copies: a block would only keep the references, and runs later
    static dispatch_queue_t line = dispatch_queue_create("stills", dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_UTILITY, 0));
    dispatch_async(line, ^{
      @autoreleasepool {
        CGImageRef im = nil; const double tall = 480;
        if (bd::IsPicture(from)) { if (CGImageSourceRef s = CGImageSourceCreateWithURL((__bridge CFURLRef)File(from), nil)) { im = CGImageSourceCreateThumbnailAtIndex(s, 0, (__bridge CFDictionaryRef)@{(id)kCGImageSourceCreateThumbnailFromImageAlways: @YES, (id)kCGImageSourceCreateThumbnailWithTransform: @YES, (id)kCGImageSourceThumbnailMaxPixelSize: @(tall * 2)}); CFRelease(s); } }
        else { AVURLAsset* a = [AVURLAsset URLAssetWithURL:File(from) options:nil]; AVAssetImageGenerator* g = [AVAssetImageGenerator assetImageGeneratorWithAsset:a]; g.appliesPreferredTrackTransform = YES; g.maximumSize = CGSizeMake(0, tall); double sec = CMTimeGetSeconds(a.duration); im = [g copyCGImageAtTime:CMTimeMakeWithSeconds(sec > 0 ? std::min(sec / 3, 3.) : 0, 600) actualTime:nil error:nil]; if (!im) im = [g copyCGImageAtTime:kCMTimeZero actualTime:nil error:nil]; }
        bool ok = false; std::string tmp = to + ".new";
        if (im) { if (CGImageDestinationRef d = CGImageDestinationCreateWithURL((__bridge CFURLRef)File(tmp), (__bridge CFStringRef)UTTypeJPEG.identifier, 1, nil)) { CGImageDestinationAddImage(d, im, (__bridge CFDictionaryRef)@{(id)kCGImageDestinationLossyCompressionQuality: @.88}); ok = CGImageDestinationFinalize(d) && !rename(tmp.c_str(), to.c_str()); CFRelease(d); } CGImageRelease(im); }
        Main(^{ done(ok); });
      }
    });
  }

  std::vector<bd::App> Apps() override { std::vector<bd::App> o; for (NSRunningApplication* a in NSWorkspace.sharedWorkspace.runningApplications) if (a.activationPolicy == NSApplicationActivationPolicyRegular && a.bundleIdentifier && a.processIdentifier != getpid()) o.push_back({Str(a.bundleIdentifier), Str(a.localizedName)}); return o; }
  std::set<std::string> Open() override { std::set<std::string> o; for (NSRunningApplication* a in NSWorkspace.sharedWorkspace.runningApplications) if (a.bundleIdentifier) o.insert(Str(a.bundleIdentifier.lowercaseString)); return o; }
  std::string Front() override {                                     // the Finder without a window of its own is the desktop
    NSRunningApplication* a = NSWorkspace.sharedWorkspace.frontmostApplication; if (!a.bundleIdentifier || a.processIdentifier == getpid()) return ""; if (![a.bundleIdentifier isEqual:@"com.apple.finder"]) return Str(a.bundleIdentifier);
    NSArray* all = CFBridgingRelease(CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements, kCGNullWindowID)); for (NSDictionary* w in all) if ([w[(id)kCGWindowOwnerPID] intValue] == a.processIdentifier && ![w[(id)kCGWindowLayer] intValue]) return Str(a.bundleIdentifier); return "";
  }
  std::set<std::string> Keys(const Settings& all) override {
    static const std::map<std::string, UInt32> codes{{"Left", kVK_LeftArrow}, {"Right", kVK_RightArrow}, {"Up", kVK_UpArrow}, {"Down", kVK_DownArrow}, {"Space", kVK_Space}, {"Enter", kVK_Return}, {"Tab", kVK_Tab}, {"Home", kVK_Home}, {"End", kVK_End}, {"PageUp", kVK_PageUp}, {"PageDown", kVK_PageDown}, {"Delete", kVK_ForwardDelete},
      {"F1", kVK_F1}, {"F2", kVK_F2}, {"F3", kVK_F3}, {"F4", kVK_F4}, {"F5", kVK_F5}, {"F6", kVK_F6}, {"F7", kVK_F7}, {"F8", kVK_F8}, {"F9", kVK_F9}, {"F10", kVK_F10}, {"F11", kVK_F11}, {"F12", kVK_F12},
      {"A", kVK_ANSI_A}, {"B", kVK_ANSI_B}, {"C", kVK_ANSI_C}, {"D", kVK_ANSI_D}, {"E", kVK_ANSI_E}, {"F", kVK_ANSI_F}, {"G", kVK_ANSI_G}, {"H", kVK_ANSI_H}, {"I", kVK_ANSI_I}, {"J", kVK_ANSI_J}, {"K", kVK_ANSI_K}, {"L", kVK_ANSI_L}, {"M", kVK_ANSI_M}, {"N", kVK_ANSI_N}, {"O", kVK_ANSI_O}, {"P", kVK_ANSI_P}, {"Q", kVK_ANSI_Q}, {"R", kVK_ANSI_R}, {"S", kVK_ANSI_S}, {"T", kVK_ANSI_T}, {"U", kVK_ANSI_U}, {"V", kVK_ANSI_V}, {"W", kVK_ANSI_W}, {"X", kVK_ANSI_X}, {"Y", kVK_ANSI_Y}, {"Z", kVK_ANSI_Z},
      {"0", kVK_ANSI_0}, {"1", kVK_ANSI_1}, {"2", kVK_ANSI_2}, {"3", kVK_ANSI_3}, {"4", kVK_ANSI_4}, {"5", kVK_ANSI_5}, {"6", kVK_ANSI_6}, {"7", kVK_ANSI_7}, {"8", kVK_ANSI_8}, {"9", kVK_ANSI_9}, {",", kVK_ANSI_Comma}, {".", kVK_ANSI_Period}, {"/", kVK_ANSI_Slash}, {"-", kVK_ANSI_Minus}, {"=", kVK_ANSI_Equal}, {"[", kVK_ANSI_LeftBracket}, {"]", kVK_ANSI_RightBracket}, {";", kVK_ANSI_Semicolon}, {"'", kVK_ANSI_Quote}, {"`", kVK_ANSI_Grave}, {"\\", kVK_ANSI_Backslash}};
    static const char* names[]{"next", "prev", "pause", "open", "mute", "onoff"}; std::set<std::string> taken; for (auto& [n, r] : keys) UnregisterEventHotKey(r); keys.clear();
    for (UInt32 i = 0; i < 6; i++) {
      auto k = all.find(names[i]); if (k == all.end() || k->second.empty()) continue; UInt32 mods = 0, code = UINT32_MAX;
      for (NSString* p in [Ns(k->second) componentsSeparatedByString:@" + "]) { std::string s = Str(p); if (s == "Ctrl") mods |= controlKey; else if (s == "Alt") mods |= optionKey; else if (s == "Shift") mods |= shiftKey; else if (s == "Cmd") mods |= cmdKey; else if (auto c = codes.find(s); c != codes.end()) code = c->second; }
      EventHotKeyRef r = nullptr; if (code == UINT32_MAX || RegisterEventHotKey(code, mods, {'BdHk', i}, GetApplicationEventTarget(), 0, &r)) taken.insert(names[i]); else keys[names[i]] = r;
    }
    return taken;
  }
  bool Starts() override { return [NSFileManager.defaultManager fileExistsAtPath:Ns(Agent())]; }
  void Start(bool on) override {
    std::string exe = Str(NSBundle.mainBundle.executablePath); if (!on) { unlink(Agent().c_str()); return; }
    if (exe.find("/AppTranslocation/") != std::string::npos || exe.starts_with("/Volumes/")) { NSAlert* a = [[NSAlert alloc] init]; a.messageText = @"Move Backdrop to your Applications folder first"; a.informativeText = @"It can only open at login from a place where it stays. Drag it from its disk image to Applications, and open it from there."; [a runModal]; return; }
    NSDictionary* d = @{@"Label": Ns(kAgent), @"ProgramArguments": @[Ns(exe), @"start"], @"RunAtLoad": @YES, @"LimitLoadToSessionType": @"Aqua", @"ProcessType": @"Interactive", @"AssociatedBundleIdentifiers": @[Ns(kAgent)]}; [NSFileManager.defaultManager createDirectoryAtPath:Ns(Agent()).stringByDeletingLastPathComponent withIntermediateDirectories:YES attributes:nil error:nil]; [d writeToURL:File(Agent()) error:nil];
  }
  std::string Session() override { timeval b{}; size_t n = sizeof b; sysctlbyname("kern.boottime", &b, &n, nullptr, 0); SecuritySessionId id = 0; SessionAttributeBits bits = 0; SessionGetInfo(callerSecuritySession, &id, &bits); return std::to_string(b.tv_sec / 60) + "." + std::to_string(id); }
  // What it costs: this program, and the system's decoder working for it. Not the window, which goes away when it is closed.
  std::string Numbers() override {
    static auto who = (pid_t(*)(pid_t))dlsym(RTLD_DEFAULT, "responsibility_get_pid_responsible_for_pid"); static std::map<pid_t, uint64_t> was; static uint64_t at = 0; std::map<pid_t, uint64_t> now; uint64_t spent = 0, bytes = 0; std::vector<pid_t> all(4096); int n = who ? proc_listpids(PROC_ALL_PIDS, 0, all.data(), (int)(all.size() * sizeof(pid_t))) / (int)sizeof(pid_t) : 0; all.resize((size_t)std::max(0, n)); if (std::find(all.begin(), all.end(), getpid()) == all.end()) all.push_back(getpid());
    for (pid_t p : all) { if (p <= 0 || (p != getpid() && who(p) != getpid())) continue; char name[256]{}; proc_name(p, name, sizeof name); if (strstr(name, "WebKit")) continue; rusage_info_v2 r{}; if (proc_pid_rusage(p, RUSAGE_INFO_V2, (rusage_info_t*)&r)) continue; now[p] = r.ri_user_time + r.ri_system_time; bytes += r.ri_phys_footprint; if (was.count(p)) spent += now[p] - was[p]; }
    uint64_t t = mach_absolute_time(); double cpu = at && t > at ? 100. * (double)spent / (double)(t - at) / (double)NSProcessInfo.processInfo.activeProcessorCount : -1; at = t; was = now; char b[120]; snprintf(b, sizeof b, "{\"t\":\"numbers\",\"cpu\":%.2f,\"dec\":0,\"mb\":%.0f}", cpu, (double)bytes / 1048576.); return b;          // both in the same ticks
  }
  std::string LoadKey() override { return ""; }                       // Steam doesn't bring Wallpaper Engine's wallpapers to a Mac, so there is no search and no key
  bool KeepKey(const std::string&) override { return false; }
  void Fetch(const std::string&, const std::string&, std::function<void(int, int, std::string)> done) override { done(0, 0, ""); }
};
static Mac os;

/* ---------- the program ---------- */
static int door = -1;
@implementation BDApp { NSStatusItem* item; NSMenu* menu; NSWindow* window; BDWeb* web; CFRunLoopSourceRef power; dispatch_source_t visitors; bool placing; }
- (void)applicationDidFinishLaunching:(NSNotification*)n {
  [self mainMenu]; item = [NSStatusBar.systemStatusBar statusItemWithLength:NSSquareStatusItemLength]; item.button.image = [self mark]; item.button.toolTip = @"Backdrop"; item.button.accessibilityLabel = @"Backdrop"; menu = [[NSMenu alloc] init]; menu.delegate = self; menu.autoenablesItems = NO; item.menu = menu;
  EventTypeSpec spec{kEventClassKeyboard, kEventHotKeyPressed}; InstallApplicationEventHandler(&Pressed, 1, &spec, nullptr, nullptr); os.Look();
  NSNotificationCenter *c = NSNotificationCenter.defaultCenter, *w = NSWorkspace.sharedWorkspace.notificationCenter; auto on = [&](NSNotificationCenter* from, NSNotificationName name, void (^f)(void)) { [from addObserverForName:name object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification*) { f(); }]; };
  on(c, NSWindowDidChangeOcclusionStateNotification, ^{ core->Look(); }); on(c, NSApplicationDidChangeScreenParametersNotification, ^{ [self rebuild]; }); on(c, NSSystemColorsDidChangeNotification, ^{ core->Looks(); }); on(c, NSProcessInfoPowerStateDidChangeNotification, ^{ [self power]; });
  for (NSNotificationName x in @[NSWorkspaceDidLaunchApplicationNotification, NSWorkspaceDidTerminateApplicationNotification, NSWorkspaceDidActivateApplicationNotification]) on(w, x, ^{ core->Look(); });
  on(w, NSWorkspaceScreensDidSleepNotification, ^{ core->Hidden("asleep", true); }); on(w, NSWorkspaceScreensDidWakeNotification, ^{ core->Hidden("asleep", false); }); on(w, NSWorkspaceSessionDidResignActiveNotification, ^{ core->Hidden("away", true); }); on(w, NSWorkspaceSessionDidBecomeActiveNotification, ^{ core->Hidden("away", false); });
  NSNotificationCenter* d = NSDistributedNotificationCenter.defaultCenter; on(d, @"com.apple.screenIsLocked", ^{ core->Hidden("locked", true); }); on(d, @"com.apple.screenIsUnlocked", ^{ core->Hidden("locked", false); }); on(d, @"AppleInterfaceThemeChangedNotification", ^{ core->Looks(); });
  power = IOPSNotificationCreateRunLoopSource([](void*) { [app power]; }, nullptr); if (power) CFRunLoopAddSource(CFRunLoopGetMain(), power, kCFRunLoopCommonModes);
  if (door >= 0) { visitors = dispatch_source_create(DISPATCH_SOURCE_TYPE_READ, (uintptr_t)door, 0, dispatch_get_main_queue()); dispatch_source_set_event_handler(visitors, ^{ std::string o; int s = bd::Greet(door, o); if (s >= 0) [self order:o reply:^(std::string a) { bd::Tell(s, a); close(s); }]; }); dispatch_resume(visitors); }
  core->Begin(); [self power]; if (os.Starts()) os.Start(true);          // it may have been moved since
  NSMutableArray* words = [NSMutableArray array]; for (NSString* a in [NSProcessInfo.processInfo.arguments subarrayWithRange:NSMakeRange(1, NSProcessInfo.processInfo.arguments.count - 1)]) [words addObject:a]; std::string o = Str([words componentsJoinedByString:@" "]); if (o != "start") [self order:o reply:^(std::string) {}];
}
- (void)power { bool battery = false; if (CFTypeRef i = IOPSCopyPowerSourcesInfo()) { CFStringRef t = IOPSGetProvidingPowerSourceType(i); battery = t && CFEqual(t, CFSTR(kIOPMBatteryPowerKey)); CFRelease(i); } core->Power(battery, NSProcessInfo.processInfo.lowPowerModeEnabled); }
- (void)rebuild {                                                     // the same screens in the same places: nothing to do
  bool same = NSScreen.screens.count == os.desks.count; NSUInteger i = 0; for (NSScreen* s in NSScreen.screens) { if (!same) break; BDDesk* d = os.desks[i++]; same = d->number == [s.deviceDescription[@"NSScreenNumber"] unsignedIntValue] && CGRectEqualToRect(d->frame, s.frame) && d->scale == s.backingScaleFactor; } if (same) return; os.Drop(); os.Look(); core->NewScreens();
}
- (void)order:(const std::string&)text reply:(void (^)(std::string))reply {
  std::string o = text.empty() ? "open" : text == "start" ? "tell" : text;
  if (test && o.starts_with("js ") && web) { [web evaluateJavaScript:Ns(o.substr(3)) completionHandler:^(id r, NSError* e) { reply(e ? "error: " + Str([NSString stringWithFormat:@"%@", e.userInfo]) : Str([NSString stringWithFormat:@"%@", r ?: @"null"])); }]; return; }
  if (test && o.starts_with("click ") && window) { double x = 0, y = 0; sscanf(o.c_str(), "click %lf %lf", &x, &y); NSPoint p = NSMakePoint(x, window.contentView.bounds.size.height - y); for (NSEventType t : {NSEventTypeLeftMouseDown, NSEventTypeLeftMouseUp}) [window sendEvent:[NSEvent mouseEventWithType:t location:p modifierFlags:0 timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:window.windowNumber context:nil eventNumber:0 clickCount:1 pressure:1]]; return reply(""); }
  if (test && o.starts_with("hidden ")) { core->Hidden("test", o.ends_with("1")); return reply(""); }
  if (test && o == "lights" && window) { NSButton* b = [window standardWindowButton:NSWindowCloseButton]; NSRect r = [b convertRect:b.bounds toView:nil]; return reply(std::to_string((int)lround(window.frame.size.height - NSMidY(r)))); }          // how far the middle of the red button is from the top
  if (test && o == "menu") { [self menuNeedsUpdate:menu]; std::string a; for (NSMenuItem* i in menu.itemArray) a += i.separatorItem ? "-\n" : Str(i.title) + (i.enabled ? "" : " (off)") + "\n"; return reply(a); }
  reply(core->Order(o));
}
- (BOOL)applicationShouldHandleReopen:(NSApplication*)a hasVisibleWindows:(BOOL)v { [self open]; return NO; }
- (BOOL)applicationSupportsSecureRestorableState:(NSApplication*)a { return YES; }
- (void)applicationWillTerminate:(NSNotification*)n { core->Save(); core->Log("ended"); unlink((core->Dir() + "/line").c_str()); }

/* the menu by the clock */
- (NSImage*)mark {
  NSImage* i = [NSImage imageWithSize:NSMakeSize(18, 18) flipped:YES drawingHandler:^BOOL(NSRect) { NSBezierPath* a = [NSBezierPath bezierPathWithRoundedRect:NSMakeRect(1.5, 2.5, 11, 8.5) xRadius:2 yRadius:2]; a.lineWidth = 1.3; [NSColor.blackColor set]; [a stroke]; NSGraphicsContext* g = NSGraphicsContext.currentContext; [g saveGraphicsState]; g.compositingOperation = NSCompositingOperationClear; [[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(4.5, 5.5, 13.5, 11) xRadius:3 yRadius:3] fill]; [g restoreGraphicsState]; [[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(5.75, 6.75, 11, 8.5) xRadius:2 yRadius:2] fill]; return YES; }]; [i setTemplate:YES]; return i;
}
- (void)menuChanged { item.button.appearsDisabled = core && !core->Plays(); }
- (void)menuNeedsUpdate:(NSMenu*)m {
  [m removeAllItems]; auto cut = [](const std::string& s) { NSString* t = Ns(s); return t.length > 60 ? [[t substringToIndex:[t rangeOfComposedCharacterSequenceAtIndex:59].location] stringByAppendingString:@"…"] : t; };
  auto add = [&](NSMenu* to, NSString* t, std::string o, bool dead = false) { NSMenuItem* i = [[NSMenuItem alloc] initWithTitle:t action:dead ? nil : @selector(pick:) keyEquivalent:@""]; i.target = self; i.enabled = !dead; i.representedObject = Ns(o); [to addItem:i]; return i; };
  bool has = core->Has(), on = core->On(); if (has) { add(m, cut(core->Now().title), "", true); add(m, cut(core->Said()), "", true); [m addItem:NSMenuItem.separatorItem]; }
  add(m, @"Open Backdrop", "open"); if (has && on) { [m addItem:NSMenuItem.separatorItem]; add(m, core->Plays() ? @"Pause" : @"Play", "toggle"); add(m, @"Next wallpaper", "next"); add(m, @"Previous wallpaper", "prev"); }
  if (!core->Lists().empty()) { NSMenu* s = [[NSMenu alloc] init]; s.autoenablesItems = NO; for (auto& l : core->Lists()) add(s, cut(l.name), "playlist\t" + l.id).state = on && core->Now().list == l.id ? NSControlStateValueOn : NSControlStateValueOff; NSMenuItem* i = add(m, @"Playlists", ""); i.action = nil; i.submenu = s; }
  [m addItem:NSMenuItem.separatorItem]; if (has) add(m, on ? @"Turn off" : @"Turn on", on ? "off" : "on"); add(m, @"Quit Backdrop", "exit");
}
- (void)pick:(NSMenuItem*)i { core->Order(Str(i.representedObject)); }
- (void)mainMenu {
  NSMenu* bar = [[NSMenu alloc] init]; auto sub = [&](NSString* t) { NSMenuItem* i = [bar addItemWithTitle:t action:nil keyEquivalent:@""]; return i.submenu = [[NSMenu alloc] initWithTitle:t]; };
  NSMenu* a = sub(@"Backdrop"); [a addItemWithTitle:@"About Backdrop" action:@selector(orderFrontStandardAboutPanel:) keyEquivalent:@""]; [a addItem:NSMenuItem.separatorItem]; [a addItemWithTitle:@"Settings…" action:@selector(settings:) keyEquivalent:@","].target = self; [a addItem:NSMenuItem.separatorItem]; [a addItemWithTitle:@"Hide Backdrop" action:@selector(hide:) keyEquivalent:@"h"]; [a addItem:NSMenuItem.separatorItem]; [a addItemWithTitle:@"Quit Backdrop" action:@selector(terminate:) keyEquivalent:@"q"];
  NSMenu* e = sub(@"Edit"); [e addItemWithTitle:@"Undo" action:@selector(undo:) keyEquivalent:@"z"]; [e addItem:NSMenuItem.separatorItem]; [e addItemWithTitle:@"Cut" action:@selector(cut:) keyEquivalent:@"x"]; [e addItemWithTitle:@"Copy" action:@selector(copy:) keyEquivalent:@"c"]; [e addItemWithTitle:@"Paste" action:@selector(paste:) keyEquivalent:@"v"]; [e addItemWithTitle:@"Select All" action:@selector(selectAll:) keyEquivalent:@"a"];
  NSMenu* w = sub(@"Window"); [w addItemWithTitle:@"Minimize" action:@selector(performMiniaturize:) keyEquivalent:@"m"]; [w addItemWithTitle:@"Zoom" action:@selector(performZoom:) keyEquivalent:@""]; [w addItemWithTitle:@"Close" action:@selector(performClose:) keyEquivalent:@"w"]; NSApp.mainMenu = bar; NSApp.windowsMenu = w;
}
- (void)settings:(id)x { [self open]; [web evaluateJavaScript:@"started && go('settings')" completionHandler:nil]; }

/* the window: made when it is opened, gone when it is closed */
- (void)open {
  [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular]; if (window) { if (window.miniaturized) [window deminiaturize:nil]; [window makeKeyAndOrderFront:nil]; return [NSApp activateIgnoringOtherApps:YES]; }
  window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 1180, 760) styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable | NSWindowStyleMaskFullSizeContentView backing:NSBackingStoreBuffered defer:YES]; window.releasedWhenClosed = NO; window.title = @"Backdrop"; window.titleVisibility = NSWindowTitleHidden; window.titlebarAppearsTransparent = YES; window.minSize = NSMakeSize(520, 420); window.delegate = self; window.tabbingMode = NSWindowTabbingModeDisallowed; [window center]; window.frameAutosaveName = @"Backdrop"; [self theme:core->Get("theme")];
  WKWebViewConfiguration* c = [[WKWebViewConfiguration alloc] init]; NSString* s = [NSString stringWithFormat:@"window.BD={os:'mac',can:%@,pics:%@};", Ns(os.Can()), Ns(bd::Quoted(bd::FileUrl(core->Pictures()) + "/"))]; [c.userContentController addUserScript:[[WKUserScript alloc] initWithSource:s injectionTime:WKUserScriptInjectionTimeAtDocumentStart forMainFrameOnly:YES]]; [c.userContentController addScriptMessageHandler:self name:@"bd"]; c.mediaTypesRequiringUserActionForPlayback = WKAudiovisualMediaTypeNone; [c.preferences setValue:@YES forKey:@"allowFileAccessFromFileURLs"];          // the page is a file itself, and shows your videos and pictures from where they are
  web = [[BDWeb alloc] initWithFrame:window.contentView.bounds configuration:c]; web.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable; web.navigationDelegate = self; web.underPageBackgroundColor = window.backgroundColor; [web setValue:@NO forKey:@"drawsBackground"]; web.allowsMagnification = NO; if (test) if (@available(macOS 13.3, *)) web.inspectable = YES; [window.contentView addSubview:web]; [self lights]; NSView* b = [window standardWindowButton:NSWindowCloseButton]; for (NSView* v : {b, b.superview, b.superview.superview}) if (v) { v.postsFrameChangedNotifications = YES; [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(moved:) name:NSViewFrameDidChangeNotification object:v]; }
  std::string home = getenv("BACKDROP_PAGES") && test ? getenv("BACKDROP_PAGES") : Str(NSBundle.mainBundle.resourcePath) + "/ui"; [web loadFileURL:File(home + "/index.html") allowingReadAccessToURL:[NSURL fileURLWithPath:@"/" isDirectory:YES]]; [window makeKeyAndOrderFront:nil]; [window makeFirstResponder:web]; [NSApp activateIgnoringOtherApps:YES];
}
- (void)moved:(NSNotification*)n { if (!window || placing) return; placing = true; [self lights]; placing = false; }          // macOS puts them back when the colours change
- (void)lights {                                                      // the three buttons sit in the middle of the page's own bar
  NSButton* b = [window standardWindowButton:NSWindowCloseButton]; NSView *title = b.superview, *strip = title.superview; if (!strip || (window.styleMask & NSWindowStyleMaskFullScreen)) return; const CGFloat tall = 48; NSPoint at = NSMakePoint(20, (tall - b.frame.size.height) / 2); if (strip.frame.size.height == tall && NSMaxY(strip.frame) == window.frame.size.height && title.frame.size.height == tall && NSEqualPoints(b.frame.origin, at)) return; strip.frame = NSMakeRect(0, window.frame.size.height - tall, window.frame.size.width, tall); title.frame = strip.bounds; CGFloat x = 20;
  for (NSWindowButton k : {NSWindowCloseButton, NSWindowMiniaturizeButton, NSWindowZoomButton}) { NSButton* l = [window standardWindowButton:k]; [l setFrameOrigin:NSMakePoint(x, (tall - l.frame.size.height) / 2)]; x += 20; }
}
- (void)windowDidResize:(NSNotification*)n { [self lights]; }
- (void)windowDidBecomeKey:(NSNotification*)n { [self lights]; core->Focused(); }
- (void)windowDidExitFullScreen:(NSNotification*)n { [self lights]; }
- (void)windowWillClose:(NSNotification*)n {
  [NSNotificationCenter.defaultCenter removeObserver:self name:NSViewFrameDidChangeNotification object:nil];
  [web evaluateJavaScript:@"flush()" completionHandler:nil]; [web.configuration.userContentController removeScriptMessageHandlerForName:@"bd"]; web.navigationDelegate = nil; BDWeb* old = web; NSWindow* w = window; web = nil; window = nil; w.delegate = nil; dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 200 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{ [old removeFromSuperview]; if (!self->window) [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory]; }); (void)w;
}
- (void)theme:(const std::string&)t { window.appearance = t == "light" ? [NSAppearance appearanceNamed:NSAppearanceNameAqua] : t == "dark" ? [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua] : nil; bool dark = [[window.effectiveAppearance bestMatchFromAppearancesWithNames:@[NSAppearanceNameAqua, NSAppearanceNameDarkAqua]] isEqual:NSAppearanceNameDarkAqua]; window.backgroundColor = dark ? [NSColor colorWithSRGBRed:.125 green:.125 blue:.125 alpha:1] : [NSColor colorWithSRGBRed:.953 green:.953 blue:.953 alpha:1]; }
- (void)userContentController:(WKUserContentController*)c didReceiveScriptMessage:(WKScriptMessage*)m { if ([m.body isKindOfClass:NSString.class] && m.frameInfo.mainFrame) core->OnPage(Str(m.body)); }
- (void)page:(const std::string&)j { [web evaluateJavaScript:Ns("window.__bd && __bd(" + j + ")") completionHandler:nil]; }
- (void)webView:(WKWebView*)w decidePolicyForNavigationAction:(WKNavigationAction*)a decisionHandler:(void (^)(WKNavigationActionPolicy))f { f(a.request.URL.fileURL && a.navigationType == WKNavigationTypeOther ? WKNavigationActionPolicyAllow : WKNavigationActionPolicyCancel); }
- (void)webViewWebContentProcessDidTerminate:(WKWebView*)w { core->Log("the page ended: once more"); [w reload]; }
- (void)picked:(NSArray<NSURL*>*)all { std::vector<std::string> f; for (NSURL* u in all) if (u.fileURL) f.push_back(u.fileSystemRepresentation); if (!f.empty()) core->Picked(f); }
- (bool)word:(const std::string&)w rest:(const std::string&)rest {
  if (w == "close") [window performClose:nil];
  else if (w == "min") [window miniaturize:nil];
  else if (w == "max") [window zoom:nil];
  else if (w == "drag") { if (web->pressed) [window performWindowDragWithEvent:web->pressed]; }
  else if (w == "theme") [self theme:rest];
  else if (w == "drop") { NSArray* d = web->dropped; web->dropped = nil; [self picked:d]; }
  else if (w == "add") {
    NSOpenPanel* p = [NSOpenPanel openPanel]; p.allowsMultipleSelection = p.canChooseDirectories = YES; p.allowedContentTypes = @[UTTypeMPEG4Movie, UTTypeQuickTimeMovie, UTTypeAppleProtectedMPEG4Video, UTTypeImage]; p.message = @"Choose videos and pictures, or a folder of them"; p.prompt = @"Add"; [p beginSheetModalForWindow:window completionHandler:^(NSModalResponse r) { if (r == NSModalResponseOK) [self picked:p.URLs]; }];
  } else if (w == "app") {
    NSOpenPanel* p = [NSOpenPanel openPanel]; p.allowedContentTypes = @[UTTypeApplicationBundle]; p.directoryURL = [NSURL fileURLWithPath:@"/Applications"]; p.prompt = @"Choose";
    [p beginSheetModalForWindow:window completionHandler:^(NSModalResponse r) { NSBundle* b = r == NSModalResponseOK ? [NSBundle bundleWithURL:p.URL] : nil; os.Page("{\"t\":\"app\",\"app\":" + (b.bundleIdentifier ? "{\"exe\":" + bd::Quoted(Str(b.bundleIdentifier)) + ",\"app\":" + bd::Quoted(Str([NSFileManager.defaultManager displayNameAtPath:b.bundlePath].stringByDeletingPathExtension)) + "}" : std::string("null")) + "}"); }];
  } else if (w == "report") {
    NSSavePanel* p = [NSSavePanel savePanel]; p.nameFieldStringValue = @"Backdrop report.txt"; p.allowedContentTypes = @[UTTypePlainText];
    [p beginSheetModalForWindow:window completionHandler:^(NSModalResponse r) { if (r != NSModalResponseOK) return; core->Save(); bool ok = bd::WriteAll(p.URL.fileSystemRepresentation, core->Report()); os.Page(std::string("{\"t\":\"report\",\"ok\":") + (ok ? "true" : "false") + "}"); }];
  } else return false;
  return true;
}
@end

int main(int n, char** a) {
  @autoreleasepool {
    int k = 1; for (int i = 1; i < n; i++) if (strncmp(a[i], "-psn", 4)) a[k++] = a[i]; n = k; std::string o = bd::Typed(n, a), answer; if (o == "--help" || o == "-h" || o == "help") { fputs(bd::kHelp, stdout); return 0; } if (o == "--version") { puts("Backdrop " VERSION); return 0; }
    std::string dir = bd::Env("BACKDROP_DIR"); if (dir.empty()) dir = Str(NSSearchPathForDirectoriesInDomains(NSApplicationSupportDirectory, NSUserDomainMask, YES).firstObject) + "/Backdrop"; [NSFileManager.defaultManager createDirectoryAtPath:Ns(dir) withIntermediateDirectories:YES attributes:@{NSFilePosixPermissions: @0700} error:nil];
    if (bd::Hand(dir + "/line", o, answer)) { if (!answer.empty()) puts(answer.c_str()); return 0; }
    if (o == "state" || o == "report" || o == "exit" || o == "pause" || o == "off") { fputs("Backdrop isn't running.\n", stderr); return 1; }
    door = bd::Listen(dir + "/line"); core = std::make_unique<bd::Core>(os, dir, std::vector<std::string>{}); NSApplication* x = NSApplication.sharedApplication; [x setActivationPolicy:NSApplicationActivationPolicyAccessory]; app = [[BDApp alloc] init]; x.delegate = app; [x run];
  }
  return 0;
}
