// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "UObject/WeakObjectPtr.h"

class UExporter;
class UObject;

namespace UE::AssetProvenanceEditorWorkflows
{
/** A file an export just wrote, and the asset it was exported from. */
struct FExportedAsset
{
	TWeakObjectPtr<UObject> Object;

	TWeakObjectPtr<UExporter> Exporter;

	FString Filename;

	/** Set by scripted exports, which must not show dialogs. */
	bool bAutomated = false;
};
}
