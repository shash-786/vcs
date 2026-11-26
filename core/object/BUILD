load("@rules_cc//cc:defs.bzl", "cc_library")

package(default_visibility = ["//visibility:public"])

cc_library(
    name = "git_object",
    hdrs = [
        "GitObject.h",
    ],
    deps = [
        "//common:common",
        "//hash:sha1",
    ],
)

cc_library(
    name = "blob",
    srcs = [
        "Blob.cc",
    ],
    hdrs = [
        "Blob.h",
    ],
    deps = [
        ":git_object",
    ],
)

cc_library(
    name = "tree",
    srcs = [
        "Tree.cc",
    ],
    hdrs = [
        "Tree.h",
    ],
    deps = [
        ":git_object",
    ],
)

cc_library(
    name = "commit",
    srcs = [
        "Commit.cc",
    ],
    hdrs = [
        "Commit.h",
    ],
    deps = [
        ":git_object",
    ],
)