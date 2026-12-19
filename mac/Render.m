#import "Canvas.h"

NSColor *SatColor(unsigned index) {
    static NSArray *colors;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        colors = @[
            [NSColor colorWithSRGBRed:0.97 green:0.17 blue:0.18 alpha:1],
            [NSColor colorWithSRGBRed:0.09 green:0.41 blue:0.99 alpha:1],
            [NSColor colorWithSRGBRed:0.04 green:0.71 blue:0.43 alpha:1],
            [NSColor colorWithSRGBRed:1 green:0.66 blue:0.01 alpha:1],
            [NSColor colorWithSRGBRed:0.08 green:0.09 blue:0.12 alpha:1],
            NSColor.whiteColor
        ];
    });
    return colors[MIN(index,5)];
}
NSFont *SatFont(double thickness) {
    return [NSFont systemFontOfSize:12+thickness*3 weight:NSFontWeightBold];
}
NSString *SatFilename(void) {
    NSDateFormatter *fmt=[NSDateFormatter new];
    fmt.locale=[NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"];
    fmt.dateFormat=@"'Satto'yyyyMMddHHmmssSSS'.png'";
    return [fmt stringFromDate:[NSDate date]];
}
void SatDrawImage(CGContextRef c, CGImageRef image, CGRect dest) {
    CGContextSaveGState(c);
    CGContextTranslateCTM(c,dest.origin.x,CGRectGetMaxY(dest));
    CGContextScaleCTM(c,1,-1);
    CGContextDrawImage(c,CGRectMake(0,0,dest.size.width,dest.size.height),image);
    CGContextRestoreGState(c);
}
static void SatGrip(NSPoint point, NSColor *tint) {
    NSRect r=NSMakeRect(point.x-3.5,point.y-3.5,7,7);
    NSBezierPath *path=[NSBezierPath bezierPathWithRoundedRect:r xRadius:2 yRadius:2];
    [NSColor.whiteColor setFill]; [path fill];
    path.lineWidth=1.5; [tint setStroke]; [path stroke];
}
void SatDrawHandles(NSRect r,NSColor *tint) {
    CGFloat x[]={NSMinX(r),NSMidX(r),NSMaxX(r)}, y[]={NSMinY(r),NSMidY(r),NSMaxY(r)};
    for(int i=0;i<3;i++)for(int j=0;j<3;j++)if(i!=1||j!=1)SatGrip(NSMakePoint(x[i],y[j]),tint);
}
typedef struct {
    CGImageRef source;
    CGPoint scale;
    CGRect crop;
    BOOL controls;
} Scene;

static void MosaicRegion(Scene *scene, CGRect r, CGContextRef ctx) {
    // Sample only inside the output region, including for a partially cropped mask.
    r=CGRectIntersection(r,scene->crop);
    if(CGRectIsEmpty(r))return;
    CGPoint s=scene->scale;
    CGRect pixels=CGRectIntegral(CGRectApplyAffineTransform(r,CGAffineTransformMakeScale(s.x,s.y)));
    CGImageRef piece=CGImageCreateWithImageInRect(scene->source,pixels);
    if(!piece)return;
    size_t w=MAX(1,floor(r.size.width/11)), h=MAX(1,floor(r.size.height/11));
    CGColorSpaceRef space=CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef tiny=CGBitmapContextCreate(NULL,w,h,8,0,space,(CGBitmapInfo)kCGImageAlphaPremultipliedLast);
    CGColorSpaceRelease(space);
    if(tiny) {
        CGContextSetInterpolationQuality(tiny,kCGInterpolationHigh);
        CGContextDrawImage(tiny,CGRectMake(0,0,w,h),piece);
        CGImageRef blocks=CGBitmapContextCreateImage(tiny);
        if(blocks) {
            CGContextSetInterpolationQuality(ctx,kCGInterpolationNone);
            SatDrawImage(ctx,blocks,r);
            CGImageRelease(blocks);
        }
        CGContextRelease(tiny);
    }
    CGImageRelease(piece);
}
static void Render(void *user, const Drawing *d) {
    Scene *scene=user;
    CGContextRef ctx=NSGraphicsContext.currentContext.CGContext;
    CGRect r=CGRectStandardize(CGRectMake(d->a.x,d->a.y,d->b.x-d->a.x,d->b.y-d->a.y));
    NSColor *color=SatColor(d->color);
    NSColor *edge=d->color==5? [NSColor colorWithWhite:0.1 alpha:0.9] : NSColor.whiteColor;
    CGContextSaveGState(ctx);
    CGContextSetLineJoin(ctx,kCGLineJoinRound);
    CGContextSetLineCap(ctx,kCGLineCapRound);
    [color setFill];[color setStroke];
    CGContextSetLineWidth(ctx,d->width);
    switch (d->tool) {
        case Arrow:
            if(d->count==0)break;
            [edge setStroke];
            CGContextSetLineWidth(ctx,MAX(2,d->width*0.9));
            CGContextAddLines(ctx,d->points,d->count);CGContextClosePath(ctx);
            CGContextStrokePath(ctx);
            CGContextAddLines(ctx,d->points,d->count);CGContextClosePath(ctx);
            CGContextFillPath(ctx);
            break;
        case BoxTool: case Oval:
            for(int i=0;i<2;i++){
                [(i?color:edge) setStroke];
                CGContextSetLineWidth(ctx,d->width+(i?0:2.5));
                if(d->tool==Oval)CGContextStrokeEllipseInRect(ctx,r);
                else CGContextStrokeRect(ctx,r);
            }
            break;
        case Pen:
            if(d->count>1){CGContextAddLines(ctx,d->points,d->count);CGContextStrokePath(ctx);}
            break;
        case TextTool:{
            NSString *text=[NSString stringWithUTF8String:d->text];
            NSFont *font=SatFont(d->width);
            [text drawAtPoint:d->a withAttributes:@{NSFontAttributeName:font,
                  NSForegroundColorAttributeName:color,NSStrokeColorAttributeName:edge,NSStrokeWidthAttributeName:@(-6.0)}];
            [text drawAtPoint:d->a withAttributes:@{NSFontAttributeName:font,NSForegroundColorAttributeName:color}];
            break;
        }
        case Mosaic:MosaicRegion(scene,r,ctx);break;
        case Black:{
            CGPoint s=scene->scale;
            CGRect bounds=CGRectIntegral(CGRectApplyAffineTransform(r,CGAffineTransformMakeScale(s.x,s.y)));
            CGContextSetShouldAntialias(ctx,false);
            CGContextSetRGBFillColor(ctx,0,0,0,1);
            CGContextFillRect(ctx,CGRectApplyAffineTransform(bounds,CGAffineTransformMakeScale(1./s.x,1./s.y)));
            break;
        }
    }
    CGContextRestoreGState(ctx);
    if(d->selected&&scene->controls){
        NSColor *tint=SatColor(1);
        if(d->tool==Arrow){SatGrip(d->a,tint);SatGrip(d->b,tint);}
        else {
            [tint setStroke];
            NSBezierPath *outline=[NSBezierPath bezierPathWithRect:NSInsetRect(r,-3,-3)];
            CGFloat dash[]={4,3};[outline setLineDash:dash count:2 phase:0];[outline stroke];
            if(d->tool!=TextTool&&d->tool!=Pen)SatDrawHandles(r,tint);
        }
    }
}
void SatDrawMarks(Editor *doc,CGImageRef image,CGPoint scale,BOOL controls) {
    CGRect crop=ed_view(doc).crop;
    Scene scene={image,scale,crop,controls};
    CGContextRef c=NSGraphicsContext.currentContext.CGContext;
    CGContextSaveGState(c);
    CGContextClipToRect(c,crop);
    ed_draw(doc,&scene,Render);
    CGContextRestoreGState(c);
}

@implementation SatBitmap
- (instancetype)initWithEditor:(Editor *)doc image:(CGImageRef)image scale:(CGPoint)s {
    if(!(self=[super init]))return nil;
    EditorView v=ed_view(doc);
    if(v.busy || CGRectIsEmpty(v.crop))return nil;
    CGRect px=v.pixel_crop;
    _width=px.size.width;
    _height=px.size.height;
    if(!_width||!_height||_width*_height>100000000)return nil;
    _pixels=[NSMutableData dataWithLength:_width*_height*4];
    CGColorSpaceRef cs=CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef ctx=CGBitmapContextCreate(_pixels.mutableBytes,_width,_height,8,_width*4,cs,
                         kCGImageAlphaPremultipliedLast|kCGBitmapByteOrder32Big);
    CGColorSpaceRelease(cs);
    if(!ctx)return nil;
    CGContextSetRGBFillColor(ctx,1,1,1,1);
    CGContextFillRect(ctx,CGRectMake(0,0,_width,_height));
    CGContextSetInterpolationQuality(ctx,kCGInterpolationNone);
    CGImageRef part=CGImageCreateWithImageInRect(image,px);
    if(!part){CGContextRelease(ctx);return nil;}
    CGContextDrawImage(ctx,CGRectMake(0,0,_width,_height),part);
    CGImageRelease(part);
    CGContextTranslateCTM(ctx,-px.origin.x,_height+px.origin.y);
    CGContextScaleCTM(ctx,s.x,-s.y);
    [NSGraphicsContext saveGraphicsState];
    NSGraphicsContext.currentContext=[NSGraphicsContext graphicsContextWithCGContext:ctx flipped:YES];
    SatDrawMarks(doc,image,s,NO);
    [NSGraphicsContext restoreGraphicsState];
    CGContextFlush(ctx);
    CGContextRelease(ctx);
    // Last pass after all drawing, also covers the entire boundary of each mask.
    ed_mask(doc,_pixels.mutableBytes,_pixels.length);
    return self;
}
- (NSData *)png {
    Bytes bytes=ed_encode(_pixels.bytes,(uint32_t)_width,(uint32_t)_height);
    if(!bytes.ptr)return nil;
    return [[NSData alloc] initWithBytesNoCopy:bytes.ptr length:bytes.len deallocator:^(void *memory,NSUInteger len){
        ed_free_png(memory,len);
    }];
}
@end

// An entirely synthetic page for trying annotation before granting screen access.
NSImage *SatSample(void) {
    return [NSImage imageWithSize:NSMakeSize(720,400) flipped:YES drawingHandler:^BOOL(NSRect frame) {
        [NSColor.whiteColor setFill];NSRectFill(frame);
        NSColor *text=[NSColor colorWithWhite:.12 alpha:1];
        [@"週間アクセス数" drawAtPoint:NSMakePoint(45,32) withAttributes:@{NSFontAttributeName:SatFont(4),NSForegroundColorAttributeName:text}];
        [@"サンプル" drawAtPoint:NSMakePoint(605,40) withAttributes:@{NSFontAttributeName:SatFont(1),NSForegroundColorAttributeName:NSColor.systemGrayColor}];
        NSBezierPath *line=[NSBezierPath bezierPath];
        for(int i=0;i<5;i++){
            [[NSColor colorWithWhite:0.9 alpha:1] setFill];NSRectFill(NSMakeRect(47,92+i*59,629,1));
        }
        int y[]={263,222,251,214,104,182,157};
        for(int i=0;i<7;i++){
            NSPoint q=NSMakePoint(59+100*i,y[i]);
            if(i)[line lineToPoint:q];else[line moveToPoint:q];
            [SatColor(1) setFill];[[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(q.x-6,q.y-6,12,12)] fill];
            [[@"月火水木金土日" substringWithRange:NSMakeRange(i,1)] drawAtPoint:NSMakePoint(q.x-8,341)
                  withAttributes:@{NSFontAttributeName:SatFont(1),NSForegroundColorAttributeName:text}];
        }
        [SatColor(1) setStroke];line.lineWidth=4;[line stroke];return YES;
    }];
}
