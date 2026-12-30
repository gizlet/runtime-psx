"""Pinned libretro/retroarch-assets RGUI bitmap fonts and notices."""

def _rgui_fonts_repo_impl(ctx):
    lock = json.decode(ctx.read(ctx.attr.lock))
    base_url = lock["base_url"]
    downloads = []
    files = []
    for item in lock["files"]:
        downloads.append(ctx.download(
            url = base_url + item["path"],
            output = item["filename"],
            sha256 = item["sha256"],
            block = False,
        ))
        files.append(item["filename"])
    if not files:
        fail("rgui_fonts.lock.json contains no files")
    for d in downloads:
        d.wait()
    ctx.file("BUILD.bazel", """\
package(default_visibility = ["//visibility:public"])

filegroup(
    name = "files",
    srcs = {files},
)
""".format(files = repr(sorted(files))))

_rgui_fonts_repo = repository_rule(
    implementation = _rgui_fonts_repo_impl,
    attrs = {
        "lock": attr.label(mandatory = True, allow_single_file = True),
    },
)

def _rgui_fonts_ext_impl(module_ctx):
    _rgui_fonts_repo(name = "rgui_fonts", lock = Label("//runtime:rgui_fonts.lock.json"))
    return module_ctx.extension_metadata(reproducible = True)

rgui_fonts = module_extension(implementation = _rgui_fonts_ext_impl)
