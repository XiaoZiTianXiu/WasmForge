// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MetaHumanCollectionPipeline.h"
#include "MetaHumanCharacterActorInterface.h"
#include "MetaHumanItemPipeline.h"
#include "Engine/DataAsset.h"
#include "GameFramework/Actor.h"

#include "MetaHumanCharacterTestPipeline.generated.h"

#if WITH_TESTS

class UMetaHumanCharacterPipelineSpecification;
class UMetaHumanCollectionEditorPipeline;

USTRUCT(meta = (PythonType))
struct FMetaHumanStructTransportTestParameters
{
	GENERATED_BODY()

	UPROPERTY(meta = (PythonReadWrite))
	int32 Count = 0;

	UPROPERTY(meta = (PythonReadWrite))
	float Scale = 0.0f;

	UPROPERTY(meta = (PythonReadWrite))
	bool bEnabled = false;

	UPROPERTY(meta = (PythonReadWrite))
	FString Label;
};

USTRUCT(meta = (PythonType))
struct FMetaHumanStructTransportTestUnsupported
{
	GENERATED_BODY()

	UPROPERTY(meta = (PythonReadWrite))
	TArray<int32> Values;
};

USTRUCT(meta = (PythonType))
struct FMetaHumanStructTransportTestMismatch
{
	GENERATED_BODY()

	UPROPERTY(meta = (PythonReadWrite))
	FString Count;
};

USTRUCT(meta = (PythonType))
struct FMetaHumanStructTransportTestBuildInput
{
	GENERATED_BODY()

	UPROPERTY(meta = (PythonReadWrite))
	int32 BuildValue = 0;
};

UCLASS(meta = (PythonType))
class UMetaHumanCharacterTestGeneratedAsset : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "Test")
	int32 Value = 123;
};

USTRUCT(meta = (PythonType))
struct FMetaHumanCharacterTestBuildOutput
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Test")
	TObjectPtr<UMetaHumanCharacterTestGeneratedAsset> GeneratedAsset;

	/** The build input this output was built from, so tests can assert what the build consumed. */
	UPROPERTY()
	int32 BuildInputValue = 0;

	/** Unique per build, so tests can detect a rebuild from the built output alone. */
	UPROPERTY()
	FGuid BuildId;
};

USTRUCT()
struct FMetaHumanCharacterTestItemAssemblyOutput
{
	GENERATED_BODY()

	UPROPERTY()
	FInstancedPropertyBag Parameters;
};

USTRUCT()
struct FMetaHumanCharacterTestAssemblyOutput
{
	GENERATED_BODY()

	UPROPERTY()
	FMetaHumanCharacterTestItemAssemblyOutput DirectItem;

	UPROPERTY()
	TArray<FMetaHumanCharacterTestItemAssemblyOutput> Items;

	UPROPERTY()
	FInstancedPropertyBag CollectionParameters;

	UPROPERTY()
	TArray<FMetaHumanPipelineSlotSelection> SlotSelections;

	/** Unique per assembly, so tests can detect a reassembly from the Instance's output alone. */
	UPROPERTY()
	FGuid AssemblyId;
};

/** A content-independent preview actor that retains the Instance supplied by the toolkit. */
UCLASS()
class AMetaHumanCharacterTestActor : public AActor, public IMetaHumanCharacterActorInterface
{
	GENERATED_BODY()

public:
	virtual void SetMetaHumanInstance_Implementation(UMetaHumanInstance* InMetaHumanInstance) override;
	virtual UMetaHumanInstance* GetMetaHumanInstance_Implementation() const override;

	UMetaHumanInstance* GetRetainedMetaHumanInstance() const
	{
		return MetaHumanInstance;
	}

private:
	UPROPERTY(Transient)
	TObjectPtr<UMetaHumanInstance> MetaHumanInstance;
};

/** An asset-independent item pipeline that accumulates sparse post-assembly parameter edits. */
UCLASS(meta = (PythonType))
class UMetaHumanCharacterTestItemPipeline : public UMetaHumanItemPipeline
{
	GENERATED_BODY()

public:
	UMetaHumanCharacterTestItemPipeline();

#if WITH_EDITOR
	virtual void SetDefaultEditorPipeline() override;
	virtual const UMetaHumanItemEditorPipeline* GetEditorPipeline() const override;
#endif

	virtual TNotNull<const UMetaHumanCharacterPipelineSpecification*> GetSpecification() const override;
	virtual void AssembleItem(const FAssembleItemParams& Params, const FOnAssemblyComplete& OnComplete) const override;
	virtual void SetPostAssemblyParameters(const FSetPostAssemblyParametersParams& Params, FInstancedStruct& InOutItemAssemblyOutput) const override;

private:
	UPROPERTY()
	TObjectPtr<UMetaHumanCharacterPipelineSpecification> Specification;
};

/**
 * Runtime counterpart of UMetaHumanCharacterTestPipeline
 */
UCLASS(meta = (PythonType))
class UMetaHumanCharacterTestPipeline : public UMetaHumanCollectionPipeline
{
	GENERATED_BODY()

public:
	void SetSpecification(UMetaHumanCharacterPipelineSpecification* InSpecification);
	void SetPersistentSpecification(UMetaHumanCharacterPipelineSpecification* InSpecification);

	// Begin UMetaHumanCollectionPipeline interface
#if WITH_EDITOR
	virtual void SetDefaultEditorPipeline() override;
	virtual const UMetaHumanCollectionEditorPipeline* GetEditorPipeline() const override;
	virtual UMetaHumanCollectionEditorPipeline* GetMutableEditorPipeline() override;
#endif

	virtual TNotNull<const UMetaHumanCharacterPipelineSpecification*> GetSpecification() const override;

	virtual void AssembleCollection(const FAssembleCollectionParams& Params, const FOnAssemblyComplete& OnComplete) const override;

	virtual TSubclassOf<AActor> GetActorClass() const override;
	// End UMetaHumanCollectionPipeline interface

	/** Returns the ID of the Instance's current test assembly output, or an invalid ID if it has none. */
	static FGuid GetAssemblyId(const UMetaHumanInstance* Instance);

#if WITH_EDITORONLY_DATA
	UPROPERTY(EditAnywhere, NoClear, Instanced, Category = "Character", meta = (FullyExpand, AllowedClasses = "/Script/MetaHumanCharacterPaletteEditor.MetaHumanCharacterTestEditorPipeline"))
	TObjectPtr<UMetaHumanCollectionEditorPipeline> EditorPipeline;
#endif

	/** Opt in to valid, content-independent assembly; existing mock failures remain the default. */
	UPROPERTY(EditAnywhere, Category = "Test")
	bool bGenerateTestAssembly = false;

	UPROPERTY(EditAnywhere, Category = "Test")
	TArray<int32> EditingSafetyValues;

	UPROPERTY()
	TObjectPtr<UMetaHumanCharacterPipelineSpecification> TransientScratchSpecification;

	UPROPERTY()
	TSoftObjectPtr<UObject> SoftAuthoringObject;


protected:
	virtual FStructView GetItemAssemblyOutputReference(
		TNotNull<const UMetaHumanCollection*> Collection,
		const FMetaHumanPostAssemblyParameterOutputCollectionView& AllPostAssemblyParameters,
		const FMetaHumanPaletteItemPath& TargetItemPath,
		const FInstancedPropertyBag& ModifiedPostAssemblyParameters,
		FInstancedStruct& InCollectionAssemblyOutput) const override;

	virtual FInstancedStruct GetItemAssemblyOutputValue(
		TNotNull<const UMetaHumanCollection*> Collection,
		const FMetaHumanPostAssemblyParameterOutputCollectionView& AllPostAssemblyParameters,
		const FMetaHumanPaletteItemPath& TargetItemPath,
		const FInstancedPropertyBag& ModifiedPostAssemblyParameters,
		const FInstancedStruct& InCollectionAssemblyOutput) const override;

	virtual void SetItemAssemblyOutputValue(
		TNotNull<const UMetaHumanCollection*> Collection,
		const FMetaHumanPostAssemblyParameterOutputCollectionView& AllPostAssemblyParameters,
		const FMetaHumanPaletteItemPath& TargetItemPath,
		const FInstancedPropertyBag& ModifiedPostAssemblyParameters,
		FInstancedStruct&& ItemAssemblyOutput,
		FInstancedStruct& InOutCollectionAssemblyOutput) const override;

private:
	UPROPERTY()
	TObjectPtr<UMetaHumanCharacterPipelineSpecification> PersistentSpecification;

	UPROPERTY(Transient)
	TObjectPtr<UMetaHumanCharacterPipelineSpecification> Specification;
};

#endif // WITH_TESTS
