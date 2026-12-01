// A vector cursor remains sharp on Retina displays and needs no external image asset.
static NSCursor *automationEraserCursor() {
    static NSCursor *cursor;
    if (!cursor) {
        NSImage *image = [NSImage imageWithSize:NSMakeSize(24, 24) flipped:NO
            drawingHandler:^BOOL(NSRect) {
                NSBezierPath *p = [NSBezierPath bezierPath];
                [p moveToPoint:NSMakePoint(3, 8)];
                [p lineToPoint:NSMakePoint(14, 20)];
                [p lineToPoint:NSMakePoint(22, 13)];
                [p lineToPoint:NSMakePoint(11, 2)];
                [p lineToPoint:NSMakePoint(7, 2)];
                [p closePath];
                [NSColor.whiteColor setFill]; [p fill];
                [NSColor.blackColor setStroke]; p.lineWidth = 1.5; [p stroke];
                NSBezierPath *stripe = [NSBezierPath bezierPath];
                [stripe moveToPoint:NSMakePoint(8, 13)];
                [stripe lineToPoint:NSMakePoint(16, 6)];
                stripe.lineWidth = 2; [stripe stroke];
                return YES;
            }];
        cursor = [[NSCursor alloc] initWithImage:image hotSpot:NSMakePoint(7, 21)];
    }
    return cursor;
}
@protocol SKAutomationCursor
- (void)automationCursor:(NSEventModifierFlags)flags;
@end
