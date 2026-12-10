// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GaussianSplatCustomVersion.h"

#include "Serialization/CustomVersion.h"

const FGuid FGaussianSplatCustomVersion::GUID(0xEE6F23F5, 0x36CA48A6, 0x976D06B3, 0x73D3BBFD);

FCustomVersionRegistration GRegisterGaussianSplatCustomVersion(
	FGaussianSplatCustomVersion::GUID,
	FGaussianSplatCustomVersion::LatestVersion,
	TEXT("GaussianSplatVer"));
