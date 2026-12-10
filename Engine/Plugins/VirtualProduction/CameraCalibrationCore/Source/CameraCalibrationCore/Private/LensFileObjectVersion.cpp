// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LensFileObjectVersion.h"

#include "UObject/DevObjectVersion.h"

const FGuid FLensFileObjectVersion::GUID(0x8652A554, 0x966A466C, 0x9FD71C6D, 0xD61B1ADB);
static FDevVersionRegistration GRegisterLensFileObjectVersion(FLensFileObjectVersion::GUID, FLensFileObjectVersion::LatestVersion, TEXT("LensFileVersion"));