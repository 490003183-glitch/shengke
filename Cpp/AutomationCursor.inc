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
static NSCursor *automationPencilCursor() {
    static NSCursor *cursor;
    if (!cursor) {
        NSImage *image = [NSImage imageWithSize:NSMakeSize(22, 22) flipped:NO
            drawingHandler:^BOOL(NSRect) {
                NSBezierPath *p = [NSBezierPath bezierPath];
                [p moveToPoint:NSMakePoint(2, 2)];
                [p lineToPoint:NSMakePoint(4, 9)];
                [p lineToPoint:NSMakePoint(15, 20)];
                [p lineToPoint:NSMakePoint(20, 15)];
                [p lineToPoint:NSMakePoint(9, 4)];
                [p closePath];
                [NSColor.whiteColor setFill]; [p fill];
                [NSColor.blackColor setStroke]; p.lineWidth = 1.4; [p stroke];
                [NSBezierPath strokeLineFromPoint:NSMakePoint(4, 9) toPoint:NSMakePoint(9, 4)];
                [NSBezierPath strokeLineFromPoint:NSMakePoint(13, 18) toPoint:NSMakePoint(18, 13)];
                return YES;
            }];
        cursor = [[NSCursor alloc] initWithImage:image hotSpot:NSMakePoint(2, 20)];
    }
    return cursor;
}
// Mouse movement shares the click hit test. Skip automation points to the left of the hit area.
template <class Position>
static NSInteger automationPointHit(const AutomationCurve &curve, Frame first, NSPoint mouse,
                                    Position position) {
    auto point = std::lower_bound(curve.points.begin(), curve.points.end(), first,
                                  [](const auto &p, Frame frame) { return p.frame < frame; });
    for (; point != curve.points.end(); ++point) {
        NSPoint p = position(*point);
        if (p.x > mouse.x + 8) break;
        if (std::hypot(p.x - mouse.x, p.y - mouse.y) <= 8)
            return point - curve.points.begin();
    }
    return -1;
}
@protocol SKAutomationCursor
- (void)automationCursor:(NSEventModifierFlags)flags;
@end
