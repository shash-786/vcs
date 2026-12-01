load("@rules_cc//cc:defs.bzl", "cc_library", "cc_test")

cc_library (
    name = "object_store",
    hdrs = [ "ObjectStore.h" ],
    srcs = [ "ObjectStore.cc" ],
    deps = [
        "//common:common",
        "//compression:zlib",
        "//core/object:git_object",
        "//core/repo:repo",
        "//fs:fsmanager",
        "//hash:hex",
        "//hash:sha1",
    ],
    visibility = ["//visibility:public"],
)

cc_test (
    name = "object_store_test",
    srcs = [ "ObjectStoreTest.cc" ],
    deps = [
        ":object_store",
        "//compression:zlib",
        "//core/repo:repo",
        "//fs:fsmanager",
        "@googletest//:gtest",
        "@googletest//:gtest_main",
    ],
)
