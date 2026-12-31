const c = @import("c");
const std = @import("std");

export fn now_ms() c_long {
    var t: std.c.timespec = undefined;
    _ = std.c.clock_gettime(std.c.clockid_t.MONOTONIC, &t);
    const full_sec_in_ms = t.sec *% 1_000;
    const rest_sec_in_ms = @divTrunc(t.nsec, 1_000_000);
    return full_sec_in_ms +% rest_sec_in_ms;
}

export fn sleep_ms(ms: c_long) void {
    var t: std.c.timespec = undefined;
    t = std.c.timespec{
        .nsec = @rem(ms, 1_000) * 1_000_000,
        .sec = @divTrunc(ms, 1_000),
    };
    _ = std.c.nanosleep(&t, null);
}

export fn clock_ms() c_longlong {
    var t: std.c.timespec = undefined;
    _ = std.c.clock_gettime(std.c.clockid_t.REALTIME, &t);
    const full_sec_in_ms = @as(c_longlong, t.sec) * 1_000;
    const rest_sec_in_ms = @divTrunc(t.nsec, 1_000_000);
    return full_sec_in_ms +% rest_sec_in_ms;
}

test "test time for now_ms" {
    const starting_time: c_long = now_ms();
    sleep_ms(1000);
    const end_time: c_long = now_ms();
    try std.testing.expect(end_time - starting_time >= 1000 and end_time - starting_time < 1050);
}

test "test time for clock_ms" {
    const starting_time: c_longlong = clock_ms();
    sleep_ms(1000);
    const end_time: c_longlong = clock_ms();
    try std.testing.expect(end_time - starting_time >= 1000 and end_time - starting_time < 1050);
}
