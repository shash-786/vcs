load("@rules_cc//cc:defs.bzl", "cc_library", "cc_test")

cc_library (
    name = "refs",
    hdrs = [ "Refs.h" ],
    srcs = [ "Refs.cc" ],
    deps = [
        "//common:common",
        "//core/repo:repo",
        "//fs:fsmanager",
        "//hash:hex",
    ],
    visibility = ["//visibility:public"],
)

cc_test (
    name = "refs_test",
    srcs = [ "RefsTest.cc" ],
    deps = [
        ":refs",
        "//core/repo:repo",
        "//fs:fsmanager",
        "@googletest//:gtest",
        "@googletest//:gtest_main",
    ],
)
