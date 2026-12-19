#import "Canvas.h"
#import <QuartzCore/QuartzCore.h>

enum { DragTag=10, ColorTag, WidthTag, UndoTag, RedoTag, SaveTag, CopyTag, CloseTag };

@implementation SatWindow
- (BOOL)canBecomeKeyWindow {return YES;}
- (BOOL)canBecomeMainWindow {return YES;}
- (NSRect)constrainFrameRect:(NSRect)r toScreen:(NSScreen *)screen {return r;}
@end

@interface SatGripButton : NSButton
@property (nonatomic,copy) void (^startDrag)(NSEvent *);
@end
@implementation SatGripButton
- (void)mouseDown:(NSEvent *)event {
    if(self.enabled && self.startDrag)self.startDrag(event);
}
@end

@interface SatPromise : NSFilePromiseProvider<NSFilePromiseProviderDelegate>
@property(strong) NSData *pngData;
@property(copy) NSString *name;
@end
@implementation SatPromise
- (NSArray<NSPasteboardType> *)writableTypesForPasteboard:(NSPasteboard *)board {
    return [[super writableTypesForPasteboard:board] arrayByAddingObject:NSPasteboardTypePNG];
}
- (id)pasteboardPropertyListForType:(NSPasteboardType)type {
    return [type isEqual:NSPasteboardTypePNG]?self.pngData:[super pasteboardPropertyListForType:type];
}
- (NSString *)filePromiseProvider:(NSFilePromiseProvider *)provider fileNameForType:(NSString *)type {
    return self.name;
}
- (void)filePromiseProvider:(NSFilePromiseProvider *)provider writePromiseToURL:(NSURL *)url
          completionHandler:(void (^)(NSError *))done {
    NSError *error=nil;
    if(![self.pngData writeToURL:url options:NSDataWritingWithoutOverwriting error:&error]){
        NSData *rescue=self.pngData;
        dispatch_async(dispatch_get_main_queue(),^{
            NSAlert *a=[NSAlert alertWithError:error];
            [a addButtonWithTitle:@"別名で保存"];
            [a addButtonWithTitle:@"閉じる"];
            if([a runModal]==NSAlertFirstButtonReturn){
                NSSavePanel *panel=[NSSavePanel savePanel];
                panel.nameFieldStringValue=SatFilename();
                if([panel runModal]==NSModalResponseOK){
                    NSError *e=nil;
                    if(![rescue writeToURL:panel.URL options:NSDataWritingAtomic error:&e])
                        [[NSAlert alertWithError:e] runModal];
                }
            }
        });
    }
    done(error);
}
@end

@interface SatCanvas ()
@property(nonatomic) BOOL working;
@property(nonatomic) BOOL draggingOut;
@end

@implementation SatCanvas {
    CGImageRef _source;
    NSRect _imageRect;
    NSView *_bar;
    NSMutableDictionary<NSNumber *, NSButton *> *_buttons;
    NSTextView *_field;
    NSPoint _textOrigin;
    BOOL _otherSide;
    NSString *_notice;
    NSUInteger _ticket;
}
- (BOOL)isFlipped {return YES;}
- (BOOL)isOpaque {return YES;}
- (BOOL)acceptsFirstResponder {return YES;}
- (BOOL)acceptsFirstMouse:(NSEvent *)e {return YES;}
- (BOOL)typing {return _field!=nil;}
- (instancetype)initWithImage:(CGImageRef)image size:(NSSize)size full:(BOOL)full {
    if(!(self=[super initWithFrame:(NSRect){NSZeroPoint,size}]))return nil;
    _source=CGImageRetain(image);
    _imageRect=self.bounds;
    _scale=CGPointMake(CGImageGetWidth(image)/size.width,CGImageGetHeight(image)/size.height);
    _doc=ed_new(size.width,size.height,_scale,full);
    NSUserDefaults *prefs=NSUserDefaults.standardUserDefaults;
    double width=[prefs doubleForKey:@"lineWidth"];
    ed_style(_doc,(unsigned)[prefs integerForKey:@"ink"],width?:4.);
    [self setupBar];
    [self refresh];
    return self;
}
- (void)dealloc {ed_free(_doc);CGImageRelease(_source);}
- (void)setupBar {
    _buttons=[NSMutableDictionary dictionary];
    _bar=[[NSView alloc]initWithFrame:NSMakeRect(0,0,0,44)];
    _bar.wantsLayer=YES;
    _bar.appearance=[NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
    _bar.layer.backgroundColor=[NSColor colorWithSRGBRed:.095 green:.12 blue:.18 alpha:.98].CGColor;
    _bar.layer.cornerRadius=12;
    _bar.layer.borderWidth=1;
    _bar.layer.borderColor=[NSColor colorWithWhite:1 alpha:.22].CGColor;
    _bar.layer.shadowOpacity=.3;
    _bar.layer.shadowRadius=5;
    _bar.layer.shadowOffset=CGSizeMake(0,-2);
    [self addSubview:_bar];
    NSArray *items=@[
        @[@(DragTag),@"circle.grid.2x2.fill",@"画像をほかのアプリへドラッグ"],
        @[@(Select),@"cursorarrow",@"選択・移動  V"],
        @[@(Arrow),@"arrow.up.right",@"矢印  A  •  Shift で45°刻み"],
        @[@(BoxTool),@"rectangle",@"四角  R"],
        @[@(Oval),@"oval",@"楕円  O"],
        @[@(TextTool),@"textformat",@"文字  T"],
        @[@(Pen),@"pencil",@"ペン  P"],
        @[@(Mosaic),@"square.grid.3x3.fill",@"モザイク  X"],
        @[@(Black),@"rectangle.fill",@"黒塗り  B"],
        @[@(ColorTag),@"circle.fill",@"色を変更"],
        @[@(WidthTag),@"lineweight",@"太さ・文字サイズを変更"],
        @[@(UndoTag),@"arrow.uturn.backward",@"取り消し  ⌘Z"],
        @[@(RedoTag),@"arrow.uturn.forward",@"やり直し  ⇧⌘Z"],
        @[@(SaveTag),@"square.and.arrow.down",@"PNGで保存  ⌘S"],
        @[@(CopyTag),@"",@"コピーして閉じる  Enter / ⌘C"],
        @[@(CloseTag),@"xmark",@"破棄して閉じる  Esc"]
    ];
    CGFloat x=6;
    for(NSArray *item in items){
        NSInteger tag=[item[0] integerValue];
        CGFloat width=tag==CopyTag?72:31;
        if(tag==Select||tag==ColorTag||tag==UndoTag||tag==SaveTag)x+=6;
        NSButton *button=[[(tag==DragTag?SatGripButton.class:NSButton.class) alloc] initWithFrame:NSMakeRect(x,6,width,32)];
        button.bordered=NO;
        button.title=@"";
        button.focusRingType=NSFocusRingTypeNone;
        button.toolTip=item[2];[button setAccessibilityLabel:item[2]];
        button.tag=tag;button.target=self;button.action=@selector(clicked:);
        button.wantsLayer=YES;button.layer.cornerRadius=7;
        if(tag==CopyTag){
            button.title=@"コピー";
            button.font=[NSFont systemFontOfSize:13 weight:NSFontWeightSemibold];
        }else {
            NSImage *image=[NSImage imageWithSystemSymbolName:item[1] accessibilityDescription:item[2]];
            if(tag==DragTag){
                image=[NSImage imageWithSize:NSMakeSize(18,18) flipped:NO drawingHandler:^BOOL(NSRect r){
                    [NSColor.blackColor setFill];
                    for(int y=0;y<3;y++)for(int x=0;x<2;x++)
                        [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(x*6+4,y*6+1,3.5,3.5)] fill];
                    return YES;
                }];
                image.template=YES;
            }
            if(image){
                button.image=tag==DragTag?image:[image imageWithSymbolConfiguration:[NSImageSymbolConfiguration configurationWithPointSize:15 weight:NSFontWeightSemibold]];
                button.imagePosition=NSImageOnly;
            }else button.title=[item[2] substringToIndex:1];
        }
        if(tag==DragTag) {
            __weak SatCanvas *weak=self;
            ((SatGripButton *)button).startDrag=^(NSEvent *e){[weak dragImageWithEvent:e];};
        }
        _buttons[@(tag)]=button;
        [_bar addSubview:button];x+=width+2;
    }
    _bar.frameSize=NSMakeSize(x+4,44);
}
- (void)refresh {
    EditorView v=ed_view(_doc);
    NSRect r=v.crop;
    _bar.hidden=NSIsEmptyRect(r)||v.busy||_field!=nil||self.working;
    if(!_bar.hidden){
        CGFloat w=_bar.frame.size.width,h=_bar.frame.size.height;
        CGFloat x=MAX(NSMinX(self.bounds)+6,MIN(NSMidX(r)-w/2,NSMaxX(self.bounds)-w-6));
        CGFloat below=NSMaxY(r)+12,above=NSMinY(r)-h-12;
        BOOL lowerFits=below+h+6<=NSMaxY(self.bounds);
        BOOL upperFits=above>=NSMinY(self.bounds)+6;
        CGFloat y=lowerFits?below:(upperFits?above:NSMaxY(self.bounds)-h-12);
        if(_otherSide)y=(lowerFits&&upperFits)?above:(upperFits?NSMaxY(self.bounds)-h-12:NSMinY(self.bounds)+12);
        [_bar setFrameOrigin:NSMakePoint(round(x),round(y))];
        for (NSButton *b in _bar.subviews) {
            BOOL selected=b.tag==v.tool;
            NSColor *base=selected?NSColor.whiteColor:b.tag==CopyTag?SatColor(1):NSColor.clearColor;
            b.layer.backgroundColor=base.CGColor;
            b.contentTintColor=selected?SatColor(4):b.tag==ColorTag?SatColor(v.color):NSColor.whiteColor;
            if(b.tag==ColorTag && v.color==4)b.layer.backgroundColor=NSColor.lightGrayColor.CGColor;
            if(b.tag==WidthTag)b.toolTip=[NSString stringWithFormat:@"太さ %.0f pt ・文字 %.0f pt",v.width,SatFont(v.width).pointSize];
            b.enabled=b.tag==UndoTag?v.undo:b.tag==RedoTag?v.redo:YES;
        }
    }
    [self.window invalidateCursorRectsForView:self];
    self.needsDisplay=YES;
}
- (void)resetCursorRects {
    EditorView v=ed_view(_doc);
    NSCursor *cursor=NSCursor.crosshairCursor;
    if(v.tool==Select)cursor=NSCursor.arrowCursor;
    if(v.tool==TextTool)cursor=NSCursor.IBeamCursor;
    [self addCursorRect:self.bounds cursor:cursor];
    if(!_bar.hidden)[self addCursorRect:_bar.frame cursor:NSCursor.arrowCursor];
}
- (void)badge:(NSString *)label at:(NSPoint)q {
    NSDictionary *a=@{NSFontAttributeName:[NSFont monospacedDigitSystemFontOfSize:13 weight:NSFontWeightMedium],
                      NSForegroundColorAttributeName:NSColor.whiteColor};
    NSSize size=[label sizeWithAttributes:a];
    NSRect rect=NSMakeRect(MAX(NSMinX(self.bounds)+5,MIN(NSMaxX(self.bounds)-size.width-27,q.x)),
                           MAX(NSMinY(self.bounds)+5,MIN(NSMaxY(self.bounds)-size.height-16,q.y)),size.width+22,size.height+12);
    [[NSColor colorWithWhite:.075 alpha:.93] setFill];
    [[NSBezierPath bezierPathWithRoundedRect:rect xRadius:7 yRadius:7] fill];
    [label drawAtPoint:NSMakePoint(NSMinX(rect)+11,NSMinY(rect)+6) withAttributes:a];
}
- (void)drawRect:(NSRect)dirty {
    CGContextRef c=NSGraphicsContext.currentContext.CGContext;
    if(!NSEqualRects(_imageRect,self.bounds)){
        [[NSColor colorWithWhite:.34 alpha:1]setFill];NSRectFill(self.bounds);
    }
    SatDrawImage(c,_source,_imageRect);
    EditorView v=ed_view(_doc);
    NSRect r=v.crop;
    NSBezierPath *shade=[NSBezierPath bezierPathWithRect:self.bounds];
    if(!NSIsEmptyRect(r))[shade appendBezierPathWithRect:r];
    shade.windingRule=NSWindingRuleEvenOdd;
    [[NSColor colorWithSRGBRed:.035 green:.065 blue:.12 alpha:NSIsEmptyRect(r)?.26:.52] setFill];
    [shade fill];
    if(!NSIsEmptyRect(r)){
        SatDrawMarks(_doc,_source,_scale,YES);
        [SatColor(1) setStroke];
        NSBezierPath *border=[NSBezierPath bezierPathWithRect:NSInsetRect(r,-.75,-.75)];
        border.lineWidth=1.5;[border stroke];
        if(!v.busy)SatDrawHandles(r,SatColor(1));
        if(NSMinY(r)>NSMinY(self.bounds)+36||NSMaxY(r)<NSMaxY(self.bounds)-36||v.busy){
            CGFloat y=NSMinY(r)>NSMinY(self.bounds)+36?NSMinY(r)-35:(v.busy?NSMaxY(r)+6:NSMinY(r)+8);
            NSString *s=[NSString stringWithFormat:@"%.0f × %.0f px",v.pixel_crop.size.width,v.pixel_crop.size.height];
            [self badge:s at:NSMakePoint(NSMinX(r),y)];
        }
    }else if(!v.busy){
        [self badge:@"ドラッグで範囲を選択    ⌘A  全画面    Esc  中止" at:NSMakePoint(NSMidX(self.bounds)-158,NSHeight(self.bounds)-79)];
    }
    if(_notice)[self badge:_notice at:NSMakePoint(NSMidX(self.bounds)-100,52)];
}
- (void)showNotice:(NSString *)message {
    _notice=message;self.needsDisplay=YES;
    NSUInteger version=++_ticket;
    __weak SatCanvas *weak=self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,2*NSEC_PER_SEC),dispatch_get_main_queue(),^{
        SatCanvas *canvas=weak;
        if(canvas && version==canvas->_ticket){
            canvas->_notice=nil;canvas.needsDisplay=YES;
        }
    });
}
- (void)mouseDown:(NSEvent *)event {
    if(self.working)return;
    if(_field){[self commitText];return;}
    [self.window makeFirstResponder:self];
    NSPoint q=[self convertPoint:event.locationInWindow fromView:nil];
    if(!NSPointInRect(q,NSInsetRect(_imageRect,-5,-5)))return;
    if(ed_begin(_doc,q))[self startText:q];
    [self refresh];
}
- (void)mouseDragged:(NSEvent *)event {
    if(self.working||!ed_view(_doc).busy)return;
    NSRect old=ed_dirty(_doc);
    ed_update(_doc,[self convertPoint:event.locationInWindow fromView:nil],
              (event.modifierFlags&NSEventModifierFlagShift)!=0);
    [self setNeedsDisplayInRect:NSUnionRect(old,ed_dirty(_doc))];
}
- (void)mouseUp:(NSEvent *)event {
    if(self.working)return;
    ed_end(_doc,[self convertPoint:event.locationInWindow fromView:nil],
           (event.modifierFlags&NSEventModifierFlagShift)!=0);
    [self refresh];
}
- (void)rightMouseDown:(NSEvent *)e { [self cancel]; }


- (void)startText:(NSPoint)point {
    EditorView v=ed_view(_doc);
    NSRect r=v.crop;
    _textOrigin=point;
    CGFloat w=MAX(80,MIN(480,NSMaxX(r)-point.x));
    CGFloat h=MAX(38,MIN(160,NSMaxY(r)-point.y));
    NSRect box=NSMakeRect(MAX(0,MIN(point.x-6,NSWidth(self.bounds)-w)),
                          MAX(0,MIN(point.y-5,NSHeight(self.bounds)-h)),w,h);
    _textOrigin=NSMakePoint(box.origin.x+6,box.origin.y+5);
    _field=[[NSTextView alloc]initWithFrame:box];
    _field.richText=NO;_field.allowsUndo=YES;_field.importsGraphics=NO;
    _field.automaticQuoteSubstitutionEnabled=NO;
    _field.font=SatFont(v.width);_field.textColor=SatColor(v.color);
    _field.insertionPointColor=_field.textColor;
    _field.backgroundColor=[NSColor colorWithWhite:v.color==5?.1:1 alpha:.96];
    _field.textContainerInset=NSMakeSize(6,5);_field.textContainer.lineFragmentPadding=0;
    _field.textContainer.widthTracksTextView=NO;
    _field.textContainer.containerSize=NSMakeSize(100000,100000);
    _field.verticallyResizable=YES;_field.horizontallyResizable=YES;
    _field.maxSize=NSMakeSize(NSMaxX(r)-box.origin.x+6,NSMaxY(r)-box.origin.y+5);
    _field.delegate=self;
    [self addSubview:_field];[self.window makeFirstResponder:_field];
}
- (void)endText {
    _field.delegate=nil;[_field removeFromSuperview];_field=nil;
    [self.window makeFirstResponder:self];[self refresh];
}
- (BOOL)commitText {
    if(!_field)return YES;
    if(_field.hasMarkedText)return NO;
    NSString *text=_field.string;
    if(text.length){
        NSSize size=[text sizeWithAttributes:@{NSFontAttributeName:_field.font}];
        ed_text(_doc,_textOrigin,CGPointMake(ceil(size.width),ceil(size.height)),text.UTF8String);
    }
    [self endText];return YES;
}
- (BOOL)textView:(NSTextView *)view doCommandBySelector:(SEL)command {
    if(view.hasMarkedText)return NO;
    if(command==@selector(insertNewline:)){
        if(NSApp.currentEvent.modifierFlags&NSEventModifierFlagShift){
            [view insertText:@"\n" replacementRange:view.selectedRange];
        }else [self commitText];
        return YES;
    }
    if(command==@selector(cancelOperation:)){[self endText];return YES;}
    return NO;
}
- (void)cancel {
    if(self.draggingOut)return;
    if(self.working){_ticket++;self.working=NO;[self refresh];return;}
    if(_field){[self endText];return;}
    if(ed_escape(_doc)){[self refresh];return;}
    if(self.finish)self.finish(YES);
}
- (void)switchTool:(unsigned)tool {
    if(self.working||![self commitText])return;
    ed_tool(_doc,tool);
    [self refresh];
}
- (void)chooseStyle:(NSMenuItem *)item {
    EditorView v=ed_view(_doc);
    unsigned color=item.tag>=100?v.color:(unsigned)item.tag;
    CGFloat width=item.tag>=100?item.tag-100:v.width;
    ed_style(_doc,color,width);
    [NSUserDefaults.standardUserDefaults setInteger:color forKey:@"ink"];
    [NSUserDefaults.standardUserDefaults setDouble:width forKey:@"lineWidth"];
    [self refresh];
}
- (void)styleMenu:(NSButton *)sender {
    BOOL colors=sender.tag==ColorTag;
    NSMenu *menu=[NSMenu new];
    NSArray *labels=colors?@[@"赤",@"青",@"緑",@"オレンジ",@"黒",@"白"]:@[@"細い　2 pt",@"標準　4 pt",@"太い　6 pt",@"極太　9 pt"];
    const int widths[]={2,4,6,9};
    EditorView v=ed_view(_doc);
    for(NSUInteger i=0;i<labels.count;i++){
        NSMenuItem *m=[menu addItemWithTitle:labels[i] action:@selector(chooseStyle:) keyEquivalent:@""];
        m.target=self;m.tag=colors?(NSInteger)i:100+widths[i];
        if(colors){
            m.image=[NSImage imageWithSize:NSMakeSize(16,16) flipped:NO drawingHandler:^BOOL(NSRect r) {
                [SatColor((unsigned)i) setFill];[[NSBezierPath bezierPathWithOvalInRect:NSInsetRect(r,1,1)] fill];return YES;
            }];
        }
        m.state=(colors?v.color==i:v.width==widths[i])?NSControlStateValueOn:NSControlStateValueOff;
    }
    [menu popUpMenuPositioningItem:nil atLocation:NSMakePoint(0,-4) inView:sender];
}
- (void)clicked:(NSButton *)button {
    if(self.working)return;
    [self.window makeFirstResponder:self];
    switch(button.tag){
        case UndoTag:ed_history(_doc,false);break;
        case RedoTag:ed_history(_doc,true);break;
        case CopyTag:[self copyImage];return;
        case SaveTag:[self saveImage];return;
        case CloseTag:if(self.finish)self.finish(YES);return;
        case ColorTag:case WidthTag:[self styleMenu:button];break;
        default:[self switchTool:(unsigned)button.tag];break;
    }
    [self refresh];
}
- (BOOL)performKeyEquivalent:(NSEvent *)e {
    if(!(e.modifierFlags&NSEventModifierFlagCommand))return [super performKeyEquivalent:e];
    NSString *key=e.charactersIgnoringModifiers.lowercaseString;
    BOOL shift=(e.modifierFlags&NSEventModifierFlagShift)!=0;
    if(self.working)return YES;
    if(_field){
        if([key isEqual:@"c"]){[_field copy:self];return YES;}
        if([key isEqual:@"v"]){[_field pasteAsPlainText:self];return YES;}
        if([key isEqual:@"a"]){[_field selectAll:self];return YES;}
        if([key isEqual:@"x"]){[_field cut:self];return YES;}
        if([key isEqual:@"z"]){
            if(shift)[_field.undoManager redo];else [_field.undoManager undo];
            return YES;
        }
        return [super performKeyEquivalent:e];
    }
    if([key isEqual:@"c"]){[self copyImage];return YES;}
    if([key isEqual:@"s"]){[self saveImage];return YES;}
    if([key isEqual:@"z"])ed_history(_doc,shift);
    else if([key isEqual:@"a"])ed_full(_doc);
    else if([key isEqual:@"w"]){[self cancel];return YES;}
    else return [super performKeyEquivalent:e];
    [self refresh];return YES;
}
- (void)keyDown:(NSEvent *)e {
    if(e.keyCode==53){[self cancel];return;}
    if(self.working||_field)return;
    if(e.modifierFlags&NSEventModifierFlagCommand){[self performKeyEquivalent:e];return;}
    BOOL shift=(e.modifierFlags&NSEventModifierFlagShift)!=0;
    EditorView v=ed_view(_doc);
    switch(e.keyCode){
        case 36:case 76:[self copyImage];return;
        case 51:case 117:ed_delete(_doc);break;
        case 123:ed_nudge(_doc,CGPointMake(-1,0),shift);break;
        case 124:ed_nudge(_doc,CGPointMake(1,0),shift);break;
        case 125:ed_nudge(_doc,CGPointMake(0,1),shift);break;
        case 126:ed_nudge(_doc,CGPointMake(0,-1),shift);break;
        case 48:[self switchTool:(v.tool+(shift?7:1))%8];return;
        case 49:_otherSide=!_otherSide;break;
        default:{
            NSString *key=e.charactersIgnoringModifiers.lowercaseString;
            if(key.length!=1)return;
            NSRange pos=[@"varotpxb" rangeOfString:key];
            if(pos.location!=NSNotFound)[self switchTool:(unsigned)pos.location];
            else if([key isEqual:@"h"])_bar.hidden=!_bar.hidden;
            return;
        }
    }
    [self refresh];
}
- (SatBitmap *)bitmap {
    return [[SatBitmap alloc]initWithEditor:_doc image:_source scale:_scale];
}
- (void)exportPNG:(void (^)(NSData *))ready {
    if(self.working||![self commitText])return;
    SatBitmap *bitmap=self.bitmap;
    if(!bitmap){NSBeep();return;}
    self.working=YES;
    NSUInteger version=++_ticket;
    [self refresh];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0),^{
        NSData *png=bitmap.png;
        dispatch_async(dispatch_get_main_queue(),^{
            if(version!=self->_ticket)return;
            self.working=NO;
            if(png)ready(png);
            else [self showNotice:@"PNGを作成できませんでした"];
            [self refresh];
        });
    });
}
- (NSPasteboard *)copyTarget {return NSPasteboard.generalPasteboard;}
- (void)copyImage {
    [self exportPNG:^(NSData *data){
        NSPasteboard *pb=[self copyTarget];
        [pb prepareForNewContentsWithOptions:NSPasteboardContentsCurrentHostOnly];
        if([pb setData:data forType:NSPasteboardTypePNG]){
            if(self.finish)self.finish(YES);
        }else [self showNotice:@"コピーできませんでした。再試行してください"];
    }];
}
- (void)saveImage {
    [self exportPNG:^(NSData *data){
        NSSavePanel *panel=[NSSavePanel savePanel];
        panel.allowedContentTypes=@[UTTypePNG];
        panel.nameFieldStringValue=SatFilename();
        panel.canCreateDirectories=YES;
        self.working=YES;
        [self.window orderOut:nil];
        NSModalResponse response=[panel runModal];
        self.working=NO;
        NSError *error=nil;
        if(response==NSModalResponseOK){
            if([data writeToURL:panel.URL options:NSDataWritingAtomic error:&error]){
                if(self.finish)self.finish(YES);
                return;
            }
            [[NSAlert alertWithError:error] runModal];
        }
        [self.window makeKeyAndOrderFront:nil];
        [self.window makeFirstResponder:self];
    }];
}
- (void)dragImageWithEvent:(NSEvent *)event {
    if(self.working||_field)return;
    SatBitmap *bitmap=self.bitmap;
    NSData *data=bitmap.png;
    if(!data)return;
    SatPromise *item=[[SatPromise alloc]init];
    item.fileType=UTTypePNG.identifier;item.delegate=item;
    item.pngData=data;item.name=SatFilename();
    NSDraggingItem *drag=[[NSDraggingItem alloc]initWithPasteboardWriter:item];
    NSImage *thumbnail=[[NSImage alloc]initWithData:data];
    NSPoint origin=[self convertPoint:event.locationInWindow fromView:nil];
    CGFloat k=MIN(1,150./MAX(bitmap.width,bitmap.height));
    [drag setDraggingFrame:NSMakeRect(origin.x-20,origin.y-20,bitmap.width*k,bitmap.height*k) contents:thumbnail];
    self.working=YES;self.draggingOut=YES;
    NSDraggingSession *session=[self beginDraggingSessionWithItems:@[drag] event:event source:self];
    session.animatesToStartingPositionsOnCancelOrFail=NO;
}
- (NSDragOperation)draggingSession:(NSDraggingSession *)session sourceOperationMaskForDraggingContext:(NSDraggingContext)context {
    return NSDragOperationCopy;
}
- (void)draggingSession:(NSDraggingSession *)session willBeginAtPoint:(NSPoint)point {
    self.window.ignoresMouseEvents=YES;
    self.window.alphaValue=0;
}
- (void)draggingSession:(NSDraggingSession *)session endedAtPoint:(NSPoint)point operation:(NSDragOperation)operation {
    self.working=NO;self.draggingOut=NO;
    if(operation!=NSDragOperationNone){if(self.finish)self.finish(NO);return;}
    self.window.alphaValue=1;self.window.ignoresMouseEvents=NO;
    [NSApp activate];[self.window makeKeyAndOrderFront:nil];[self.window makeFirstResponder:self];
    [self refresh];
}
@end
