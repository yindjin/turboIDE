#include "util/Platform.h"

#import <Cocoa/Cocoa.h>
#import <QuartzCore/QuartzCore.h>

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

bool SnapshotWindow(wxWindow* w, const wxString& pngPath) {
    @autoreleasepool {
        NSView* view = (NSView*)w->GetHandle();
        if (!view) return false;
        if (view.window) view = view.window.contentView;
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

void FlattenWindowLayers(wxWindow* topLevel) {
    NSView* view = (NSView*)topLevel->GetHandle();
    if (!view || !view.window) return;
    NSWindow* win = view.window;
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
