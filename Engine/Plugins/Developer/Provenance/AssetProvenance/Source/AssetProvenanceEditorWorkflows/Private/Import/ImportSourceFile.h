// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Misc/Optional.h"

class UFactory;
class UObject;

namespace UE::AssetProvenanceEditorWorkflows
{
/**
 * @return The file InAsset was just imported from, or unset if it cannot be found.
 *
 * @param InFactory The legacy factory that imported InAsset, which names the file directly. Null for Interchange imports,
 * in which case the file is read from InAsset's import data.
 * @param InAsset The asset the import created or updated.
 */
TOptional<FString> ResolveImportSourceFile(const UFactory* InFactory, UObject& InAsset);
}
