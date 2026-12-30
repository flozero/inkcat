const c = @cImport({
    @cInclude("fcntl.h");
    @cInclude("unistd.h");
});
const std = @import("std");

pub const panic = @import("panic").panic;

// if you want the proc to be max for actions 1 to max 0 to normal works on interactive governor
const boost = "/sys/devices/system/cpu/cpu0/cpufreq/interactive/boost";

var fd: ?c_int = null;

export fn cpu_boost(on: c_int) void {
    boost_file(boost, on);
}

fn boost_file(path: [*c]const u8, on: c_int) void {
    const file = fd orelse c.open(path, c.O_WRONLY);
    fd = file;
    const buf = if (on != 0) "1" else "0";
    if (file >= 0)
        _ = c.write(file, buf, 1);
}

test "file there: writes 1 then 0" {
    const path = "/tmp/cpu-boot-test";
    const read_write: c_int = 0o600; // les droits : moi seul, lire et écrire
    const out = c.open(path, c.O_RDWR | c.O_CREAT | c.O_TRUNC, read_write);
    defer _ = c.unlink(path);
    defer _ = c.close(out);

    fd = null;
    boost_file(path, 1);
    boost_file(path, 0);

    var text: [8]u8 = undefined;
    const n = c.read(out, &text, text.len);

    try std.testing.expectEqualStrings("10", text[0..@intCast(n)]);
}
