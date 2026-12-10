// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "FacialAnimationBulkImporterSettings.generated.h"

UCLASS(Config=EditorPerProjectUserSettings, Experimental, MinimalAPI)
class UFacialAnimationBulkImporterSettings : public UObject
{
public:
	GENERATED_BODY()

	/** UObject interface */
	virtual void PostEditChangeProperty(struct FPropertyChangedEvent& PropertyChangedEvent) override;

	/** The path to import files from */
	UPROPERTY(Config, EditAnywhere, Category = "Directories")
	FDirectoryPath SourceImportPath;

	/** The path to import files to */
	UPROPERTY(Config, EditAnywhere, Category = "Directories", meta=(ContentDir))
	FDirectoryPath TargetImportPath;

	/** Node in the FBX scene that contains the curves we are interested in */
	UPROPERTY(Config, EditAnywhere, Category = "Settings")
	FString CurveNodeName;
};
