// Pour l'éditeur (ZLS lit ce fichier pour trouver les modules c et panic) et pour voir les erreurs vite :
//   zig build check
// Les apps se compilent avec make : garder ici les mêmes dossiers et options que dans le Makefile.
const std = @import("std");

pub fn build(b: *std.Build) !void {
    const check = b.step("check", "Vérifie tous les fichiers Zig, sans rien compiler");
    b.default_step = check;

    const target = b.standardTargetOptions(.{});
    const panic = b.createModule(.{ .root_source_file = b.path("zig/panic.zig") });

    // Le module c : zig/c.h traduit en Zig.
    const translate = b.addTranslateC(.{
        .root_source_file = b.path("zig/c.h"),
        .target = target,
        .optimize = .safe,
    });
    translate.defineCMacro("_FORTIFY_SOURCE", "0");
    for ([_][]const u8{ "lib", "third_party/cjson", "third_party/miniz", "third_party" }) |include| {
        translate.addIncludePath(b.path(include));
    }
    const c = translate.createModule();

    // Relire les dossiers à chaque fois : sinon Zig ne voit pas un fichier ajouté.
    b.graph.poisonCache();
    const io = b.graph.io;
    for ([_][]const u8{ "lib", "apps" }) |folder| {
        var dir = try b.root.root_dir.handle.openDir(io, folder, .{ .iterate = true });
        defer dir.close(io);
        var files = try dir.walk(b.graph.arena);
        while (try files.next(io)) |file| {
            const path = b.pathJoin(&.{ folder, file.path });
            if (file.kind != .file or !std.mem.endsWith(u8, file.path, ".zig")) continue;
            const module = b.createModule(.{
                .root_source_file = b.path(path),
                .target = target,
                .optimize = .safe,
                .link_libc = true,
                .stack_check = false,
            });
            module.addImport("panic", panic);
            module.addImport("c", c);
            const object = b.addObject(.{ .name = std.fs.path.stem(path), .root_module = module });
            check.dependOn(&object.step);
        }
    }
}
