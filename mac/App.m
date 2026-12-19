#import "Canvas.h"
#import <Carbon/Carbon.h>
#import <ScreenCaptureKit/ScreenCaptureKit.h>
#import <QuartzCore/QuartzCore.h>
#import <mach/mach.h>

static NSString *const shortcutNames[]={@"⇧⌘2",@"⌥⌘2",@"⌃⌥2",@"なし"};
static const UInt32 shortcutMasks[]={shiftKey|cmdKey,optionKey|cmdKey,controlKey|optionKey,0};
static const UInt32 satSignature=0x53617474;

@interface SatApp : NSObject <NSApplicationDelegate,NSMenuDelegate>
@property(strong) NSStatusItem *status;
@property(strong) SatWindow *window;
@property(strong) NSRunningApplication *previous;
@property(nonatomic) EventHotKeyRef shortcut;
@property(nonatomic) NSUInteger binding;
@property(nonatomic) BOOL acquiring;
@property(nonatomic) BOOL showingPanel;
@property(nonatomic) NSUInteger generation;
@property(nonatomic) BOOL measuring;
@end

static OSStatus HotKey(EventHandlerCallRef ref,EventRef event,void *user) {
    EventHotKeyID key={0};
    if(GetEventParameter(event,kEventParamDirectObject,typeEventHotKeyID,NULL,sizeof(key),NULL,&key)!=noErr||
          key.signature!=satSignature)return eventNotHandledErr;
    SatApp *app=(__bridge SatApp *)user;
    if(key.id==1)[app performSelectorOnMainThread:@selector(capture:) withObject:nil waitUntilDone:NO];
    else [app performSelectorOnMainThread:@selector(abortCapture) withObject:nil waitUntilDone:NO];
    return noErr;
}
static NSScreen *ScreenAtPointer(void) {
    NSPoint point=NSEvent.mouseLocation;
    for(NSScreen *s in NSScreen.screens)if(NSPointInRect(point,s.frame))return s;
    return NSScreen.mainScreen;
}
static uint64_t footprint(void) {
    task_vm_info_data_t info={0};mach_msg_type_number_t count=TASK_VM_INFO_COUNT;
    if(task_info(mach_task_self(),TASK_VM_INFO,(task_info_t)&info,&count)!=KERN_SUCCESS)return 0;
    return info.phys_footprint;
}
static void LogStats(NSString *event) {
    fprintf(stderr,"Satto %s  footprint=%.2f MiB\n",event.UTF8String,footprint()/1048576.);
}

@implementation SatApp {
    EventHotKeyRef _cancelHotKey;
    EventHandlerRef _handler;
    NSMenuItem *_captureItem;
    NSMenu *_shortcuts;
}
- (NSMenuItem *)add:(NSString *)title to:(NSMenu *)menu action:(SEL)action {
    NSMenuItem *item=[menu addItemWithTitle:title action:action keyEquivalent:@""];
    item.target=self;return item;
}
- (BOOL)bind:(NSUInteger)choice {
    if(choice>3)return NO;
    if(self.shortcut&&choice==self.binding)return YES;
    EventHotKeyRef next=NULL;
    EventHotKeyID identifier={satSignature,1};
    if(choice<3&&RegisterEventHotKey(kVK_ANSI_2,shortcutMasks[choice],identifier,
                  GetApplicationEventTarget(),0,&next)!=noErr)return NO;
    if(self.shortcut)UnregisterEventHotKey(self.shortcut);
    self.shortcut=next;self.binding=choice;
    return YES;
}
- (void)changeShortcut:(NSMenuItem *)item {
    if([self bind:item.tag]){
        [NSUserDefaults.standardUserDefaults setInteger:item.tag forKey:@"shortcut"];
    }else [self alert:@"このキーは登録できません" detail:@"以前の設定を維持します。ほかの組み合わせを選んでください。"];
}
- (void)menuNeedsUpdate:(NSMenu *)menu {
    _captureItem.title=self.window?@"編集画面に戻る":self.acquiring?@"撮影を中止":
        [NSString stringWithFormat:@"範囲を撮る　 %@",self.binding<3?shortcutNames[self.binding]:@""];
    for(NSMenuItem *i in _shortcuts.itemArray)i.state=i.tag==(NSInteger)self.binding?NSControlStateValueOn:NSControlStateValueOff;
}
- (void)applicationDidFinishLaunching:(NSNotification *)note {
    self.status=[NSStatusBar.systemStatusBar statusItemWithLength:NSSquareStatusItemLength];
    NSStatusBarButton *b=self.status.button;
    b.image=[NSImage imageWithSystemSymbolName:@"camera.viewfinder" accessibilityDescription:@"Satto"];
    if(!b.image)b.title=@"S";
    b.toolTip=@"Satto";
    NSMenu *menu=[[NSMenu alloc]initWithTitle:@"Satto"];menu.delegate=self;
    _captureItem=[self add:@"範囲を撮る" to:menu action:@selector(capture:)];
    [self add:@"クリップボードの画像を編集" to:menu action:@selector(fromPasteboard:)];
    [self add:@"サンプルで試す" to:menu action:@selector(sample:)];
    [menu addItem:NSMenuItem.separatorItem];
    _shortcuts=[NSMenu new];
    [self add:@"ショートカット" to:menu action:nil].submenu=_shortcuts;
    for(NSInteger i=0;i<4;i++)[self add:shortcutNames[i] to:_shortcuts action:@selector(changeShortcut:)].tag=i;
    [self add:@"使い方" to:menu action:@selector(help:)];
    [self add:@"画面収録の設定を開く…" to:menu action:@selector(settings:)];
    [menu addItem:NSMenuItem.separatorItem];
    [self add:@"Satto を終了" to:menu action:@selector(quit:)];
    self.status.menu=menu;
    EventTypeSpec type={kEventClassKeyboard,kEventHotKeyPressed};
    OSStatus installed=InstallApplicationEventHandler(HotKey,1,&type,(__bridge void *)self,&_handler);
    NSUInteger choice=[NSUserDefaults.standardUserDefaults integerForKey:@"shortcut"];
    if(installed!=noErr||![self bind:choice]){
        self.binding=3;
        b.toolTip=@"Satto  •  ショートカット未登録";
        b.title=@"!";
    }
    [[NSWorkspace sharedWorkspace].notificationCenter addObserver:self selector:@selector(sleep:)
           name:NSWorkspaceWillSleepNotification object:nil];
    if(self.measuring){
        fprintf(stderr,"Satto hotkey=%s\n",shortcutNames[self.binding].UTF8String);
        LogStats(@"ready");
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW,3*NSEC_PER_SEC),dispatch_get_main_queue(),^{
            LogStats(@"idle");
            [NSApp terminate:nil];
        });
    }
    if([NSProcessInfo.processInfo.arguments containsObject:@"--verify-ui"]){
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW,600*NSEC_PER_MSEC),dispatch_get_main_queue(),^{
            [self sample:nil];
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW,450*NSEC_PER_MSEC),dispatch_get_main_queue(),^{
                SatCanvas *v=(SatCanvas *)self.window.contentView;
                fprintf(stderr,"Satto active=%d keyWindow=%d canvasFocus=%d hotkey=%s\n",NSApp.active,self.window.keyWindow,self.window.firstResponder==v,shortcutNames[self.binding].UTF8String);
                LogStats(@"sample");
                [v cancel];
                dispatch_after(dispatch_time(DISPATCH_TIME_NOW,2*NSEC_PER_SEC),dispatch_get_main_queue(),^{
                    LogStats(@"afterClosing");
                    [NSApp terminate:nil];
                });
            });
        });
    }
}
- (void)applicationWillTerminate:(NSNotification *)note {
    [self abortCapture];
    if(self.shortcut)UnregisterEventHotKey(self.shortcut);
    if(_handler)RemoveEventHandler(_handler);
    if(self.status)[NSStatusBar.systemStatusBar removeStatusItem:self.status];
}
- (void)quit:(id)sender {[NSApp terminate:nil];}
- (void)help:(id)sender {
    [self alert:@"Satto　撮って、描いて、コピー" detail:
        @"範囲をドラッグして、そのまま矢印を引きます。\nEnter または ⌘C でコピー、⌘S でPNG保存。ツールバーの左端から他のアプリへドラッグできます。\n\n"
        @"A  矢印　R  四角　O  楕円　T  文字　P  ペン\nX  モザイク　B  黒塗り　V  選択・移動\n⌘Z  取り消し　⇧⌘Z  やり直し　Esc  中止\n⌘A  全体を選択　Space  ツールバーを移動\n\n機密情報を隠すには黒塗りを使ってください。"];
}
- (void)alert:(NSString *)title detail:(NSString *)detail {
    self.showingPanel=YES;[NSApp activate];
    NSAlert *alert=[NSAlert new];
    alert.messageText=title;alert.informativeText=detail?:@"";
    [alert runModal];self.showingPanel=NO;
}
- (void)settings:(id)sender {
    [NSWorkspace.sharedWorkspace openURL:[NSURL URLWithString:
      @"x-apple.systempreferences:com.apple.preference.security?Privacy_ScreenCapture"]];
}
- (void)permissionHelp {
    self.showingPanel=YES;[NSApp activate];
    NSAlert *alert=[NSAlert new];
    alert.messageText=@"画面収録を許可してください";
    alert.informativeText=@"Satto は撮影を指示したときに静止画を1枚取得します。システム設定の「プライバシーとセキュリティ」で Satto の画面収録を許可し、必要ならアプリを開き直してください。";
    [alert addButtonWithTitle:@"システム設定を開く"];
    [alert addButtonWithTitle:@"閉じる"];
    if([alert runModal]==NSAlertFirstButtonReturn)[self settings:nil];
    self.showingPanel=NO;
}
- (void)rememberApp {
    NSRunningApplication *app=NSWorkspace.sharedWorkspace.frontmostApplication;
    self.previous=app.processIdentifier==NSProcessInfo.processInfo.processIdentifier?nil:app;
}
- (void)abortCapture {
    self.generation++;self.acquiring=NO;
    if(_cancelHotKey){UnregisterEventHotKey(_cancelHotKey);_cancelHotKey=NULL;}
}
- (void)capture:(id)sender {
    if(self.showingPanel)return;
    if(self.window){
        SatCanvas *c=(SatCanvas *)self.window.contentView;
        if(sender&&!c.working){[NSApp activate];[self.window makeKeyAndOrderFront:nil];}
        return;
    }
    if(self.acquiring){if(sender)[self abortCapture];return;}
    [self rememberApp];
    self.acquiring=YES;
    if(!CGPreflightScreenCaptureAccess()){
        self.showingPanel=YES;
        BOOL approved=CGRequestScreenCaptureAccess();
        self.showingPanel=NO;
        if(!approved){[self abortCapture];[self permissionHelp];return;}
    }
    NSScreen *screen=ScreenAtPointer();
    if(!screen){[self abortCapture];return;}
    CGDirectDisplayID display=[screen.deviceDescription[@"NSScreenNumber"] unsignedIntValue];
    NSRect frame=screen.frame;
    NSUInteger token=++self.generation;
    RegisterEventHotKey(kVK_Escape,0,(EventHotKeyID){satSignature,2},GetApplicationEventTarget(),0,&_cancelHotKey);
    // Let the status menu dismiss before taking a picture. The global hotkey
    // takes the immediate path and never activates this application first.
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,sender?150*NSEC_PER_MSEC:0),dispatch_get_main_queue(),^{
        if(token!=self.generation)return;
        SCScreenshotConfiguration *config=[SCScreenshotConfiguration new];
        config.showsCursor=NO;
        config.width=llround(frame.size.width*screen.backingScaleFactor);
        config.height=llround(frame.size.height*screen.backingScaleFactor);
        config.dynamicRange=SCScreenshotDynamicRangeSDR;
        [SCScreenshotManager captureScreenshotWithRect:CGDisplayBounds(display) configuration:config
            completionHandler:^(SCScreenshotOutput *output,NSError *error){
            dispatch_async(dispatch_get_main_queue(),^{
                if(token!=self.generation)return;
                [self abortCapture];
                if(!output.sdrImage||error){
                    if(!CGPreflightScreenCaptureAccess())[self permissionHelp];
                    else [self alert:@"撮影できませんでした" detail:error.localizedDescription?:@"もう一度お試しください。"];
                    return;
                }
                [self show:output.sdrImage frame:frame full:NO];
            });
        }];
    });
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW,2*NSEC_PER_SEC),dispatch_get_main_queue(),^{
        if(token==self.generation){
            [self abortCapture];
            [self alert:@"撮影を中止しました" detail:@"2秒以内に画像が届きませんでした。画面収録の設定を確認して、もう一度お試しください。"];
        }
    });
}
- (void)fromPasteboard:(id)sender {
    if(self.window||self.acquiring||self.showingPanel)return;
    [self rememberApp];
    NSImage *im=[[NSImage alloc]initWithPasteboard:NSPasteboard.generalPasteboard];
    [self openImage:im];
}
- (void)sample:(id)sender {
    if(self.window||self.acquiring||self.showingPanel)return;
    [self rememberApp];[self openImage:SatSample()];
}
- (void)openImage:(NSImage *)im {
    CGRect proposed=CGRectMake(0,0,im.size.width,im.size.height);
    CGImageRef cg=[im CGImageForProposedRect:&proposed context:nil hints:nil];
    if(!cg){[self alert:@"画像がありません" detail:@"画像をコピーしてからやり直してください。"];return;}
    NSScreen *screen=ScreenAtPointer();
    NSRect area=NSInsetRect(screen.visibleFrame,32,80);
    double w=CGImageGetWidth(cg),h=CGImageGetHeight(cg);
    if(w*h>100000000){[self alert:@"画像が大きすぎます" detail:@"1億画素以下の画像を指定してください。"];return;}
    double factor=MIN(NSWidth(area)/w,NSHeight(area)/h);
    factor=MIN(factor,MAX(1.,640/w));
    NSSize size=NSMakeSize(MAX(1,round(w*factor)),MAX(1,round(h*factor)));
    [self show:cg frame:NSMakeRect(round(NSMidX(area)-size.width/2),round(NSMidY(area)-size.height/2),size.width,size.height) full:YES];
}
- (void)show:(CGImageRef)image frame:(NSRect)frame full:(BOOL)full {
    NSSize imageSize=frame.size;
    if(full) {
        // Leave room for the toolbar even when the imported image is very small.
        frame=NSInsetRect(frame,-MAX(16,ceil((640-imageSize.width)/2)),-66);
    }
    SatWindow *win=[[SatWindow alloc]initWithContentRect:frame styleMask:NSWindowStyleMaskBorderless
        backing:NSBackingStoreBuffered defer:NO];
    win.releasedWhenClosed=NO;
    win.collectionBehavior=NSWindowCollectionBehaviorMoveToActiveSpace|NSWindowCollectionBehaviorFullScreenAuxiliary;
    win.level=NSStatusWindowLevel+1;
    win.hasShadow=full;
    win.opaque=YES;win.backgroundColor=NSColor.blackColor;
    win.excludedFromWindowsMenu=YES;
    win.acceptsMouseMovedEvents=YES;
    [win setFrame:frame display:NO];
    SatCanvas *canvas=[[SatCanvas alloc]initWithImage:image size:imageSize full:full];
    __weak SatApp *weak=self;
    canvas.finish=^(BOOL restore){[weak closeEditor:restore];};
    win.contentView=canvas;
    if(full) {
        canvas.frame=(NSRect){NSZeroPoint,frame.size};
        canvas.boundsOrigin=NSMakePoint((imageSize.width-frame.size.width)/2,-66);
    }
    self.window=win;
    [win makeFirstResponder:canvas];
    [win makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
    [win makeKeyWindow];
    [canvas refresh];
}
- (void)closeEditor:(BOOL)restore {
    if(!self.window)return;
    BOOL shouldRestore=restore&&NSApp.isActive;
    NSRunningApplication *previous=self.previous;self.previous=nil;
    SatWindow *window=self.window;self.window=nil;
    [window orderOut:nil];[window close];
    if(shouldRestore&&previous&&!previous.isTerminated)[previous activateWithOptions:0];
}
- (void)applicationDidChangeScreenParameters:(NSNotification *)note {
    if(self.acquiring)[self abortCapture];
    if(!self.window)return;
    if(![NSScreen.screens containsObject:self.window.screen]||!NSContainsRect(self.window.screen.frame,self.window.frame)){
        NSScreen *target=ScreenAtPointer();
        if(!target)return;
        NSRect v=target.visibleFrame;
        SatCanvas *canvas=(SatCanvas *)self.window.contentView;
        NSRect oldBounds=canvas.bounds;
        NSSize size=oldBounds.size;
        double scale=MIN(NSWidth(v)/size.width,NSHeight(v)/size.height);
        NSRect frame=NSMakeRect(NSMidX(v)-size.width*scale/2,NSMidY(v)-size.height*scale/2,size.width*scale,size.height*scale);
        [self.window setFrame:frame display:NO];canvas.bounds=oldBounds;[canvas refresh];
    }
}
- (void)sleep:(NSNotification *)note { [self abortCapture]; }
@end

int satto_run(void) {
    @autoreleasepool {
        NSApplication *app=NSApplication.sharedApplication;
        [app setActivationPolicy:NSApplicationActivationPolicyAccessory];
        NSArray<NSString *> *args=NSProcessInfo.processInfo.arguments;
        if([args containsObject:@"--smoke-test"])return SatSmoke(args.lastObject);
        if([args containsObject:@"--check-access"]){
            printf("screen_recording=%s\n",CGPreflightScreenCaptureAccess()?"granted":"not_granted");
            return 0;
        }
        __attribute__((objc_precise_lifetime)) SatApp *delegate=[SatApp new];
        delegate.measuring=[args containsObject:@"--measure-idle"];
        app.delegate=delegate;
        [app run];
        (void)delegate;
    }
    return 0;
}
