#pragma once
#import "../native/Editor.h"
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

NSColor *SatColor(unsigned index);
NSFont *SatFont(double thickness);
void SatDrawImage(CGContextRef ctx, CGImageRef image, CGRect dest);
void SatDrawMarks(Editor *doc, CGImageRef image, CGPoint scale, BOOL controls);
void SatDrawHandles(NSRect rect, NSColor *tint);
NSImage *SatSample(void);
NSString *SatFilename(void);

@interface SatBitmap : NSObject
@property (readonly) size_t width, height;
@property (readonly) NSMutableData *pixels;
- (instancetype)initWithEditor:(Editor *)editor image:(CGImageRef)image scale:(CGPoint)scale;
- (NSData *)png;
@end

@interface SatCanvas : NSView<NSTextViewDelegate, NSDraggingSource>
@property (readonly) Editor *doc;
@property (readonly) CGPoint scale;
@property (nonatomic,copy) void (^finish)(BOOL restoreFocus);
@property (nonatomic,readonly) BOOL working;
@property (nonatomic,readonly) BOOL draggingOut;
@property (nonatomic,readonly) BOOL typing;
- (instancetype)initWithImage:(CGImageRef)image size:(NSSize)size full:(BOOL)full;
- (void)refresh;
- (void)cancel;
- (void)copyImage;
- (void)saveImage;
- (void)switchTool:(unsigned)tool;
- (SatBitmap *)bitmap;
- (BOOL)commitText;
@end

@interface SatWindow : NSWindow
@end

int SatSmoke(NSString *directory);
