load("@rules_cc//cc:defs.bzl", "cc_library", "cc_test")

cc_library (
    name = "cache",
    hdrs = [ "Cache.h", "CacheDir.h" ],
    srcs = [ "CacheDir.cc" ],
    deps = [
        "//core/repo:repo",
        "//fs:fsmanager",
        "//hash:hex",
        "//hash:sha1",
    ],
    visibility = ["//visibility:public"],
)

cc_test (
    name = "cache_test",
    srcs = ["CacheDirTest.cc"],
    deps = [
        ":cache",
        "@googletest//:gtest",
        "@googletest//:gtest_main",
    ],
)
