// Pour l'éditeur (ZLS lit ce fichier pour trouver les .h et le module panic) et pour voir les erreurs vite :
//   zig build check
// Les apps se compilent avec make : garder ici les mêmes dossiers et options que ZIG_FLAGS dans le Makefile.
const std = @import("std");

pub fn build(b: *std.Build) !void {
    const check = b.step("check", "Vérifie tous les fichiers Zig, sans rien compiler");
    b.default_step = check;

    const target = b.standardTargetOptions(.{});
    const panic = b.createModule(.{ .root_source_file = b.path("zig/panic.zig") });

    for ([_][]const u8{ "lib", "apps" }) |folder| {
        const io = b.graph.io;
        var dir = try b.build_root.handle.openDir(io, folder, .{ .iterate = true });
        defer dir.close(io);
        var files = try dir.walk(b.allocator);
        while (try files.next(io)) |file| {
            if (file.kind != .file or !std.mem.endsWith(u8, file.path, ".zig")) continue;
            const path = b.pathJoin(&.{ folder, file.path });
            const module = b.createModule(.{
                .root_source_file = b.path(path),
                .target = target,
                .optimize = .ReleaseSafe,
                .link_libc = true,
                .stack_check = false,
            });
            module.addCMacro("_FORTIFY_SOURCE", "0");
            module.addImport("panic", panic);
            for ([_][]const u8{ "lib", "third_party/cjson", "third_party/miniz", "third_party", std.fs.path.dirname(path).? }) |include| {
                module.addIncludePath(b.path(include));
            }
            const object = b.addObject(.{ .name = std.fs.path.stem(path), .root_module = module });
            check.dependOn(&object.step);
        }
    }
}
