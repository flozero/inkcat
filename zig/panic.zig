// Quand Zig trouve une erreur (dépassement, index hors du tableau…) : un message sur stderr, puis arrêt.
// À mettre dans chaque fichier Zig (sans ça, il emporte des centaines de Ko de std) :
//   pub const panic = @import("panic").panic;
const std = @import("std");

extern fn write(fd: c_int, data: [*]const u8, size: usize) isize;
extern fn abort() noreturn;

fn stop(message: []const u8, _: ?usize) noreturn {
    _ = write(2, message.ptr, message.len);
    _ = write(2, "\n", 1);
    abort();
}

pub const panic = std.debug.FullPanic(stop);
