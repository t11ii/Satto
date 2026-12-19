#import "Canvas.h"
#import <QuartzCore/QuartzCore.h>

@interface TestCanvas:SatCanvas
@property(strong) NSPasteboard *board;
@end
@implementation TestCanvas
- (NSPasteboard *)copyTarget {return self.board;}
@end

#define CHECK(expr) do {if(!(expr)){fprintf(stderr,"FAILED line %d: %s\n",__LINE__,#expr);return 2;}}while(0)

static NSPoint pointIn(SatCanvas *view,NSPoint p) {
    return [view convertPoint:p toView:nil];
}
static void Drag(SatCanvas *view,NSPoint from,NSPoint to) {
    NSEventType types[]={NSEventTypeLeftMouseDown,NSEventTypeLeftMouseDragged,NSEventTypeLeftMouseUp};
    for(int i=0;i<3;i++){
        NSEvent *event=[NSEvent mouseEventWithType:types[i] location:pointIn(view,i?to:from)
            modifierFlags:0 timestamp:NSProcessInfo.processInfo.systemUptime
            windowNumber:view.window.windowNumber context:nil eventNumber:i clickCount:1 pressure:1];
        if(i==0)[view mouseDown:event];
        if(i==1)[view mouseDragged:event];
        if(i==2)[view mouseUp:event];
    }
}
static void Key(SatCanvas *c,ushort code,NSString *characters,NSUInteger modifiers){
    NSEvent *event=[NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:modifiers
       timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:c.window.windowNumber context:nil
       characters:characters charactersIgnoringModifiers:characters isARepeat:NO keyCode:code];
    [c keyDown:event];
}
static NSBitmapImageRep *Snapshot(SatCanvas *v){
    [v.window.contentView layoutSubtreeIfNeeded];
    [v displayIfNeeded];
    NSBitmapImageRep *rep=[v bitmapImageRepForCachingDisplayInRect:v.bounds];
    [v cacheDisplayInRect:v.bounds toBitmapImageRep:rep];
    return rep;
}
static CGImageRef Fixture(void){
    CGColorSpaceRef space=CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef c=CGBitmapContextCreate(NULL,1920,1200,8,0,space,(CGBitmapInfo)kCGImageAlphaPremultipliedLast);
    CGColorSpaceRelease(space);
    CGContextSetRGBFillColor(c,.92,.94,.97,1);CGContextFillRect(c,CGRectMake(0,0,1920,1200));
    CGContextSetRGBFillColor(c,0,.7,.1,1);CGContextFillRect(c,CGRectMake(300,970,24,30));
    CGContextSetRGBFillColor(c,0,0,1,1);CGContextFillRect(c,CGRectMake(300,200,24,30));
    NSImage *sample=SatSample();
    CGImageRef chart=[sample CGImageForProposedRect:NULL context:nil hints:nil];
    CGContextDrawImage(c,CGRectMake(340,285,1040,620),chart);
    CGImageRef image=CGBitmapContextCreateImage(c);CGContextRelease(c);
    return image;
}
static int cmpTime(const void *a,const void *b){
    double x=*(const double *)a,y=*(const double *)b;
    return (x>y)-(x<y);
}
int SatSmoke(NSString *dir) {
    NSFileManager *fm=NSFileManager.defaultManager;
    CHECK([fm createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:nil]);
    NSSize size=NSMakeSize(960,600);
    NSRect frame=NSMakeRect(0,0,960,600);
    SatWindow *w=[[SatWindow alloc]initWithContentRect:frame styleMask:NSWindowStyleMaskBorderless
        backing:NSBackingStoreBuffered defer:NO];
    w.releasedWhenClosed=NO;
    CGImageRef image=Fixture();
    TestCanvas *v=[[TestCanvas alloc]initWithImage:image size:size full:NO];
    CGImageRelease(image);
    w.contentView=v;
    [w makeFirstResponder:v];
    ed_style(v.doc,0,4);
    CHECK(!ed_view(v.doc).busy);
    Drag(v,NSMakePoint(750,500),NSMakePoint(150,100));
    CHECK(NSEqualRects(ed_view(v.doc).pixel_crop,NSMakeRect(300,200,1200,800)));
    CHECK(ed_view(v.doc).tool==Arrow);
    Drag(v,NSMakePoint(385,237),NSMakePoint(493,223));
    SatBitmap *bitmap=v.bitmap;
    CHECK(bitmap.width==1200 && bitmap.height==800);
    const uint8_t *p=bitmap.pixels.bytes;
    CHECK(p[1]>150 && p[0]<15 && p[2]<50);
    CHECK(p[799*1200*4+2]==255);
    NSUInteger red=0;
    for(int i=0;i<1200*800;i++)if(p[i*4]>220&&p[i*4+1]<90)red++;
    CHECK(red>900);
    NSData *viewPNG=[Snapshot(v) representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    CHECK([viewPNG writeToFile:[dir stringByAppendingPathComponent:@"CapturePreview.png"] atomically:YES]);
    CHECK([bitmap.png writeToFile:[dir stringByAppendingPathComponent:@"Output.png"] atomically:YES]);
    Key(v,6,@"z",NSEventModifierFlagCommand);
    CHECK(ed_view(v.doc).redo && !ed_view(v.doc).undo);
    Key(v,6,@"z",NSEventModifierFlagCommand|NSEventModifierFlagShift);
    CHECK([v.bitmap.pixels isEqualToData:bitmap.pixels]);
    NSPasteboard *privatePB=[NSPasteboard pasteboardWithUniqueName];
    double times[100];
    for(int i=0;i<100;i++)@autoreleasepool {
        CFTimeInterval start=CACurrentMediaTime();
        NSData *png=v.bitmap.png;
        [privatePB prepareForNewContentsWithOptions:NSPasteboardContentsCurrentHostOnly];
        CHECK([privatePB setData:png forType:NSPasteboardTypePNG]);
        times[i]=(CACurrentMediaTime()-start)*1000;
        CHECK([png isEqualToData:[privatePB dataForType:NSPasteboardTypePNG]]);
    }
    qsort(times,100,sizeof(double),cmpTime);
    fprintf(stderr,"1200x800 synthetic arrow -> private NSPasteboard PNG (n=100): p50 %.2f ms p95 %.2f ms\n",times[49],times[94]);
    // Drive the production keyboard -> background compression -> main-thread
    // copy path using only a named, temporary pasteboard.
    v.board=privatePB;
    __block int copies=0;
    v.finish=^(BOOL restore){if(restore)copies++;};
    NSInteger oldChange=privatePB.changeCount;
    Key(v,36,@"\r",0);
    Key(v,53,@"",0);
    NSDate *deadline=[NSDate dateWithTimeIntervalSinceNow:.1];
    while([deadline timeIntervalSinceNow]>0)
        [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.005]];
    CHECK(copies==0 && privatePB.changeCount==oldChange);
    Key(v,36,@"\r",0);
    deadline=[NSDate dateWithTimeIntervalSinceNow:2];
    while(!copies && [deadline timeIntervalSinceNow]>0)
        [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.005]];
    CHECK(copies==1 && privatePB.changeCount!=oldChange);
    CHECK([[privatePB dataForType:NSPasteboardTypePNG] isEqualToData:bitmap.png]);
    [privatePB releaseGlobally];
    Key(v,11,@"b",0);
    Drag(v,NSMakePoint(232,181),NSMakePoint(330,206));
    Key(v,15,@"r",0);Drag(v,NSMakePoint(213,200),NSMakePoint(458,271));
    Key(v,31,@"o",0);Drag(v,NSMakePoint(453,185),NSMakePoint(555,259));
    Key(v,7,@"x",0);Drag(v,NSMakePoint(257,291),NSMakePoint(376,384));
    Key(v,35,@"p",0);Drag(v,NSMakePoint(499,418),NSMakePoint(569,434));
    Key(v,17,@"t",0);
    Drag(v,NSMakePoint(340,156),NSMakePoint(340,156));
    CHECK(v.typing);
    NSTextView *field=(NSTextView *)w.firstResponder;
    CHECK([field isKindOfClass:NSTextView.class]);
    [field insertText:@"金曜のピーク" replacementRange:field.selectedRange];
    CHECK([v commitText]&&!v.typing);
    SatBitmap *m=v.bitmap;
    const uint8_t *mdata=m.pixels.bytes;
    for(int y=162;y<212;y++)for(int x=164;x<360;x++) {
        const uint8_t *color=mdata+(y*1200+x)*4;
        CHECK(color[0]==0&&color[1]==0&&color[2]==0&&color[3]==255);
    }
    CHECK([m.png writeToFile:[dir stringByAppendingPathComponent:@"Tools.png"] atomically:YES]);
    Key(v,9,@"v",0);Drag(v,NSMakePoint(380,166),NSMakePoint(384,171));
    CHECK(ed_view(v.doc).selected);
    Key(v,51,@"",0);CHECK(!ed_view(v.doc).selected);
    Key(v,6,@"z",NSEventModifierFlagCommand);
    Key(v,6,@"z",NSEventModifierFlagCommand);
    CHECK([m.pixels isEqualToData:v.bitmap.pixels]);
    __block int finished=0;
    v.finish=^(BOOL restore){finished++;};
    Key(v,53,@"",0);
    CHECK(finished==1);
    [w close];
    fprintf(stderr,"PASS native view, Retina crop, keyboard, annotation tools, export, mask, private pasteboard, cancel\n");
    return 0;
}
