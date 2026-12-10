// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "dna/version/VersionInfo.h"

#include "dna/version/Version.h"

#include <cstring>

namespace dna {

namespace {

constexpr int majorVersion = DNA_MAJOR_VERSION;
constexpr int minorVersion = DNA_MINOR_VERSION;
constexpr int patchVersion = DNA_PATCH_VERSION;
constexpr const char* versionString = DNA_VERSION_STRING;

}  // namespace

int VersionInfo::getMajorVersion() {
    return majorVersion;
}

int VersionInfo::getMinorVersion() {
    return minorVersion;
}

int VersionInfo::getPatchVersion() {
    return patchVersion;
}

StringView VersionInfo::getVersionString() {
    return {versionString, std::strlen(versionString)};
}

}  // namespace dna
