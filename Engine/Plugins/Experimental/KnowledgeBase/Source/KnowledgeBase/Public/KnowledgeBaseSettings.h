// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Engine/DeveloperSettings.h"
#include "UObject/ObjectMacros.h"
#include "UObject/UObjectGlobals.h"

#include "KnowledgeBaseSettings.generated.h"

/** A markdown base declared by config rather than discovered from a marker file. */
USTRUCT()
struct FKnowledgeBaseRootSetting
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Config, Category = "Knowledge Base")
	FString Alias;

	UPROPERTY(EditAnywhere, Config, Category = "Knowledge Base")
	FString Description;

	/**
	 * Absolute, or relative to the project directory. Every .md below it is indexed, every query stats the whole
	 * tree for staleness, and the base is writable, so name a corpus rather than a drive or a depot root.
	 */
	UPROPERTY(EditAnywhere, Config, Category = "Knowledge Base")
	FString Directory;
};

/** Escape hatch for markdown bases outside the scanned roots, such as a shared depot path. */
UCLASS(Config = Editor, DefaultConfig, meta = (DisplayName = "Knowledge Base"))
class UKnowledgeBaseSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	virtual FName GetCategoryName() const override;

	/** Read once at editor start; a change takes effect after a restart. */
	UPROPERTY(EditAnywhere, Config, Category = "Knowledge Base", meta = (ConfigRestartRequired = true))
	TArray<FKnowledgeBaseRootSetting> AdditionalRoots;
};
