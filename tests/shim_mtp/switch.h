// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 DeLFuS77
//
// The libnx names the folders of MTP use (mtp_more.cpp), over a console made up in the test: which
// saves it has and which game runs. What the test does not look at fails, as it may on a console.
#pragma once

#include "../shim/switch.h"

#include <cstring>
#include <vector>

enum FsSaveDataType { FsSaveDataType_System = 0, FsSaveDataType_Account = 1, FsSaveDataType_Bcat = 2, FsSaveDataType_Device = 3 };
enum FsSaveDataSpaceId { FsSaveDataSpaceId_User = 1 };
struct AccountUid {
    u64 uid[2];
};
struct FsSaveDataInfo {
    u64 application_id;
    AccountUid uid;
    u8 save_data_type;
};
struct FsSaveDataInfoReader {
    size_t at;
};

// the console of the test
struct FakeConsole {
    std::vector<FsSaveDataInfo> saves;
    u64 running = 0; // the game open behind the Album, 0 for none
};
extern FakeConsole g_console;

inline Result fsOpenSaveDataInfoReader(FsSaveDataInfoReader* r, FsSaveDataSpaceId) {
    r->at = 0;
    return 0;
}
inline Result fsSaveDataInfoReaderRead(FsSaveDataInfoReader* r, FsSaveDataInfo* out, size_t max, s64* n) {
    *n = 0;
    while (r->at < g_console.saves.size() && size_t(*n) < max) out[(*n)++] = g_console.saves[r->at++];
    return 0;
}
inline void fsSaveDataInfoReaderClose(FsSaveDataInfoReader*) {}

inline Result pmdmntInitialize() { return 0; }
inline Result pmdmntGetApplicationProcessId(u64* pid) {
    *pid = 1;
    return g_console.running ? 0 : 1;
}
inline void pmdmntExit() {}
inline Result pminfoInitialize() { return 0; }
inline Result pminfoGetProgramId(u64* id, u64) {
    *id = g_console.running;
    return 0;
}
inline void pminfoExit() {}

enum NcmStorageId { NcmStorageId_BuiltInUser = 4, NcmStorageId_SdCard = 5 };
struct NcmContentStorage {};
inline Result ncmOpenContentStorage(NcmContentStorage*, NcmStorageId) { return 1; }
inline Result ncmContentStorageGetTotalSpaceSize(NcmContentStorage*, s64*) { return 1; }
inline void ncmContentStorageClose(NcmContentStorage*) {}

struct FsFileSystem {};
enum FsImageDirectoryId { FsImageDirectoryId_Nand = 0, FsImageDirectoryId_Sd = 1 };
inline Result fsOpenImageDirectoryFileSystem(FsFileSystem*, FsImageDirectoryId) { return 1; }
inline int fsdevMountDevice(const char*, FsFileSystem) { return -1; }
inline int fsdevUnmountDevice(const char*) { return -1; }
inline void fsFsClose(FsFileSystem*) {}
