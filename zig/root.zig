// Zig starts here for every .zig file: this file loads yours and replaces Zig's default panic.
pub const panic = @import("panic.zig").panic;

comptime {
    _ = @import("file");
}
