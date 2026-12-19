#import <AppKit/AppKit.h>

int main(int argc, const char **argv) {
    @autoreleasepool {
        if(argc!=2)return 1;
        NSString *dir=[NSString stringWithUTF8String:argv[1]];
        for(int size=16;size<=512;size*=2)for(int scale=1;scale<=2;scale++){
            if(size==64)continue;
            int n=size*scale;
            NSBitmapImageRep *rep=[[NSBitmapImageRep alloc]initWithBitmapDataPlanes:NULL pixelsWide:n pixelsHigh:n
                bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace
                bytesPerRow:0 bitsPerPixel:0];
            [NSGraphicsContext saveGraphicsState];
            NSGraphicsContext.currentContext=[NSGraphicsContext graphicsContextWithBitmapImageRep:rep];
            CGContextRef c=NSGraphicsContext.currentContext.CGContext;
            CGContextScaleCTM(c,n/1024.,n/1024.);
            NSBezierPath *tile=[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(100,100,824,824) xRadius:191 yRadius:191];
            CGContextSaveGState(c);
            CGContextSetShadowWithColor(c,CGSizeMake(0,-8),16,[NSColor colorWithWhite:0 alpha:.32].CGColor);
            [NSColor.blackColor setFill];[tile fill];CGContextRestoreGState(c);
            NSGradient *fill=[[NSGradient alloc]initWithStartingColor:[NSColor colorWithSRGBRed:.06 green:.095 blue:.18 alpha:1]
                endingColor:[NSColor colorWithSRGBRed:.18 green:.24 blue:.37 alpha:1]];
            [fill drawInBezierPath:tile angle:75];
            [[NSColor colorWithWhite:1 alpha:.21] setStroke];tile.lineWidth=5;[tile stroke];
            for(int i=0;i<4;i++){
                CGContextSaveGState(c);
                CGContextTranslateCTM(c,512,512);
                CGContextRotateCTM(c,M_PI_2*i);
                CGPoint pts[]={{-250,107},{-250,250},{-107,250}};
                CGContextSetStrokeColorWithColor(c,NSColor.whiteColor.CGColor);
                CGContextSetLineWidth(c,51);CGContextSetLineCap(c,kCGLineCapRound);CGContextSetLineJoin(c,kCGLineJoinRound);
                CGContextAddLines(c,pts,3);CGContextStrokePath(c);CGContextRestoreGState(c);
            }
            CGPoint arrow[]={{278,330},{495,547},{393,574},{690,678},{633,366},{567,469},{306,300}};
            CGContextAddLines(c,arrow,7);CGContextClosePath(c);
            CGContextSetLineJoin(c,kCGLineJoinRound);CGContextSetLineWidth(c,18);
            CGContextSetRGBStrokeColor(c,1,.26,.21,1);CGContextSetRGBFillColor(c,1,.26,.21,1);
            CGContextDrawPath(c,kCGPathFillStroke);
            [NSGraphicsContext restoreGraphicsState];
            NSString *name=[NSString stringWithFormat:@"icon_%dx%d%@.png",size,size,scale==1?@"":@"@2x"];
            if(![[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}]
                  writeToFile:[dir stringByAppendingPathComponent:name] atomically:YES])return 2;
        }
    }
    return 0;
}
