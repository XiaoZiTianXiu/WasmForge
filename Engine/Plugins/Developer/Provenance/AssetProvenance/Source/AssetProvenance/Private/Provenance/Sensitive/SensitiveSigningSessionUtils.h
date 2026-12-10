// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Provenance/Sensitive/ESensitiveSigningError.h"
#include "Provenance/Sensitive/SensitiveSigningSession.h"
#include "Templates/UniquePtr.h"
#include "Templates/ValueOrError.h"

namespace UE::AssetProvenance { class IDataProvenance; }
namespace UE::AssetProvenance::Sensitivity { struct FUnrealAssetStorageArgs; }

namespace UE::AssetProvenance::SensitiveSigningSessionUtils
{
/**
 * Begins the FSensitiveSigningSession the project settings ask for: storing with the configured storage service, or
 * without one, dropping or refusing as UnstorableSensitiveData says. On NotStorable, logs how to fix the settings.
 * @param InStorageArgs Passed to the service when new storage is created.
 */
TValueOrError<TUniquePtr<FSensitiveSigningSession>, ESensitiveSigningError> BeginWithProjectSettings(
	const IDataProvenance& InProvenance, const Sensitivity::FUnrealAssetStorageArgs& InStorageArgs
	);
}
