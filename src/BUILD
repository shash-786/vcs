load("@rules_cc//cc:defs.bzl", "cc_binary")

# The `vcs` command line tool.
# NOTE: `bazel run` executes inside Bazel's runfiles dir, not your cwd. Build it, then run
# bazel-bin/src/vcs from inside the directory you want to use as a repository.
cc_binary (
    name = "vcs",
    srcs = [
        "main.cc",
        "setup.cc",
    ],
    deps = [
        "//commands:add",
        "//commands:init",
        "//commands:rm",
        "//common:common",
        "//config:config",
        "//core/repo:repo",
        "//fs:fsmanager",
        "@boost.program_options",
    ],
)
