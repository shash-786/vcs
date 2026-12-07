load("@rules_cc//cc:defs.bzl", "cc_library", "cc_test")

cc_library (
    name = "config",
    hdrs = [ "Config.h" ],
    srcs = [ "Config.cc" ],
    visibility = ["//visibility:public"],
)

cc_test (
    name = "config_test",
    srcs = [ "ConfigTest.cc" ],
    deps = [
        ":config",
        "@googletest//:gtest",
        "@googletest//:gtest_main",
    ],
)
