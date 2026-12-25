#include "util/Platform.h"

#import <Cocoa/Cocoa.h>
#import <QuartzCore/QuartzCore.h>
#import <objc/runtime.h>

#include <wx/bitmap.h>
#include <wx/window.h>

namespace platform {

bool MoveToTrash(const wxString& path, wxString* err) {
    @autoreleasepool {
        NSURL* url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:path.utf8_str()]];
        NSError* e = nil;
        if ([[NSFileManager defaultManager] trashItemAtURL:url resultingItemURL:nil error:&e]) return true;
        if (err) *err = wxString::FromUTF8(e ? [[e localizedDescription] UTF8String] : "unknown error");
        return false;
    }
}

void RevealInFileManager(const wxString& path) {
    @autoreleasepool {
        NSURL* url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:path.utf8_str()]];
        [[NSWorkspace sharedWorkspace] activateFileViewerSelectingURLs:@[ url ]];
    }
}

bool ChooseFilesOrFolders(wxWindow*, const wxString& message, const wxString& startDir, wxArrayString* out) {
    @autoreleasepool {
        NSOpenPanel* panel = [NSOpenPanel openPanel];
        panel.canChooseFiles = YES;
        panel.canChooseDirectories = YES;
        panel.allowsMultipleSelection = YES;
        panel.message = [NSString stringWithUTF8String:message.utf8_str()];
        if (!startDir.empty())
            panel.directoryURL = [NSURL fileURLWithPath:[NSString stringWithUTF8String:startDir.utf8_str()]];
        out->Clear();
        if ([panel runModal] == NSModalResponseOK)
            for (NSURL* url in panel.URLs) out->Add(wxString::FromUTF8(url.path.UTF8String));
        return true;
    }
}

static bool WritePng(CGImageRef img, const wxString& path) {
    NSBitmapImageRep* rep = [[NSBitmapImageRep alloc] initWithCGImage:img];
    NSData* png = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    return [png writeToFile:[NSString stringWithUTF8String:path.utf8_str()] atomically:YES];
}

// Render pohon layer jendela milik sendiri — bukan tangkapan layar, jadi tanpa izin
// Screen Recording. Kontrol native (tombol, label, menu) di macOS 26 menggambar ke
// layer-nya sendiri sehingga tidak ikut lewat cacheDisplayInRect.
static bool SnapshotLayers(NSWindow* win, NSView* view, const wxString& path) {
    [view displayIfNeeded];
    CALayer* layer = view.layer;
    if (!layer) return false;
    const CGFloat scale = win ? win.backingScaleFactor : 2.0;
    const NSSize sz = view.bounds.size;
    const size_t w = (size_t)ceil(sz.width * scale), h = (size_t)ceil(sz.height * scale);
    if (w == 0 || h == 0) return false;
    CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef ctx = CGBitmapContextCreate(NULL, w, h, 8, 0, cs,
                                             kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Host);
    CGColorSpaceRelease(cs);
    if (!ctx) return false;
    __block CGColorRef bg = NULL;  // latar jendela digambar frame view, bukan content view
    NSAppearance* ap = win ? win.effectiveAppearance : NSApp.effectiveAppearance;
    [ap performAsCurrentDrawingAppearance:^{
      bg = CGColorRetain([NSColor windowBackgroundColor].CGColor);
    }];
    CGContextSetFillColorWithColor(ctx, bg);
    CGColorRelease(bg);
    CGContextFillRect(ctx, CGRectMake(0, 0, w, h));
    CGContextScaleCTM(ctx, scale, scale);
    if (view.isFlipped) {  // CGBitmapContext: y ke atas
        CGContextTranslateCTM(ctx, 0, sz.height);
        CGContextScaleCTM(ctx, 1, -1);
    }
    [layer renderInContext:ctx];
    CGImageRef img = CGBitmapContextCreateImage(ctx);
    CGContextRelease(ctx);
    const bool ok = img && WritePng(img, path);
    if (img) CGImageRelease(img);
    return ok;
}

bool SnapshotWindow(wxWindow* w, const wxString& pngPath) {
    @autoreleasepool {
        NSView* view = (NSView*)w->GetHandle();
        if (!view) return false;
        NSWindow* win = view.window;
        if (win) view = win.contentView;
        if (SnapshotLayers(win, view, pngPath)) return true;  // juga menangkap kontrol native (dialog)
        NSRect r = view.bounds;
        NSBitmapImageRep* rep = [view bitmapImageRepForCachingDisplayInRect:r];
        if (!rep) return false;
        [view cacheDisplayInRect:r toBitmapImageRep:rep];
        NSData* png = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
        return [png writeToFile:[NSString stringWithUTF8String:pngPath.utf8_str()] atomically:YES];
    }
}

static void SetLayerFormat(NSView* v) {
    if (v.layer) v.layer.contentsFormat = kCAContentsFormatRGBA8Uint;
    for (NSView* c in v.subviews) SetLayerFormat(c);
}

void TightenCheckList(wxWindow* list) {
    NSView* v = (NSView*)list->GetHandle();
    if (![v isKindOfClass:[NSScrollView class]]) return;
    NSTableView* tv = (NSTableView*)((NSScrollView*)v).documentView;
    if (![tv isKindOfClass:[NSTableView class]]) return;
    if (@available(macOS 11.0, *)) tv.style = NSTableViewStylePlain;
    tv.intercellSpacing = NSMakeSize(6, tv.intercellSpacing.height);
    [tv sizeLastColumnToFit];
}

void BringToFront() {
    // Proses askpass dijalankan git, bukan oleh pengguna: tanpa ini dialognya muncul
    // di belakang jendela turboIDE.
    [NSApp activateIgnoringOtherApps:YES];
}

void ShowBitmap(wxWindow* w, const wxBitmap& bmp) {
    @autoreleasepool {
        NSView* view = (NSView*)w->GetHandle();
        view.wantsLayer = YES;
        view.layerContentsRedrawPolicy = NSViewLayerContentsRedrawNever;
        view.layerContentsPlacement = NSViewLayerContentsPlacementTopLeft;  // selama jendela digeser ukurannya
        view.layer.backgroundColor = w->GetBackgroundColour().GetCGColor();
        if (!bmp.IsOk()) return;
        CGImageRef img = bmp.CreateCGImage();
        view.layer.contentsScale = bmp.GetScaleFactor();
        view.layer.contents = (id)img;
        CGImageRelease(img);
    }
}

// Bila jendela digambar ulang SEBAGIAN sebelum tampil di layar, Core Animation menyalin seluruh gambarnya lewat CPU dan
// salinan itu tetap di heap selama aplikasi berjalan: ±15 MB untuk 1240×800 di Retina. Terjadi di sebagian pembukaan
// biasa, dan selalu bila dibuka saat aplikasi lain layar penuh. Gambar ulang penuh tidak membutuhkan salinan itu.
static void (*s_viewWillDraw)(id, SEL) = nullptr;

static void DrawFullyUntilShown(NSView* view, SEL cmd) {
    static char shownKey;
    s_viewWillDraw(view, cmd);
    NSWindow* win = view.window;
    if (!win || view != win.contentView || objc_getAssociatedObject(win, &shownKey)) return;
    if (win.occlusionState & NSWindowOcclusionStateVisible)
        objc_setAssociatedObject(win, &shownKey, @YES, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    [view setNeedsDisplay:YES];
}

void FlattenWindowLayers(wxWindow* topLevel) {
    NSView* view = (NSView*)topLevel->GetHandle();
    if (!view || !view.window) return;
    NSWindow* win = view.window;
    Class cls = NSClassFromString(@"wxNSView");
    if (!s_viewWillDraw && cls && [win.contentView isKindOfClass:cls]) {
        Method m = class_getInstanceMethod(cls, @selector(viewWillDraw));
        // hanya milik wxNSView sendiri: jangan sampai mengganti metode NSView untuk semua kontrol
        if (m && m != class_getInstanceMethod([NSView class], @selector(viewWillDraw)))
            s_viewWillDraw = (void (*)(id, SEL))method_setImplementation(m, (IMP)DrawFullyUntilShown);
    }
    // Backing store 8-bit/kanal (4 B/piksel). Tanpa ini AppKit bisa memilih
    // RGBA16F (8 B/piksel) di layar wide-color, menggandakan memori jendela.
    [win setDepthLimit:NSWindowDepthTwentyfourBitRGB];
    win.colorSpace = [NSColorSpace sRGBColorSpace];
    NSView* content = win.contentView;
    content.wantsLayer = YES;
    content.canDrawSubviewsIntoLayer = YES;
    SetLayerFormat(content.superview ? content.superview : content);
}

}  // namespace platform
