// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MetaHumanCollectionEditorPipeline.h"

#include "MetaHumanCharacterTestEditorPipeline.generated.h"

#if WITH_TESTS

class UMetaHumanCharacterTestPipeline;
class UMetaHumanCharacterTestGeneratedAsset;

/**
 * A minimal pipeline used for automated tests, similar to a mock.
 */
UCLASS(meta = (PythonType))
class UMetaHumanCharacterTestEditorPipeline : public UMetaHumanCollectionEditorPipeline
{
	GENERATED_BODY()

public:
	void SetSpecification(UMetaHumanCharacterEditorPipelineSpecification* InSpecification);
	void SetPersistentSpecification(UMetaHumanCharacterEditorPipelineSpecification* InSpecification);
	static void SetShouldFailBuild(bool bInShouldFailBuild);
	static void SetShouldDelayUnpack(bool bInShouldDelayUnpack);
	static void CompleteDelayedUnpack(EMetaHumanBuildStatus Status);

	UFUNCTION(meta = (PythonCallable))
	static UMetaHumanCharacterTestGeneratedAsset* GetGeneratedTestAsset(const UMetaHumanCollection* Collection);

	/** Returns the build input value recorded in the Collection's built output, or 0 if it has none. */
	UFUNCTION(meta = (PythonCallable))
	static int32 GetBuiltInputValue(const UMetaHumanCollection* Collection);

	/** Returns the ID of the Collection's current build, or an invalid ID if it has no built output. */
	static FGuid GetBuildId(const UMetaHumanCollection* Collection);

	UPROPERTY(EditAnywhere, Category = "Test")
	int32 EditingSafetyValue = 0;

	UPROPERTY(EditAnywhere, Category = "Test")
	bool bEditDuringValidation = false;

	UPROPERTY(EditAnywhere, Category = "Test")
	bool bGenerateTestAsset = false;

	UPROPERTY(EditAnywhere, Category = "Test")
	bool bGenerateTestParameters = false;

	// Begin UMetaHumanCharacterEditorPipeline interface
	virtual void BuildCollection(const FBuildCollectionParams& Params, const FOnBuildComplete& OnComplete) const override;

	virtual bool CanBuild() const override;

	virtual bool ValidateCollection(TNotNull<UMetaHumanCollection*> Collection) override;

	virtual void UnpackCollectionAssets(
		TNotNull<const UMetaHumanCollection*> Collection,
		FMetaHumanCollectionBuiltData& CollectionBuiltData,
		const FOnUnpackComplete& OnComplete) const override;

	virtual bool TryUnpackInstanceAssets(
		TNotNull<UMetaHumanInstance*> Instance,
		FInstancedStruct& AssemblyOutput,
		TArray<FMetaHumanGeneratedAssetMetadata>& AssemblyAssetMetadata,
		const FString& TargetFolder) const override;

	virtual TNotNull<const UMetaHumanCharacterEditorPipelineSpecification*> GetSpecification() const override;

	virtual TSubclassOf<AActor> GetEditorActorClass() const override;
	// End UMetaHumanCharacterEditorPipeline interface

private:
	UPROPERTY()
	TObjectPtr<UMetaHumanCharacterEditorPipelineSpecification> PersistentSpecification;

	UPROPERTY(Transient)
	TObjectPtr<UMetaHumanCharacterEditorPipelineSpecification> Specification;

};

#endif // WITH_TESTS
