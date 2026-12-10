// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Compilation/IMovieSceneTrackTemplateProducer.h"
#include "Decorations/IMovieSceneLifetimeDecoration.h"
#include "Evaluation/MovieSceneEvalTemplate.h"
#include "GameFramework/Actor.h"
#include "MovieScene.h"
#include "MovieSceneSection.h"
#include "MovieSceneSequence.h"
#include "MovieSceneTrack.h"
#include "Sections/MovieSceneHookSection.h"
#include "Sections/MovieSceneSubSection.h"
#include "StructUtils/InstancedStruct.h"
#include "Tracks/MovieSceneSubTrack.h"
#include "UObject/Interface.h"

#include "MovieSceneTestObjects.generated.h"

USTRUCT()
struct FTestMovieSceneEvalTemplate : public FMovieSceneEvalTemplate
{
	GENERATED_BODY()

	virtual UScriptStruct& GetScriptStructImpl() const { return *StaticStruct(); }
};

UCLASS(MinimalAPI)
class UTestMovieSceneTrack : public UMovieSceneTrack, public IMovieSceneTrackTemplateProducer
{
public:

	GENERATED_BODY()

	virtual const TArray<UMovieSceneSection*>& GetAllSections() const override { return SectionArray; }
	virtual FMovieSceneEvalTemplatePtr CreateTemplateForSection(const UMovieSceneSection& InSection) const override;

	virtual bool IsEmpty() const override;
	virtual bool SupportsType(TSubclassOf<UMovieSceneSection> SectionClass) const override;
	virtual void AddSection(UMovieSceneSection& Section) override;
	virtual class UMovieSceneSection* CreateNewSection() override;
	virtual bool HasSection(const UMovieSceneSection& Section) const override;
	virtual void RemoveSection(UMovieSceneSection& Section) override;
	virtual void RemoveSectionAt(int32 SectionIndex) override;

#if WITH_EDITORONLY_DATA
	virtual FText GetDisplayName() const override { return FText::FromString(TEXT("Unnamed Track")); }
#endif

	UPROPERTY()
	bool bHighPassFilter;

	UPROPERTY()
	TArray<TObjectPtr<UMovieSceneSection>> SectionArray;
};

UCLASS(MinimalAPI)
class UTestMovieSceneSection : public UMovieSceneSection
{
public:
	GENERATED_BODY()
};

/** Counts the lifetime callbacks a decoration receives so tests can assert they fire exactly once. */
UCLASS(MinimalAPI)
class UTestMovieSceneLifetimeDecoration
	: public UObject
	, public IMovieSceneLifetimeDecoration
{
public:

	GENERATED_BODY()

	void ResetCounters()
	{
		NumReconstruct = 0;
		NumDestroy = 0;
	}

	int32 NumReconstruct = 0;
	int32 NumDestroy = 0;

private:

	virtual void OnReconstruct(UMovieScene* MovieScene) override { ++NumReconstruct; }
	virtual void OnDestroy(UMovieScene* MovieScene) override { ++NumDestroy; }
};

/**
 * Track that stores its sections in the conventional way and counts the track-side section
 * lifecycle callbacks. RemoveAllAnimationData uses the NotifyAllSectionsRemoved pattern.
 */
UCLASS(MinimalAPI)
class UTestSectionLifecycleTrack : public UMovieSceneTrack
{
public:

	GENERATED_BODY()

	virtual const TArray<UMovieSceneSection*>& GetAllSections() const override { return SectionArray; }
	virtual bool IsEmpty() const override { return SectionArray.Num() == 0; }
	virtual bool SupportsType(TSubclassOf<UMovieSceneSection> SectionClass) const override { return true; }
	virtual bool HasSection(const UMovieSceneSection& Section) const override { return SectionArray.Contains(&Section); }
	virtual UMovieSceneSection* CreateNewSection() override { return NewObject<UTestMovieSceneSection>(this, NAME_None, RF_Transactional); }

	virtual void AddSection(UMovieSceneSection& Section) override { SectionArray.Add(&Section); }
	virtual void RemoveSection(UMovieSceneSection& Section) override { SectionArray.Remove(&Section); }
	virtual void RemoveSectionAt(int32 SectionIndex) override { SectionArray.RemoveAt(SectionIndex); }

	virtual void RemoveAllAnimationData() override
	{
		NotifyAllSectionsRemoved();
		SectionArray.Empty();
	}

#if WITH_EDITORONLY_DATA
	virtual FText GetDisplayName() const override { return FText::FromString(TEXT("Section Lifecycle Track")); }
#endif

	void ResetCounters()
	{
		NumSectionAdded = 0;
		NumSectionRemoved = 0;
	}

	int32 NumSectionAdded = 0;
	int32 NumSectionRemoved = 0;

	UPROPERTY()
	TArray<TObjectPtr<UMovieSceneSection>> SectionArray;

protected:

	virtual void OnSectionAddedImpl(UMovieSceneSection* Section) override { ++NumSectionAdded; }
	virtual void OnSectionRemovedImpl(UMovieSceneSection* Section) override { ++NumSectionRemoved; }
};

/**
 * Cascades on removal: taking one section off the track also removes any section registered as
 * dependent on it, through the public wrapper. Mirrors UMovieSceneAnimationMixerTrack, whose
 * OnSectionRemovedImpl removes the transition sections related to the section being removed.
 * Exists so tests can prove a bulk clear does not notify a cascade-removed section twice.
 */
UCLASS(MinimalAPI)
class UTestCascadingLifecycleTrack : public UTestSectionLifecycleTrack
{
public:

	GENERATED_BODY()

	/** Removing Key also removes Value. */
	TMap<UMovieSceneSection*, UMovieSceneSection*> Dependents;

private:

	virtual void OnSectionRemovedImpl(UMovieSceneSection* Section) override
	{
		Super::OnSectionRemovedImpl(Section);

		if (UMovieSceneSection** Dependent = Dependents.Find(Section))
		{
			if (*Dependent && HasSection(**Dependent))
			{
				UMovieSceneTrack::RemoveSection(**Dependent);
			}
		}
	}
};

/**
 * Clears itself by removing each section through the public wrapper instead of calling
 * NotifyAllSectionsRemoved. Mirrors UMetaHumanMovieSceneMediaTrack, and exists so tests can
 * prove that pattern still fires each callback exactly once rather than twice.
 */
UCLASS(MinimalAPI)
class UTestWrapperClearLifecycleTrack : public UTestSectionLifecycleTrack
{
public:

	GENERATED_BODY()

	virtual void RemoveAllAnimationData() override
	{
		const TArray<UMovieSceneSection*> SectionsToRemove(GetAllSections());
		for (UMovieSceneSection* Section : SectionsToRemove)
		{
			UMovieSceneTrack::RemoveSection(*Section);
		}
	}
};

UCLASS(MinimalAPI)
class UTestMovieSceneSequence : public UMovieSceneSequence
{
public:
	GENERATED_BODY()

	UTestMovieSceneSequence(const FObjectInitializer& ObjInit)
		: Super(ObjInit)
	{
		if (!HasAnyFlags(RF_ClassDefaultObject))
		{
			MovieScene = ObjInit.CreateDefaultSubobject<UMovieScene>(this, "MovieScene");
		}
	}

	//~ UMovieSceneSequence interface
	virtual void BindPossessableObject(const FGuid& ObjectId, UObject& PossessedObject, UObject* Context) override {}
	virtual bool CanPossessObject(UObject& Object, UObject* InPlaybackContext) const override { return false; }
	UE_DEPRECATED_OVERRIDE(5.4, "Please call the FResolveParams overload")
	virtual void LocateBoundObjects(const FGuid& ObjectId, UObject* Context, TArray<UObject*, TInlineAllocator<1>>& OutObjects) const override {}
	virtual UObject* GetParentObject(UObject* Object) const override { return nullptr; }
	virtual void UnbindPossessableObjects(const FGuid& ObjectId) override {}
	virtual void UnbindObjects(const FGuid& ObjectId, const TArray<UObject*>& InObjects, UObject* Context) override {}
	virtual void UnbindInvalidObjects(const FGuid& ObjectId, UObject* Context) override {}
	virtual UMovieScene* GetMovieScene() const override { return MovieScene; }

	UPROPERTY()
	TObjectPtr<UMovieScene> MovieScene;
};

UCLASS(MinimalAPI)
class UTestMovieSceneSubTrack : public UMovieSceneSubTrack
{
public:
	GENERATED_BODY()

	virtual const TArray<UMovieSceneSection*>& GetAllSections() const override { return SectionArray; }

	UPROPERTY()
	TArray<TObjectPtr<UMovieSceneSection>> SectionArray;
};

UCLASS(MinimalAPI)
class UTestMovieSceneSubSection : public UMovieSceneSubSection
{
	GENERATED_BODY()
};

UCLASS(MinimalAPI)
class UTestMovieSceneEvalHookTrack : public UMovieSceneTrack
{
public:
	GENERATED_BODY()

	virtual const TArray<UMovieSceneSection*>& GetAllSections() const override { return SectionArray; }

	virtual bool IsEmpty() const override;
	virtual bool SupportsType(TSubclassOf<UMovieSceneSection> SectionClass) const override;
	virtual void AddSection(UMovieSceneSection& Section) override;
	virtual UMovieSceneSection* CreateNewSection() override;
	virtual bool HasSection(const UMovieSceneSection& Section) const override;
	virtual void RemoveSection(UMovieSceneSection& Section) override;
	virtual void RemoveSectionAt(int32 SectionIndex) override;
#if WITH_EDITORONLY_DATA
	virtual FText GetDisplayName() const override { return FText(); }
#endif

	UPROPERTY()
	TArray<TObjectPtr<UMovieSceneSection>> SectionArray;
};

UCLASS(MinimalAPI)
class UTestMovieSceneEvalHookSection : public UMovieSceneHookSection
{
public:
	GENERATED_BODY()

	UTestMovieSceneEvalHookSection(const FObjectInitializer& ObjInit)
		: Super(ObjInit)
	{
		bRequiresRangedHook = true;
		bRequiresTriggerHooks = true;
		EvalOptions.CompletionMode = EMovieSceneCompletionMode::RestoreState;
	}

	int32 StartValue = 1000;
	int32 EndValue   = 2000;

	TArray<FFrameNumber> TriggerTimes;

	virtual void Begin(TSharedRef<FSharedPlaybackState> SharedPlaybackState, const UE::MovieScene::FEvaluationHookParams& Params) const override;
	virtual void Update(TSharedRef<FSharedPlaybackState> SharedPlaybackState, const UE::MovieScene::FEvaluationHookParams& Params) const override;
	virtual void End(TSharedRef<FSharedPlaybackState> SharedPlaybackState, const UE::MovieScene::FEvaluationHookParams& Params) const override;
	virtual void Trigger(TSharedRef<FSharedPlaybackState> SharedPlaybackState, const UE::MovieScene::FEvaluationHookParams& Params) const override;

	virtual TArrayView<const FFrameNumber> GetTriggerTimes() const
	{
		return TriggerTimes;
	}
};

UENUM(BlueprintType)
enum class ETestMovieSceneEnum : uint8
{
	One,
	Two,
	Three
};

USTRUCT(BlueprintType)
struct FTestMovieSceneStruct
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category="Test")
	float First = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category="Test")
	float Second = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category="Test")
	ETestMovieSceneEnum Enum = ETestMovieSceneEnum::One;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category="Test")
	FVector Vector = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category="Test")
	TArray<int32> MultipleIntegers;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category="Test")
	TArray<FVector> MultipleVectors;
};

USTRUCT(BlueprintType)
struct FTestMovieSceneStruct2
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category="Test")
	float First = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category="Test")
	float Second = 0.f;
};

UCLASS(MinimalAPI, BlueprintType)
class UTestMovieSceneObject : public UObject
{
	GENERATED_BODY()
};

UCLASS(MinimalAPI, BlueprintType)
class ATestMovieSceneArrayPropertiesActor : public AActor
{
	GENERATED_BODY()

public:

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category="Test")
	bool TestBool = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category="Test")
	ETestMovieSceneEnum TestEnum = ETestMovieSceneEnum::One;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category="Test")
	int32 TestInt32 = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category="Test")
	TObjectPtr<UTestMovieSceneObject> TestObject;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category="Test")
	FVector TestVector = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category="Test")
	TArray<float> MultipleFloats;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category="Test")
	FTestMovieSceneStruct SingleStruct;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category="Test")
	TArray<FTestMovieSceneStruct> MultipleStructs;
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category="Test")
	FInstancedStruct SingleInstancedStruct;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Interp, Category="Test")
	TArray<FInstancedStruct> MultipleInstancedStructs;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, BlueprintSetter="SetTestSetterFloat", Interp, Category="Test")
	float TestSetterFloat = 0;

public:

	int32 NumSetTestSetterFloatCalls = 0;

public:

	ATestMovieSceneArrayPropertiesActor(const FObjectInitializer& ObjInit)
		: AActor(ObjInit)
	{}

	UFUNCTION(BlueprintCallable, Category="Test")
	void SetTestSetterFloat(float InValue)
	{
		TestSetterFloat = InValue;
		++NumSetTestSetterFloatCalls;
	}
};

/**
 * Mirrors the pre-instanced-struct layout of FMovieSceneDecorationContainer so tests can produce
 * legacy-format archives. The property name and type must continue to match what
 * FMovieSceneDecorationContainer::Decorations serialized as before the FInstancedStruct conversion.
 */
USTRUCT()
struct FTestMovieSceneLegacyDecorationContainer
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<TObjectPtr<UObject>> Decorations;
};

/** Plain struct decoration type for exercising the struct decoration container API. */
USTRUCT()
struct FTestMovieSceneDecorationStruct
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Value = 0;
};

/** Derived object decoration for the base class matching tests */
UCLASS(MinimalAPI)
class UTestMovieSceneDerivedObject : public UTestMovieSceneObject
{
	GENERATED_BODY()
};

/** Track whose removal handler removes another decoration, so removal can be tested with a re-entrant callback */
UCLASS(MinimalAPI)
class UTestReentrantRemovalTrack : public UTestMovieSceneTrack
{
	GENERATED_BODY()

public:

	TArray<UObject*> RemovedDecorations;

private:

	virtual void OnDecorationRemoved(UObject* Decoration) override
	{
		Super::OnDecorationRemoved(Decoration);

		RemovedDecorations.Add(Decoration);
		RemoveDecoration<UTestMovieSceneLifetimeDecoration>();
	}
};
