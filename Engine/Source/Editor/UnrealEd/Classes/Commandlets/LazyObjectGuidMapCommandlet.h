// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Commandlets/Commandlet.h"
#include "LazyObjectGuidMapCommandlet.generated.h"

/**
 * Scans all asset packages on disk and extracts per-export object GUIDs without fully loading assets.
 * Produces a GUID -> ObjectPath mapping file (OutputPath.json and OutputPath.ini) that can be used by serialization migration code
 * to convert TLazyObjectPtr GUIDs to FSoftObjectPath for deprecation.
 *
 * Usage:
 *   -run=LazyObjectGuidMap [-OutputFile=<path>] [-ContentPaths=/Game,/Engine]
 *
 * The commandlet uses FPackageReader for lightweight header-only scanning and reads the GUID data
 * directly from the binary at ScriptSerializationEndOffset for each export.
 */
UCLASS()
class ULazyObjectGuidMapCommandlet : public UCommandlet
{
	GENERATED_UCLASS_BODY()

public:
	//~ Begin UCommandlet Interface
	virtual int32 Main(const FString& Params) override;
	//~ End UCommandlet Interface
};
