// Optional regeneration of the project's original waveform icon; no Swift build dependency.
#import <AppKit/AppKit.h>
#include <array>
int main(int argc, char **argv) {
    @autoreleasepool {
        if (argc != 2)
            return 2;
        NSURL *folder = [NSURL fileURLWithPath:@(argv[1]) isDirectory:YES];
        NSError *error = nil;
        if (![[NSFileManager defaultManager] createDirectoryAtURL:folder
                                      withIntermediateDirectories:YES
                                                       attributes:nil
                                                            error:&error])
            return 1;
        for (int size : {16, 32, 128, 256, 512})
            for (int scale : {1, 2}) {
                CGFloat p = size * scale;
                NSBitmapImageRep *bitmap =
                    [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nil
                                                            pixelsWide:p
                                                            pixelsHigh:p
                                                         bitsPerSample:8
                                                       samplesPerPixel:4
                                                              hasAlpha:YES
                                                              isPlanar:NO
                                                        colorSpaceName:NSCalibratedRGBColorSpace
                                                           bytesPerRow:0
                                                          bitsPerPixel:0];
                [NSGraphicsContext saveGraphicsState];
                NSGraphicsContext.currentContext =
                    [NSGraphicsContext graphicsContextWithBitmapImageRep:bitmap];
                [[NSColor colorWithCalibratedRed:.08 green:.14 blue:.17 alpha:1] setFill];
                [[NSBezierPath
                    bezierPathWithRoundedRect:NSMakeRect(p * .05, p * .05, p * .9, p * .9)
                                      xRadius:p * .21
                                      yRadius:p * .21] fill];
                [[NSColor colorWithCalibratedRed:.43 green:.92 blue:.76 alpha:1] setFill];
                std::array<double, 7> heights{.12, .26, .47, .66, .36, .53, .22};
                for (int i = 0; i < 7; ++i) {
                    CGFloat w = p * .055, h = p * heights[i];
                    [[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(p * .225 + i * p * .083,
                                                                        (p - h) / 2, w, h)
                                                     xRadius:w / 2
                                                     yRadius:w / 2] fill];
                }
                [NSGraphicsContext restoreGraphicsState];
                NSString *name = [NSString
                    stringWithFormat:@"icon_%dx%d%@.png", size, size, scale == 2 ? @"@2x" : @""];
                if (![[bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}]
                        writeToURL:[folder URLByAppendingPathComponent:name]
                           options:NSDataWritingAtomic
                             error:&error])
                    return 1;
            }
    }
    return 0;
}
