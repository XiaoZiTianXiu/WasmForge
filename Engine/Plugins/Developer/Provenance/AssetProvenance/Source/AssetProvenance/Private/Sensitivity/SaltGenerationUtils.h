// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Optional.h"
#include "PlatformCryptoContextIncludes.h"
#include "Sensitivity/Data/Salt.h"
#include "Templates/UniquePtr.h"

/** Generates salts from a crypto context that the caller can reuse for every salt of one signature. */
namespace UE::AssetProvenance::Sensitivity::SaltGenerationUtils
{
/** @return A context to generate salts with, or null with the reason logged. */
TUniquePtr<FEncryptionContext> CreateContext();

/** @return A salt of secure random bytes from InContext, or unset with the reason logged. */
TOptional<FSalt> Generate(FEncryptionContext& InContext);
}
