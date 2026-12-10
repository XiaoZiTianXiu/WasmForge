// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "Engine/SkeletalMesh.h"
#include "AnimGenOfflineBatchImporter.generated.h"

#define UE_API ANIMGENOFFLINE_API

class UAnimSequence;
class UAnimGenOfflinePoseGenerator;
class UAnimGenOfflineGeneratorTrack;
class UAnimGenOfflineGeneratorSection;
class UMovieSceneFolder;
class ISequencer;

UCLASS(MinimalAPI, Abstract, EditInlineNew, DefaultToInstanced)
class UAnimGenOfflineBatchImporter : public UObject
{
	GENERATED_BODY()

public:
	//~ Begin UObject overrides.
	virtual void PostInitProperties() override;
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	//~ End UObject overrides.

	virtual void Import(ISequencer& Sequencer);
	virtual void InitProperties();
	virtual bool IsReadyToImport() const;

	// Import process.
	virtual int32 GetNumCharactersToImport() const;
	virtual bool CreateCharacter(ISequencer& Sequencer, int32 CharacterIndex, FGuid& OutGeneratorActorGuid, AActor*& OutRootActor,
	                             UMovieSceneFolder*& OutFolder);

	UE_API void SetPoseGenerator(UAnimGenOfflinePoseGenerator* InGenerator);
	UE_API void SetSkeletalMesh(USkeletalMesh* InSkeletalMesh);
	UE_API void SetAutoArrange(bool bInAutoArrange);
	UE_API void SetPadding(double InPadding);
	UE_API void SetExportFolderPath(const FString& InExportFolderPath);
	UE_API void SetExportStartAtOrigin(bool bInStartAtOrigin);
	UE_API void SetIncludeInBatchExport(bool bInIncludeInBatchExport);

	UE_API bool GetAutoArrange() const;
	UE_API double GetPadding() const;
	UE_API FColor GetSplineColor() const;
	UE_API USkeletalMesh* GetSkeletalMesh() const;
	UE_API UAnimGenOfflinePoseGenerator* GetPoseGenerator() const;
	UE_API const FDirectoryPath& GetExportFolderPath() const;
	UE_API bool GetExportStartAtOrigin() const;
	UE_API bool GetIncludeInBatchExport() const;

protected:
	// Set the skeletal mesh to the one the pose generator defines, falling back to the
	// UEFN Mannequin. Assigns null and logs an error when neither resolves.
	UE_API void UpdateSkeletalMeshFromPoseGenerator();

	// Duplicate generator that's passed as parameter and enable it on the generator section.
	UE_API static UAnimGenOfflinePoseGenerator* ConfigureSectionForPoseGenerator(
		const UAnimGenOfflinePoseGenerator& InGenerator,
		UAnimGenOfflineGeneratorSection& GeneratorSection);

	// Sets the default animation export asset name and path based on the ExportAssetName.
	UE_API void ConfigureExportSettings(UAnimGenOfflineGeneratorSection& GeneratorSection, const FString& ExportAssetName) const;

protected:
	// The skeletal mesh to use for the characters that will be created.
	UPROPERTY(EditAnywhere, Category="Import Settings")
	TSoftObjectPtr<USkeletalMesh> SkeletalMesh;

	// Automatically arrange the characters in the scene, to prevent overlapping trajectories?
	UPROPERTY(EditAnywhere, Category="Import Settings")
	bool bAutoArrange = true;

	// The spacing between the actors when auto arrange is on.
	UPROPERTY(EditAnywhere, Category="Import Settings", meta=(ClampMin="0.0", ClampMax="1000.0", EditCondition="bAutoArrange"))
	double Padding = 150.0;

	// The color of the spline that represents the trajectory.
	UPROPERTY(EditAnywhere, Category="Import Settings")
	FColor SplineColor = FColor::White;

	// The pose generator to use. This represents the algorithm used to generate the bone transforms for each frame.
	UPROPERTY(EditAnywhere, Instanced, NoClear, Category="Import Settings", meta=(NoResetToDefault))
	TObjectPtr<UAnimGenOfflinePoseGenerator> PoseGenerator;

	// Default output folder for exported animation sequences. The importer never auto-exports.
	// This just sets default target asset paths for each imported animation.
	UPROPERTY(EditAnywhere, Category="Export Settings", meta=(ContentDir, RelativeToGameContentDir))
	FDirectoryPath ExportFolder;

	// Do we want the exported animation sequence to start at the origin?
	// If set to false, we will start it from wherever the trajectory starts.
	UPROPERTY(EditAnywhere, Category="Export Settings")
	bool bStartAtOrigin = true;

	// Should the exporting of animation be enabled? This doesn't trigger an export by itself.
	// The batch importer never exports automatically.
	UPROPERTY(EditAnywhere, Category="Export Settings")
	bool bIncludeInBatchExport = true;
};

#undef UE_API
