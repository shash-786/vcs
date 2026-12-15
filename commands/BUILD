load("@rules_cc//cc:defs.bzl", "cc_library", "cc_test")

cc_library (
    name = "command_interface",
    srcs = [ "Command.h" ],
    deps = [
        "//common:common" ,
        "//core/repo:repo"
    ], 
    visibility = ["//visibility:private"],
)

cc_library (
    name = "init",
    hdrs = [ "Init.h"], 
    srcs = [ "Init.cc"],
    deps = [
        ":command_interface" ,
        "//fs:fsmanager" ,
    ], 
    visibility = ["//visibility:public"],
)

cc_library (
    name = "worktree",
    hdrs = ["WorkTree.h"],
    visibility = ["//visibility:private"],
)

cc_library (
    name = "pathspec",
    hdrs = ["Pathspec.h"],
    srcs = ["Pathspec.cc"],
    visibility = ["//visibility:public"],
)

cc_library (
    name = "add",
    hdrs = ["Add.h"],
    srcs = ["Add.cc"],
    deps = [
        ":command_interface",
        ":pathspec",
        "//cache:cache",
        "//fs:fsmanager",
        "//hash:hex",
        "//object_storage:object_store",
        ":worktree"
    ],
    visibility = ["//visibility:public"],
)

cc_library (
    name = "rm",
    hdrs = ["Rm.h"],
    srcs = ["Rm.cc"],
    deps = [
        ":command_interface",
        ":pathspec",
        "//cache:cache",
        "//compression:zlib",
        "//fs:fsmanager",
        "//hash:hex",
        "//hash:sha1",
    ],
    visibility = ["//visibility:public"],
)

cc_library (
    name = "commit",
    hdrs = ["Commit.h"],
    srcs = ["Commit.cc"],
    deps = [
        ":command_interface",
        "//cache:cache",
        "//config:config",
        "//fs:fsmanager",
        "//object_storage:commit_info",
        "//object_storage:object_store",
        "//object_storage:tree_writer",
        "//refs:refs",
    ],
    visibility = ["//visibility:public"],
)

cc_test(
    name = "add_test",
    srcs = ["AddTest.cc"],
    deps = [
        ":add",
        "@googletest//:gtest",
        "@googletest//:gtest_main",
        "//cache:cache",
        "//core/repo:repo",
        "//fs:fsmanager",
        "//hash:hex",
        "//object_storage:object_store",
    ],
)

cc_test(
    name = "pathspec_test",
    srcs = ["PathspecTest.cc"],
    deps = [
        ":pathspec",
        "@googletest//:gtest",
        "@googletest//:gtest_main",
    ],
)

cc_test(
    name = "rm_test",
    srcs = ["RmTest.cc"],
    deps = [
        ":rm",
        "@googletest//:gtest",
        "@googletest//:gtest_main",
        "//cache:cache",
        "//compression:zlib",
        "//core/repo:repo",
        "//fs:fsmanager",
        "//hash:hex",
        "//hash:sha1",
    ],
)

cc_test(
    name = "commit_test",
    srcs = ["CommitTest.cc"],
    deps = [
        ":add",
        ":commit",
        "@googletest//:gtest",
        "@googletest//:gtest_main",
        "//cache:cache",
        "//config:config",
        "//core/repo:repo",
        "//fs:fsmanager",
        "//hash:hex",
        "//object_storage:commit_info",
        "//object_storage:object_store",
        "//refs:refs",
    ],
)
