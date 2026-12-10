load("@rules_cc//cc:defs.bzl", "cc_library", "cc_test")

cc_library (
    name = "object_store",
    hdrs = [ "ObjectStore.h" ],
    srcs = [ "ObjectStore.cc" ],
    deps = [
        ":commit_info",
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

cc_library (
    name = "commit_info",
    hdrs = [ "CommitInfo.h" ],
    srcs = [ "CommitInfo.cc" ],
    deps = [ "//hash:hex" ],
    visibility = ["//visibility:public"],
)

cc_library (
    name = "tree_writer",
    hdrs = [ "TreeWriter.h" ],
    srcs = [ "TreeWriter.cc" ],
    deps = [
        ":object_store",
        "//cache:cache",
        "//common:common",
        "//hash:hex",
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

cc_test (
    name = "commit_info_test",
    srcs = [ "CommitInfoTest.cc" ],
    deps = [
        ":commit_info",
        ":object_store",
        "//core/repo:repo",
        "//fs:fsmanager",
        "@googletest//:gtest",
        "@googletest//:gtest_main",
    ],
)

cc_test (
    name = "tree_writer_test",
    srcs = [ "TreeWriterTest.cc" ],
    deps = [
        ":tree_writer",
        "//cache:cache",
        "//core/repo:repo",
        "//fs:fsmanager",
        "//hash:hex",
        "@googletest//:gtest",
        "@googletest//:gtest_main",
    ],
)
