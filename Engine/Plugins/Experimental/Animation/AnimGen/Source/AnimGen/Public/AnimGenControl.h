// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimGenTraining.h"

#include "AnimDatabase.h"
#include "AnimDatabaseFrameRanges.h"

#include "LearningObservation.h"
#include "LearningFrameRangeSet.h"

#include "Kismet/BlueprintFunctionLibrary.h"
#include "Misc/SpinLock.h"

#include "AnimGenControl.generated.h"

#define UE_API ANIMGEN_API

struct FTransformTrajectory;

class UAnimDatabase;
class UAnimGenAutoEncoder;

/** Blueprint accessible version of a control schema element. Represents a single control type in the schema. */
USTRUCT(BlueprintType)
struct FAnimGenControlSchemaElement
{
	GENERATED_BODY()

	/** Custom Serialization */
	UE_API bool Serialize(FArchive& Ar);

	UE::Learning::Observation::FSchemaElement SchemaElement;
};

UE_API bool operator==(const FAnimGenControlSchemaElement& Lhs, const FAnimGenControlSchemaElement& Rhs);

UE_API uint32 GetTypeHash(const FAnimGenControlSchemaElement& Element);

template<>
struct TStructOpsTypeTraits<FAnimGenControlSchemaElement> : public TStructOpsTypeTraitsBase2<FAnimGenControlSchemaElement>
{
	enum
	{
		WithIdenticalViaEquality = true,
		WithSerializer = true
	};
};

/** Blueprint accessible version of a control object element. Represents a single instance of a control object type. */
USTRUCT(BlueprintType)
struct FAnimGenControlObjectElement
{
	GENERATED_BODY()

	/** Custom Serialization */
	UE_API bool Serialize(FArchive& Ar);

	UE::Learning::Observation::FObjectElement ObjectElement;
};

UE_API bool operator==(const FAnimGenControlObjectElement& Lhs, const FAnimGenControlObjectElement& Rhs);

UE_API uint32 GetTypeHash(const FAnimGenControlObjectElement& Element);

template<>
struct TStructOpsTypeTraits<FAnimGenControlObjectElement> : public TStructOpsTypeTraitsBase2<FAnimGenControlObjectElement>
{
	enum
	{
		WithIdenticalViaEquality = true,
		WithSerializer = true
	};
};

namespace UE::AnimGen
{
	/** Wrapped FSchema object to include a lock to allow for BlueprintThreadSafe access */
	struct FControlSchema
	{
		FSpinLock Lock;
		Learning::Observation::FSchema Schema;
	};

	/** Wrapped FObject object to include a lock to allow for BlueprintThreadSafe access */
	struct FControlObject
	{
		FSpinLock Lock;
		Learning::Observation::FObject Object;
	};

	class FSpinLockScope
	{
	public:
		UE_NODISCARD_CTOR explicit FSpinLockScope(FSpinLock& InLock)
			: Lock(InLock)
		{
			Lock.Lock();
		}

		~FSpinLockScope()
		{
			Lock.Unlock();
		}

	private:
		FSpinLock& Lock;

		UE_NONCOPYABLE(FSpinLockScope);
	};
}

/** Blueprint accessible version of a control schema */
USTRUCT(BlueprintType)
struct FAnimGenControlSchema
{
	GENERATED_BODY()
	
	/** Check if the schema is valid */
	UE_API bool IsValid() const;

	/** Check if the given element is valid for this schema */
	UE_API bool IsElementValid(const FAnimGenControlSchemaElement& Element) const;

	/** Invalidate the schema */
	UE_API void Invalidate();

	/** Custom Serialization */
	UE_API bool Serialize(FArchive& Ar);

	TSharedPtr<UE::AnimGen::FControlSchema, ESPMode::ThreadSafe> ObservationSchema;
};

UE_API bool operator==(const FAnimGenControlSchema& Lhs, const FAnimGenControlSchema& Rhs);

template<>
struct TStructOpsTypeTraits<FAnimGenControlSchema> : public TStructOpsTypeTraitsBase2<FAnimGenControlSchema>
{
	enum
	{
		WithIdenticalViaEquality = true,
		WithSerializer = true
	};
};

/** Blueprint accessible version of a control object */
USTRUCT(BlueprintType)
struct FAnimGenControlObject
{
	GENERATED_BODY()

	/** Check if the control object is valid */
	UE_API bool IsValid() const;

	/** Check if the given element is valid for this control object */
	UE_API bool IsElementValid(const FAnimGenControlObjectElement& Element) const;

	/** Invalidate the control object */
	UE_API void Invalidate();

	/** Custom Serialization */
	UE_API bool Serialize(FArchive& Ar);

	TSharedPtr<UE::AnimGen::FControlObject, ESPMode::ThreadSafe> ObservationObject;
};

UE_API bool operator==(const FAnimGenControlObject& Lhs, const FAnimGenControlObject& Rhs);

template<>
struct TStructOpsTypeTraits<FAnimGenControlObject> : public TStructOpsTypeTraitsBase2<FAnimGenControlObject>
{
	enum
	{
		WithIdenticalViaEquality = true,
		WithSerializer = true
	};
};

/** Enum used to determine between two options in an Either control */
UENUM(BlueprintType)
enum class EAnimGenEitherControl : uint8
{
	A,
	B,
};

/** Enum used to determine between null and valid in an Optional control */
UENUM(BlueprintType)
enum class EAnimGenOptionalControl : uint8
{
	Null,
	Valid,
};

namespace UE::AnimGen
{
	/**
	 * Control set data contains the frame ranges in the database associated with the controls, and for each of those frames the control object which
	 * stores that frame's control along with the control element within it. This means a control set owns all of the control data it references.
	 */
	struct FControlSetData
	{
		UE::Learning::FFrameRangeSet FrameRangeSet;
		TArray<FAnimGenControlObject> ControlObjects;
		TArray<FAnimGenControlObjectElement> ControlElements;
	};
}

/** Blueprint accessible version of a control set. Represents a set of controls for a set of frames in the database */
USTRUCT(BlueprintType)
struct FAnimGenControlSet
{
	GENERATED_BODY()

	/** Get the array of per-frame control objects for this control set */
	UE_API TArrayView<const FAnimGenControlObject> GetControlObjects() const;

	/** Get the array of control object elements for this control set. Each element belongs to the control object for the same frame */
	UE_API TArrayView<const FAnimGenControlObjectElement> GetControlElements() const;

	/** Check if this control set is valid */
	UE_API bool IsValid() const;

	/*** Invalidate this control set */
	UE_API void Invalidate();

	TSharedPtr<UE::AnimGen::FControlSetData, ESPMode::ThreadSafe> Data;
};

/**
 * Blueprint function library used for creating control schema elements, control object elements, and control sets.
 *
 * Controls come in three matching flavours, and for most control types there is one function of each kind:
 *
 * - Specify... adds a control to a Control Schema. The schema describes the shape of the controls a model takes as
 *   input, and is what the network architecture is built from. This is done once, up-front.
 * - Make... adds an actual control value to a Control Object. The object holds the control data for a single frame of
 *   evaluation and must match the shape described by the schema.
 * - Get... reads a control value back out of a Control Object, and returns if it was read successfully.
 *
 * In addition, Make...ControlSet functions build a Control Set, which is the equivalent of a Control Object but for
 * many frames of an Anim Database at once, and is what is used to build the controls for training data.
 *
 * Every control carries a Tag, which is used to sanity-check that the control being read or written is the one that
 * was specified, and to give useful names when debugging. The tag given during Make and Get should match the tag
 * given during Specify.
 */
UCLASS(BlueprintType, meta=(BlueprintThreadSafe))
class UAnimGenControls : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:

	/**
	 * Makes a new, empty control schema, ready to have controls specified in it.
	 *
	 * @return The newly created control schema.
	 */
	UFUNCTION(BlueprintCallable, Category = "AnimGen")
	static UE_API FAnimGenControlSchema MakeControlSchema();

	/**
	 * Makes a new, empty control object, ready to have controls made in it.
	 *
	 * @return The newly created control object.
	 */
	UFUNCTION(BlueprintCallable, Category = "AnimGen")
	static UE_API FAnimGenControlObject MakeControlObject();

	/**
	 * Removes all of the controls from the given control schema, leaving it valid but empty. Any schema elements
	 * previously created from it become invalid.
	 *
	 * @param Schema The Control Schema to reset.
	 */
	UFUNCTION(BlueprintCallable, Category = "AnimGen")
	static UE_API void ResetControlSchema(UPARAM(ref) FAnimGenControlSchema& Schema);

	/**
	 * Removes all of the controls from the given control object, leaving it valid but empty. Any object elements
	 * previously created from it become invalid.
	 *
	 * @param Object The Control Object to reset.
	 */
	UFUNCTION(BlueprintCallable, Category = "AnimGen")
	static UE_API void ResetControlObject(UPARAM(ref) FAnimGenControlObject& Object);

	/**
	 * Checks if the given control schema is valid, i.e. that it was made by MakeControlSchema and not default constructed.
	 *
	 * @param Schema The Control Schema to check.
	 * @return true when the control schema is valid, otherwise false.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen")
	static UE_API bool IsControlSchemaValid(const FAnimGenControlSchema& Schema);

	/**
	 * Checks if the given control object is valid, i.e. that it was made by MakeControlObject and not default constructed.
	 *
	 * @param Object The Control Object to check.
	 * @return true when the control object is valid, otherwise false.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen")
	static UE_API bool IsControlObjectValid(const FAnimGenControlObject& Object);

	/**
	 * Checks that a control object element has the same structure as the control schema element it is meant to match,
	 * recursing into all of their sub-elements. Any mismatch in type, size, names, or tags is logged.
	 *
	 * @param Schema The Control Schema.
	 * @param SchemaElement The control schema element describing the expected structure.
	 * @param Object The Control Object.
	 * @param ObjectElement The control object element to validate.
	 * @return true when the control object element matches the control schema element, otherwise false.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen")
	static UE_API bool ValidateControlObjectMatchesSchema(
		const FAnimGenControlSchema& Schema,
		const FAnimGenControlSchemaElement SchemaElement,
		const FAnimGenControlObject& Object,
		const FAnimGenControlObjectElement ObjectElement);

	/**
	 * Copies a control schema element, along with all of its sub-elements, from another control schema into the given control schema.
	 *
	 * @param Schema The Control Schema to copy the element into.
	 * @param SourceSchema The Control Schema containing the element to copy. Must be a different schema to Schema.
	 * @param SourceElement The control schema element to copy.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen")
	static UE_API FAnimGenControlSchemaElement CopyControlSchemaElement(
		UPARAM(ref) FAnimGenControlSchema& Schema,
		const FAnimGenControlSchema& SourceSchema,
		const FAnimGenControlSchemaElement SourceElement);

	/**
	 * Copies a control object element, along with all of its sub-elements, from another control object into the given control object.
	 *
	 * @param Object The Control Object to copy the element into.
	 * @param SourceObject The Control Object containing the element to copy. Must be a different object to Object.
	 * @param SourceElement The control object element to copy.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen")
	static UE_API FAnimGenControlObjectElement CopyControlObjectElement(
		UPARAM(ref) FAnimGenControlObject& Object,
		const FAnimGenControlObject& SourceObject,
		const FAnimGenControlObjectElement SourceElement);

public:

	/**
	 * Specifies a new null control. This is an empty control which carries no data, and is useful as a placeholder,
	 * such as for the empty case of an Optional control.
	 *
	 * @param Schema The Control Schema.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 1))
	static UE_API FAnimGenControlSchemaElement SpecifyNullControl(UPARAM(ref) FAnimGenControlSchema& Schema, const FName Tag = TEXT("NullControl"));

	/**
	 * Specifies a new continuous control. This is a fixed-size vector of floats, and is the control type most of the
	 * other basic control types are built from.
	 *
	 * @param Schema The Control Schema.
	 * @param Size The number of float values in the control.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlSchemaElement SpecifyContinuousControl(UPARAM(ref) FAnimGenControlSchema& Schema, const int32 Size, const FName Tag = TEXT("ContinuousControl"));

	/**
	 * Specifies a new named exclusive discrete control. This is a choice of exactly one of the given named options.
	 *
	 * @param Schema The Control Schema.
	 * @param ElementNames The names of the options which can be chosen between. Must not contain duplicates.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlSchemaElement SpecifyNamedExclusiveDiscreteControl(UPARAM(ref) FAnimGenControlSchema& Schema, const TArray<FName>& ElementNames, const FName Tag = TEXT("NamedExclusiveDiscreteControl"));

	/** Array view version of SpecifyNamedExclusiveDiscreteControl. */
	static UE_API FAnimGenControlSchemaElement SpecifyNamedExclusiveDiscreteControlFromArrayView(UPARAM(ref) FAnimGenControlSchema& Schema, const TArrayView<const FName> ElementNames, const FName Tag = TEXT("NamedExclusiveDiscreteControl"));

	/**
	 * Specifies a new named inclusive discrete control. This is a choice of any number of the given named options,
	 * including none of them.
	 *
	 * @param Schema The Control Schema.
	 * @param ElementNames The names of the options which can be chosen between. Must not contain duplicates.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlSchemaElement SpecifyNamedInclusiveDiscreteControl(UPARAM(ref) FAnimGenControlSchema& Schema, const TArray<FName>& ElementNames, const FName Tag = TEXT("NamedInclusiveDiscreteControl"));

	/** Array view version of SpecifyNamedInclusiveDiscreteControl. */
	static UE_API FAnimGenControlSchemaElement SpecifyNamedInclusiveDiscreteControlFromArrayView(UPARAM(ref) FAnimGenControlSchema& Schema, const TArrayView<const FName> ElementNames, const FName Tag = TEXT("NamedInclusiveDiscreteControl"));

	/**
	 * Specifies a new exclusive discrete control. This is a choice of exactly one index in the range [0, Size). It is
	 * the unnamed equivalent of a Named Exclusive Discrete control.
	 *
	 * @param Schema The Control Schema.
	 * @param Size The number of options which can be chosen between.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlSchemaElement SpecifyExclusiveDiscreteControl(UPARAM(ref) FAnimGenControlSchema& Schema, const int32 Size, const FName Tag = TEXT("ExclusiveDiscreteControl"));

	/**
	 * Specifies a new inclusive discrete control. This is a choice of any number of indices in the range [0, Size),
	 * including none of them. It is the unnamed equivalent of a Named Inclusive Discrete control.
	 *
	 * @param Schema The Control Schema.
	 * @param Size The number of options which can be chosen between.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlSchemaElement SpecifyInclusiveDiscreteControl(UPARAM(ref) FAnimGenControlSchema& Schema, const int32 Size, const FName Tag = TEXT("InclusiveDiscreteControl"));

	/**
	 * Specifies a new count control. This represents an integer count as a single continuous value normalized by the
	 * maximum count it can take, and is used to give the elements of an Array control their ordering.
	 *
	 * @param Schema The Control Schema.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 1))
	static UE_API FAnimGenControlSchemaElement SpecifyCountControl(UPARAM(ref) FAnimGenControlSchema& Schema, const FName Tag = TEXT("CountControl"));

	/**
	 * Specifies a new struct control. This combines a fixed set of named sub-controls, all of which are always present.
	 *
	 * @param Schema The Control Schema.
	 * @param Elements The named sub-controls making up this struct. Sorted by name internally, so the order given does not matter.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlSchemaElement SpecifyStructControl(UPARAM(ref) FAnimGenControlSchema& Schema, const TMap<FName, FAnimGenControlSchemaElement>& Elements, const FName Tag = TEXT("StructControl"));

	/**
	 * Specifies a new struct control from parallel arrays of names and sub-controls. See SpecifyStructControl.
	 *
	 * @param Schema The Control Schema.
	 * @param ElementNames The names of the sub-controls. Must not contain duplicates and must match Elements in size.
	 * @param Elements The sub-controls making up this struct.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3))
	static UE_API FAnimGenControlSchemaElement SpecifyStructControlFromArrays(UPARAM(ref) FAnimGenControlSchema& Schema, const TArray<FName>& ElementNames, const TArray<FAnimGenControlSchemaElement>& Elements, const FName Tag = TEXT("StructControl"));

	/** Array view version of SpecifyStructControlFromArrays. */
	static UE_API FAnimGenControlSchemaElement SpecifyStructControlFromArrayViews(UPARAM(ref) FAnimGenControlSchema& Schema, const TArrayView<const FName> ElementNames, const TArrayView<const FAnimGenControlSchemaElement> Elements, const FName Tag = TEXT("StructControl"));

	/**
	 * Specifies a new exclusive union control. This is exactly one of a fixed set of named sub-controls, where which
	 * one is present can vary from frame to frame. The chosen sub-control is encoded into a shared-size encoding so
	 * that all of the options produce an input of the same size.
	 *
	 * @param Schema The Control Schema.
	 * @param Elements The named sub-controls which can be chosen between. Sorted by name internally, so the order given does not matter.
	 * @param EncodingSize The size of the encoding used to combine the sub-controls.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlSchemaElement SpecifyExclusiveUnionControl(UPARAM(ref) FAnimGenControlSchema& Schema, const TMap<FName, FAnimGenControlSchemaElement>& Elements, const int32 EncodingSize = 128, const FName Tag = TEXT("ExclusiveUnionControl"));

	/**
	 * Specifies a new exclusive union control from parallel arrays of names and sub-controls. See SpecifyExclusiveUnionControl.
	 *
	 * @param Schema The Control Schema.
	 * @param ElementNames The names of the sub-controls. Must not contain duplicates and must match Elements in size.
	 * @param Elements The sub-controls which can be chosen between.
	 * @param EncodingSize The size of the encoding used to combine the sub-controls.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3))
	static UE_API FAnimGenControlSchemaElement SpecifyExclusiveUnionControlFromArrays(UPARAM(ref) FAnimGenControlSchema& Schema, const TArray<FName>& ElementNames, const TArray<FAnimGenControlSchemaElement>& Elements, const int32 EncodingSize = 128, const FName Tag = TEXT("ExclusiveUnionControl"));

	/** Array view version of SpecifyExclusiveUnionControlFromArrays. */
	static UE_API FAnimGenControlSchemaElement SpecifyExclusiveUnionControlFromArrayViews(UPARAM(ref) FAnimGenControlSchema& Schema, const TArrayView<const FName> ElementNames, const TArrayView<const FAnimGenControlSchemaElement> Elements, const int32 EncodingSize = 128, const FName Tag = TEXT("ExclusiveUnionControl"));

	/**
	 * Specifies a new inclusive union control. This is any number of a fixed set of named sub-controls, including none
	 * of them, where which ones are present can vary from frame to frame. The present sub-controls are combined using
	 * attention so that any combination of them produces an input of the same size.
	 *
	 * @param Schema The Control Schema.
	 * @param Elements The named sub-controls which can be chosen between. Sorted by name internally, so the order given does not matter.
	 * @param AttentionEncodingSize The size of the attention embedding to use, per attention head.
	 * @param AttentionHeadNum The number of attention heads to use when combining the sub-controls.
	 * @param ValueEncodingSize The size of the output encoding to use, per attention head.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlSchemaElement SpecifyInclusiveUnionControl(UPARAM(ref) FAnimGenControlSchema& Schema, const TMap<FName, FAnimGenControlSchemaElement>& Elements, const int32 AttentionEncodingSize = 32, const int32 AttentionHeadNum = 4, const int32 ValueEncodingSize = 32, const FName Tag = TEXT("InclusiveUnionControl"));

	/**
	 * Specifies a new inclusive union control from parallel arrays of names and sub-controls. See SpecifyInclusiveUnionControl.
	 *
	 * @param Schema The Control Schema.
	 * @param ElementNames The names of the sub-controls. Must not contain duplicates and must match Elements in size.
	 * @param Elements The sub-controls which can be chosen between.
	 * @param AttentionEncodingSize The size of the attention embedding to use, per attention head.
	 * @param AttentionHeadNum The number of attention heads to use when combining the sub-controls.
	 * @param ValueEncodingSize The size of the output encoding to use, per attention head.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3))
	static UE_API FAnimGenControlSchemaElement SpecifyInclusiveUnionControlFromArrays(UPARAM(ref) FAnimGenControlSchema& Schema, const TArray<FName>& ElementNames, const TArray<FAnimGenControlSchemaElement>& Elements, const int32 AttentionEncodingSize = 32, const int32 AttentionHeadNum = 4, const int32 ValueEncodingSize = 32, const FName Tag = TEXT("InclusiveUnionControl"));

	/** Array view version of SpecifyInclusiveUnionControlFromArrays. */
	static UE_API FAnimGenControlSchemaElement SpecifyInclusiveUnionControlFromArrayViews(UPARAM(ref) FAnimGenControlSchema& Schema, const TArrayView<const FName> ElementNames, const TArrayView<const FAnimGenControlSchemaElement> Elements, const int32 AttentionEncodingSize = 32, const int32 AttentionHeadNum = 4, const int32 ValueEncodingSize = 32, const FName Tag = TEXT("InclusiveUnionControl"));

	/**
	 * Specifies a new static array control. This is an ordered, fixed-length array where every entry has the same
	 * sub-control type, and every entry is always present.
	 *
	 * @param Schema The Control Schema.
	 * @param Element The control type of each entry in the array.
	 * @param Num The number of entries in the array.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3))
	static UE_API FAnimGenControlSchemaElement SpecifyStaticArrayControl(UPARAM(ref) FAnimGenControlSchema& Schema, const FAnimGenControlSchemaElement Element, const int32 Num, const FName Tag = TEXT("StaticArrayControl"));

	/**
	 * Specifies a new set control. This is an unordered, variable-length collection of entries which all have the same
	 * sub-control type. The entries are combined using attention so that any number of them produces an input of the
	 * same size, and because the combination is order independent the entries have no ordering.
	 *
	 * @param Schema The Control Schema.
	 * @param Element The control type of each entry in the set.
	 * @param MaxNum The maximum number of entries the set can contain.
	 * @param AttentionEncodingSize The size of the attention embedding to use, per attention head.
	 * @param AttentionHeadNum The number of attention heads to use when combining the entries.
	 * @param ValueEncodingSize The size of the output encoding to use, per attention head.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3))
	static UE_API FAnimGenControlSchemaElement SpecifySetControl(UPARAM(ref) FAnimGenControlSchema& Schema, const FAnimGenControlSchemaElement Element, const int32 MaxNum, const int32 AttentionEncodingSize = 32, const int32 AttentionHeadNum = 4, const int32 ValueEncodingSize = 32, const FName Tag = TEXT("SetControl"));

	/**
	 * Specifies a new named sparse control. This is a set of named float values, of which only some are given on any
	 * particular frame, with the rest treated as zero.
	 *
	 * @param Schema The Control Schema.
	 * @param ElementNames The names of the values in the control. Must not contain duplicates.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlSchemaElement SpecifyNamedSparseControl(UPARAM(ref) FAnimGenControlSchema& Schema, const TArray<FName>& ElementNames, const FName Tag = TEXT("NamedSparseControl"));

	/** Array view version of SpecifyNamedSparseControl. */
	static UE_API FAnimGenControlSchemaElement SpecifyNamedSparseControlFromArrayView(UPARAM(ref) FAnimGenControlSchema& Schema, const TArrayView<const FName> ElementNames, const FName Tag = TEXT("NamedSparseControl"));

	/**
	 * Specifies a new sparse control. This is a fixed-size vector of floats of which only some are given on any
	 * particular frame, with the rest treated as zero. It is the unnamed equivalent of a Named Sparse control.
	 *
	 * @param Schema The Control Schema.
	 * @param Size The number of values in the control.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlSchemaElement SpecifySparseControl(UPARAM(ref) FAnimGenControlSchema& Schema, const int32 Size, const FName Tag = TEXT("SparseControl"));

	/**
	 * Specifies a new pair control. This is a struct control of two sub-controls named "Key" and "Value", and is what
	 * the entries of Map and Array controls are built from.
	 *
	 * @param Schema The Control Schema.
	 * @param Key The control type of the key.
	 * @param Value The control type of the value.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3))
	static UE_API FAnimGenControlSchemaElement SpecifyPairControl(UPARAM(ref) FAnimGenControlSchema& Schema, const FAnimGenControlSchemaElement Key, const FAnimGenControlSchemaElement Value, const FName Tag = TEXT("PairControl"));

	/**
	 * Specifies a new array control. This is an ordered, variable-length array where every entry has the same
	 * sub-control type. It is built as a Set of Pairs of a Count control and the entry, where the count gives each
	 * entry its position in the array.
	 *
	 * @param Schema The Control Schema.
	 * @param Element The control type of each entry in the array.
	 * @param MaxNum The maximum number of entries the array can contain.
	 * @param AttentionEncodingSize The size of the attention embedding to use, per attention head.
	 * @param AttentionHeadNum The number of attention heads to use when combining the entries.
	 * @param ValueEncodingSize The size of the output encoding to use, per attention head.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3))
	static UE_API FAnimGenControlSchemaElement SpecifyArrayControl(UPARAM(ref) FAnimGenControlSchema& Schema, const FAnimGenControlSchemaElement Element, const int32 MaxNum, const int32 AttentionEncodingSize = 32, const int32 AttentionHeadNum = 4, const int32 ValueEncodingSize = 32, const FName Tag = TEXT("ArrayControl"));

	/**
	 * Specifies a new map control. This is a variable-length, unordered collection of key-value pairs, and is built as
	 * a Set of Pair controls.
	 *
	 * @param Schema The Control Schema.
	 * @param KeyElement The control type of the keys.
	 * @param ValueElement The control type of the values.
	 * @param MaxNum The maximum number of pairs the map can contain.
	 * @param AttentionEncodingSize The size of the attention embedding to use, per attention head.
	 * @param AttentionHeadNum The number of attention heads to use when combining the pairs.
	 * @param ValueEncodingSize The size of the output encoding to use, per attention head.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 4))
	static UE_API FAnimGenControlSchemaElement SpecifyMapControl(UPARAM(ref) FAnimGenControlSchema& Schema, const FAnimGenControlSchemaElement KeyElement, const FAnimGenControlSchemaElement ValueElement, const int32 MaxNum, const int32 AttentionEncodingSize = 32, const int32 AttentionHeadNum = 4, const int32 ValueEncodingSize = 32, const FName Tag = TEXT("MapControl"));

	/**
	 * Specifies a new enum control. This is a named exclusive discrete control whose options are the values of the
	 * given enum, so exactly one enum value is chosen.
	 *
	 * @param Schema The Control Schema.
	 * @param Enum The enum whose values make up the options. Must be the same enum given during Make.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlSchemaElement SpecifyEnumControl(UPARAM(ref) FAnimGenControlSchema& Schema, const UEnum* Enum, const FName Tag = TEXT("EnumControl"));

	/**
	 * Specifies a new bitmask control. This is a named inclusive discrete control whose options are the values of the
	 * given enum, so any combination of enum values can be chosen.
	 *
	 * @param Schema The Control Schema.
	 * @param Enum The enum whose values make up the options. Must have at most 32 values, and be the same enum given during Make.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlSchemaElement SpecifyBitmaskControl(UPARAM(ref) FAnimGenControlSchema& Schema, const UEnum* Enum, const FName Tag = TEXT("BitmaskControl"));

	/**
	 * Specifies a new optional control. This is an exclusive union of a Null control and the given control, so on any
	 * frame the control is either absent or present.
	 *
	 * @param Schema The Control Schema.
	 * @param Element The control type used when the control is present.
	 * @param EncodingSize The size of the encoding used to combine the null and valid cases.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlSchemaElement SpecifyOptionalControl(UPARAM(ref) FAnimGenControlSchema& Schema, const FAnimGenControlSchemaElement Element, const int32 EncodingSize = 128, const FName Tag = TEXT("OptionalControl"));

	/**
	 * Specifies a new either control. This is an exclusive union of two controls named "A" and "B", so on any frame
	 * exactly one of the two is given.
	 *
	 * @param Schema The Control Schema.
	 * @param A The control type of the first option.
	 * @param B The control type of the second option.
	 * @param EncodingSize The size of the encoding used to combine the two options.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3))
	static UE_API FAnimGenControlSchemaElement SpecifyEitherControl(UPARAM(ref) FAnimGenControlSchema& Schema, const FAnimGenControlSchemaElement A, const FAnimGenControlSchemaElement B, const int32 EncodingSize = 128, const FName Tag = TEXT("EitherControl"));

	/**
	 * Specifies a new encoding control. This wraps another control in a small network which encodes it to a fixed
	 * size, and is useful for compressing a large control down before it is combined with others.
	 *
	 * @param Schema The Control Schema.
	 * @param Element The control type to encode.
	 * @param EncodingSize The size the sub-control is encoded to. Must be greater than zero.
	 * @param HiddenLayerNum The number of layers in the encoding network. Must be greater than zero.
	 * @param ActivationFunction The activation function used by the encoding network.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlSchemaElement SpecifyEncodingControl(UPARAM(ref) FAnimGenControlSchema& Schema, const FAnimGenControlSchemaElement Element, const int32 EncodingSize = 128, const int32 HiddenLayerNum = 1, const EAnimGenActivationFunction ActivationFunction = EAnimGenActivationFunction::ELU, const FName Tag = TEXT("EncodingControl"));

	/**
	 * Specifies a new bool control. This is a named exclusive discrete control choosing between "true" and "false".
	 *
	 * @param Schema The Control Schema.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 1))
	static UE_API FAnimGenControlSchemaElement SpecifyBoolControl(UPARAM(ref) FAnimGenControlSchema& Schema, const FName Tag = TEXT("BoolControl"));

	/**
	 * Specifies a new float control. This is a continuous control of a single value.
	 *
	 * @param Schema The Control Schema.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 1))
	static UE_API FAnimGenControlSchemaElement SpecifyFloatControl(UPARAM(ref) FAnimGenControlSchema& Schema, const FName Tag = TEXT("FloatControl"));

	/**
	 * Specifies a new location control. This is a continuous control of three values holding a position, given
	 * relative to some other transform when it is made.
	 *
	 * @param Schema The Control Schema.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 1))
	static UE_API FAnimGenControlSchemaElement SpecifyLocationControl(UPARAM(ref) FAnimGenControlSchema& Schema, const FName Tag = TEXT("LocationControl"));

	/**
	 * Specifies a new rotation control. This is a continuous control of six values, holding the forward and right axes
	 * of the rotation, which is a continuous representation better suited to learning than angles or quaternions.
	 *
	 * @param Schema The Control Schema.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 1))
	static UE_API FAnimGenControlSchemaElement SpecifyRotationControl(UPARAM(ref) FAnimGenControlSchema& Schema, const FName Tag = TEXT("RotationControl"));

	/**
	 * Specifies a new scale control. This is a continuous control of three values holding the scale in log space, so
	 * that scaling up and scaling down are symmetric.
	 *
	 * @param Schema The Control Schema.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 1))
	static UE_API FAnimGenControlSchemaElement SpecifyScaleControl(UPARAM(ref) FAnimGenControlSchema& Schema, const FName Tag = TEXT("ScaleControl"));

	/**
	 * Specifies a new transform control. This is a struct control of a Location, Rotation, and Scale control.
	 *
	 * @param Schema The Control Schema.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 1))
	static UE_API FAnimGenControlSchemaElement SpecifyTransformControl(UPARAM(ref) FAnimGenControlSchema& Schema, const FName Tag = TEXT("TransformControl"));

	/**
	 * Specifies a new angle control. This is a continuous control of two values holding the sine and cosine of the
	 * angle, so that the representation is continuous as the angle wraps around.
	 *
	 * @param Schema The Control Schema.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 1))
	static UE_API FAnimGenControlSchemaElement SpecifyAngleControl(UPARAM(ref) FAnimGenControlSchema& Schema, const FName Tag = TEXT("AngleControl"));

	/**
	 * Specifies a new linear velocity control. This is a continuous control of three values, given relative to some
	 * other transform when it is made.
	 *
	 * @param Schema The Control Schema.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 1))
	static UE_API FAnimGenControlSchemaElement SpecifyLinearVelocityControl(UPARAM(ref) FAnimGenControlSchema& Schema, const FName Tag = TEXT("LinearVelocityControl"));

	/**
	 * Specifies a new angular velocity control. This is a continuous control of three values, given relative to some
	 * other transform when it is made.
	 *
	 * @param Schema The Control Schema.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 1))
	static UE_API FAnimGenControlSchemaElement SpecifyAngularVelocityControl(UPARAM(ref) FAnimGenControlSchema& Schema, const FName Tag = TEXT("AngularVelocityControl"));

	/**
	 * Specifies a new direction control. This is a continuous control of three values holding a normalized direction,
	 * given relative to some other transform when it is made.
	 *
	 * @param Schema The Control Schema.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 1))
	static UE_API FAnimGenControlSchemaElement SpecifyDirectionControl(UPARAM(ref) FAnimGenControlSchema& Schema, const FName Tag = TEXT("DirectionControl"));

	/**
	 * Specifies a new time control. This is a continuous control of a single value in seconds, given relative to some
	 * other time when it is made.
	 *
	 * @param Schema The Control Schema.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 1))
	static UE_API FAnimGenControlSchemaElement SpecifyTimeControl(UPARAM(ref) FAnimGenControlSchema& Schema, const FName Tag = TEXT("TimeControl"));


	/**
	 * Specifies a new static array control of Location controls. See SpecifyStaticArrayControl and SpecifyLocationControl.
	 *
	 * @param Schema The Control Schema.
	 * @param Num The number of locations in the array.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlSchemaElement SpecifyLocationsStaticArrayControl(UPARAM(ref) FAnimGenControlSchema& Schema, const int32 Num, const FName Tag = TEXT("LocationsStaticArrayControl"));

	/**
	 * Specifies a new static array control of Linear Velocity controls. See SpecifyStaticArrayControl and SpecifyLinearVelocityControl.
	 *
	 * @param Schema The Control Schema.
	 * @param Num The number of linear velocities in the array.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlSchemaElement SpecifyLinearVelocitiesStaticArrayControl(UPARAM(ref) FAnimGenControlSchema& Schema, const int32 Num, const FName Tag = TEXT("LinearVelocitiesStaticArrayControl"));

	/**
	 * Specifies a new static array control of Direction controls. See SpecifyStaticArrayControl and SpecifyDirectionControl.
	 *
	 * @param Schema The Control Schema.
	 * @param Num The number of directions in the array.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlSchemaElement SpecifyDirectionsStaticArrayControl(UPARAM(ref) FAnimGenControlSchema& Schema, const int32 Num, const FName Tag = TEXT("DirectionsStaticArrayControl"));


	/**
	 * Specifies a new pose control. This is a struct control of a static array of bone locations and a static array of
	 * bone linear velocities, both of which are given relative to the root transform when they are made.
	 *
	 * @param Schema The Control Schema.
	 * @param BoneNum The number of bones in the pose.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlSchemaElement SpecifyPoseControl(UPARAM(ref) FAnimGenControlSchema& Schema, const int32 BoneNum, const FName Tag = TEXT("PoseControl"));

	/**
	 * Specifies a new trajectory control. This is a struct control of a static array of sample locations and a static
	 * array of sample directions, both of which are given relative to some other transform when they are made.
	 *
	 * @param Schema The Control Schema.
	 * @param TrajectorySampleNum The number of samples in the trajectory.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlSchemaElement SpecifyTrajectoryControl(UPARAM(ref) FAnimGenControlSchema& Schema, const int32 TrajectorySampleNum, const FName Tag = TEXT("TrajectoryControl"));

	/**
	 * Specifies a new location trajectory control. This is like a Trajectory control but with only the sample
	 * locations and no directions.
	 *
	 * @param Schema The Control Schema.
	 * @param TrajectorySampleNum The number of samples in the trajectory.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlSchemaElement SpecifyLocationTrajectoryControl(UPARAM(ref) FAnimGenControlSchema& Schema, const int32 TrajectorySampleNum, const FName Tag = TEXT("LocationTrajectoryControl"));


	/**
	 * Specifies a new event control. This is a continuous control of two values encoding the time until some upcoming
	 * event, in a way which can also represent that time being unknown.
	 *
	 * @param Schema The Control Schema.
	 * @param Tag The tag of this new control. Used during control object validation and debugging.
	 * @return The newly created control schema element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 1))
	static UE_API FAnimGenControlSchemaElement SpecifyEventControl(UPARAM(ref) FAnimGenControlSchema& Schema, const FName Tag = TEXT("EventControl"));


public:

	/**
	 * Makes a new null control. This carries no data and is used as the empty case of controls such as Optional.
	 *
	 * @param Object The Control Object.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 1))
	static UE_API FAnimGenControlObjectElement MakeNullControl(UPARAM(ref) FAnimGenControlObject& Object, const FName Tag = TEXT("NullControl"));

	/**
	 * Makes a new continuous control from a vector of float values.
	 *
	 * @param Object The Control Object.
	 * @param Values The values of the control. Must match the size given during Specify.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlObjectElement MakeContinuousControl(UPARAM(ref) FAnimGenControlObject& Object, const TArray<float>& Values, const FName Tag = TEXT("ContinuousControl"));

	/** Array view version of MakeContinuousControl. */
	static UE_API FAnimGenControlObjectElement MakeContinuousControlFromArrayView(UPARAM(ref) FAnimGenControlObject& Object, const TArrayView<const float> Values, const FName Tag = TEXT("ContinuousControl"));

	/**
	 * Makes a new named exclusive discrete control, choosing a single one of the named options.
	 *
	 * @param Object The Control Object.
	 * @param ElementName The name of the chosen option. Must be one of the names given during Specify.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlObjectElement MakeNamedExclusiveDiscreteControl(UPARAM(ref) FAnimGenControlObject& Object, const FName ElementName, const FName Tag = TEXT("NamedExclusiveDiscreteControl"));

	/**
	 * Makes a new named inclusive discrete control, choosing any number of the named options.
	 *
	 * @param Object The Control Object.
	 * @param ElementNames The names of the chosen options. Must all be names given during Specify, and must not contain duplicates.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlObjectElement MakeNamedInclusiveDiscreteControl(UPARAM(ref) FAnimGenControlObject& Object, const TArray<FName>& ElementNames, const FName Tag = TEXT("NamedInclusiveDiscreteControl"));

	/** Array view version of MakeNamedInclusiveDiscreteControl. */
	static UE_API FAnimGenControlObjectElement MakeNamedInclusiveDiscreteControlFromArrayView(UPARAM(ref) FAnimGenControlObject& Object, const TArrayView<const FName> ElementNames, const FName Tag = TEXT("NamedInclusiveDiscreteControl"));

	/**
	 * Makes a new exclusive discrete control, choosing a single index.
	 *
	 * @param Object The Control Object.
	 * @param DiscreteIndex The chosen index. Must be in the range given by the size given during Specify.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlObjectElement MakeExclusiveDiscreteControl(UPARAM(ref) FAnimGenControlObject& Object, const int32 DiscreteIndex, const FName Tag = TEXT("ExclusiveDiscreteControl"));

	/**
	 * Makes a new inclusive discrete control, choosing any number of indices.
	 *
	 * @param Object The Control Object.
	 * @param DiscreteIndices The chosen indices. Must be in the range given by the size given during Specify, and must not contain duplicates.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlObjectElement MakeInclusiveDiscreteControl(UPARAM(ref) FAnimGenControlObject& Object, const TArray<int32>& DiscreteIndices, const FName Tag = TEXT("InclusiveDiscreteControl"));

	/** Array view version of MakeInclusiveDiscreteControl. */
	static UE_API FAnimGenControlObjectElement MakeInclusiveDiscreteControlFromArrayView(UPARAM(ref) FAnimGenControlObject& Object, const TArrayView<const int32> DiscreteIndices, const FName Tag = TEXT("InclusiveDiscreteControl"));

	/**
	 * Makes a new count control, storing the count as a single value normalized by the maximum count.
	 *
	 * @param Object The Control Object.
	 * @param Num The count to store.
	 * @param MaxNum The maximum count, used to normalize. Must not be zero, and must match what is given to Get.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3))
	static UE_API FAnimGenControlObjectElement MakeCountControl(UPARAM(ref) FAnimGenControlObject& Object, const int32 Num, const int32 MaxNum, const FName Tag = TEXT("CountControl"));

	/**
	 * Makes a new struct control from the given named sub-controls.
	 *
	 * @param Object The Control Object.
	 * @param Elements The named sub-controls. Must match the names given during Specify.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlObjectElement MakeStructControl(UPARAM(ref) FAnimGenControlObject& Object, const TMap<FName, FAnimGenControlObjectElement>& Elements, const FName Tag = TEXT("StructControl"));

	/**
	 * Makes a new struct control from parallel arrays of names and sub-controls. See MakeStructControl.
	 *
	 * @param Object The Control Object.
	 * @param ElementNames The names of the sub-controls. Must match Elements in size and the names given during Specify.
	 * @param Elements The sub-controls.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3))
	static UE_API FAnimGenControlObjectElement MakeStructControlFromArrays(UPARAM(ref) FAnimGenControlObject& Object, const TArray<FName>& ElementNames, const TArray<FAnimGenControlObjectElement>& Elements, const FName Tag = TEXT("StructControl"));

	/** Array view version of MakeStructControlFromArrays. */
	static UE_API FAnimGenControlObjectElement MakeStructControlFromArrayViews(UPARAM(ref) FAnimGenControlObject& Object, const TArrayView<const FName> ElementNames, const TArrayView<const FAnimGenControlObjectElement> Elements, const FName Tag = TEXT("StructControl"));

	/**
	 * Makes a new exclusive union control, giving the single sub-control which is present on this frame.
	 *
	 * @param Object The Control Object.
	 * @param ElementName The name of the sub-control which is present. Must be one of the names given during Specify.
	 * @param Element The sub-control which is present.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3))
	static UE_API FAnimGenControlObjectElement MakeExclusiveUnionControl(UPARAM(ref) FAnimGenControlObject& Object, const FName ElementName, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("ExclusiveUnionControl"));

	/**
	 * Makes a new inclusive union control, giving whichever sub-controls are present on this frame.
	 *
	 * @param Object The Control Object.
	 * @param Elements The named sub-controls which are present. May be empty, and must all be names given during Specify.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2, AutoCreateRefTerm = "Elements"))
	static UE_API FAnimGenControlObjectElement MakeInclusiveUnionControl(UPARAM(ref) FAnimGenControlObject& Object, const TMap<FName, FAnimGenControlObjectElement>& Elements, const FName Tag = TEXT("InclusiveUnionControl"));

	/**
	 * Makes a new inclusive union control from parallel arrays of names and sub-controls. See MakeInclusiveUnionControl.
	 *
	 * @param Object The Control Object.
	 * @param ElementNames The names of the sub-controls which are present. Must match Elements in size.
	 * @param Elements The sub-controls which are present.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3, AutoCreateRefTerm = "ElementNames,Elements"))
	static UE_API FAnimGenControlObjectElement MakeInclusiveUnionControlFromArrays(UPARAM(ref) FAnimGenControlObject& Object, const TArray<FName>& ElementNames, const TArray<FAnimGenControlObjectElement>& Elements, const FName Tag = TEXT("InclusiveUnionControl"));

	/** Array view version of MakeInclusiveUnionControlFromArrays. */
	static UE_API FAnimGenControlObjectElement MakeInclusiveUnionControlFromArrayViews(UPARAM(ref) FAnimGenControlObject& Object, const TArrayView<const FName> ElementNames, const TArrayView<const FAnimGenControlObjectElement> Elements, const FName Tag = TEXT("InclusiveUnionControl"));

	/**
	 * Makes a new static array control from an ordered array of sub-controls.
	 *
	 * @param Object The Control Object.
	 * @param Elements The entries of the array. Must match the number given during Specify.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlObjectElement MakeStaticArrayControl(UPARAM(ref) FAnimGenControlObject& Object, const TArray<FAnimGenControlObjectElement>& Elements, const FName Tag = TEXT("StaticArrayControl"));

	/** Array view version of MakeStaticArrayControl. */
	static UE_API FAnimGenControlObjectElement MakeStaticArrayControlFromArrayView(UPARAM(ref) FAnimGenControlObject& Object, const TArrayView<const FAnimGenControlObjectElement> Elements, const FName Tag = TEXT("StaticArrayControl"));

	/**
	 * Makes a new set control from an unordered set of sub-controls.
	 *
	 * @param Object The Control Object.
	 * @param Elements The entries of the set. May be empty, and must not exceed the maximum number given during Specify.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2, AutoCreateRefTerm = "Elements"))
	static UE_API FAnimGenControlObjectElement MakeSetControl(UPARAM(ref) FAnimGenControlObject& Object, const TSet<FAnimGenControlObjectElement>& Elements, const FName Tag = TEXT("SetControl"));

	/**
	 * Makes a new set control from an array of sub-controls. Since the control is a set, the order of the array has no
	 * effect on the result. See MakeSetControl.
	 *
	 * @param Object The Control Object.
	 * @param Elements The entries of the set. May be empty, and must not exceed the maximum number given during Specify.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2, AutoCreateRefTerm = "Elements"))
	static UE_API FAnimGenControlObjectElement MakeSetControlFromArray(UPARAM(ref) FAnimGenControlObject& Object, const TArray<FAnimGenControlObjectElement>& Elements, const FName Tag = TEXT("SetControl"));

	/** Array view version of MakeSetControlFromArray. */
	static UE_API FAnimGenControlObjectElement MakeSetControlFromArrayView(UPARAM(ref) FAnimGenControlObject& Object, const TArrayView<const FAnimGenControlObjectElement> Elements, const FName Tag = TEXT("SetControl"));

	/**
	 * Makes a new named sparse control, giving values for only those names which are set on this frame.
	 *
	 * @param Object The Control Object.
	 * @param ElementNames The names of the values being given. Must match ElementValues in size, and be names given during Specify.
	 * @param ElementValues The values of those names.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3))
	static UE_API FAnimGenControlObjectElement MakeNamedSparseControl(UPARAM(ref) FAnimGenControlObject& Object, const TArray<FName>& ElementNames, const TArray<float>& ElementValues, const FName Tag = TEXT("NamedSparseControl"));

	/** Array view version of MakeNamedSparseControl. */
	static UE_API FAnimGenControlObjectElement MakeNamedSparseControlFromArrayView(UPARAM(ref) FAnimGenControlObject& Object, const TArrayView<const FName> ElementNames, const TArrayView<const float> ElementValues, const FName Tag = TEXT("NamedSparseControl"));

	/**
	 * Makes a new sparse control, giving values for only those indices which are set on this frame.
	 *
	 * @param Object The Control Object.
	 * @param Indices The indices of the values being given. Must match Values in size, and be in the range given by the size given during Specify.
	 * @param Values The values at those indices.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3))
	static UE_API FAnimGenControlObjectElement MakeSparseControl(UPARAM(ref) FAnimGenControlObject& Object, const TArray<int32>& Indices, const TArray<float>& Values, const FName Tag = TEXT("SparseControl"));

	/** Array view version of MakeSparseControl. */
	static UE_API FAnimGenControlObjectElement MakeSparseControlFromArrayView(UPARAM(ref) FAnimGenControlObject& Object, const TArrayView<const int32> Indices, const TArrayView<const float> Values, const FName Tag = TEXT("SparseControl"));


	/**
	 * Makes a new pair control from a key control and a value control.
	 *
	 * @param Object The Control Object.
	 * @param Key The key sub-control.
	 * @param Value The value sub-control.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3))
	static UE_API FAnimGenControlObjectElement MakePairControl(UPARAM(ref) FAnimGenControlObject& Object, const FAnimGenControlObjectElement Key, const FAnimGenControlObjectElement Value, const FName Tag = TEXT("PairControl"));

	/**
	 * Makes a new array control from an ordered array of sub-controls. Each entry is paired with a Count control
	 * giving its index, which is what preserves the ordering of the array.
	 *
	 * @param Object The Control Object.
	 * @param Elements The entries of the array. May be empty, and must not exceed MaxNum.
	 * @param MaxNum The maximum number of entries, used to normalize the indices. Must match the maximum given during Specify, and what is given to Get.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3, AutoCreateRefTerm = "Elements"))
	static UE_API FAnimGenControlObjectElement MakeArrayControl(UPARAM(ref) FAnimGenControlObject& Object, const TArray<FAnimGenControlObjectElement>& Elements, const int32 MaxNum, const FName Tag = TEXT("ArrayControl"));

	/** Array view version of MakeArrayControl. */
	static UE_API FAnimGenControlObjectElement MakeArrayControlFromArrayView(UPARAM(ref) FAnimGenControlObject& Object, const TArrayView<const FAnimGenControlObjectElement> Elements, const int32 MaxNum, const FName Tag = TEXT("ArrayControl"));

	/**
	 * Makes a new map control from a map of key controls to value controls.
	 *
	 * @param Object The Control Object.
	 * @param Map The key-value pairs of the map. May be empty, and must not exceed the maximum number given during Specify.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2, AutoCreateRefTerm = "Map"))
	static UE_API FAnimGenControlObjectElement MakeMapControl(UPARAM(ref) FAnimGenControlObject& Object, const TMap<FAnimGenControlObjectElement, FAnimGenControlObjectElement>& Map, const FName Tag = TEXT("MapControl"));

	/**
	 * Makes a new map control from parallel arrays of key controls and value controls. See MakeMapControl.
	 *
	 * @param Object The Control Object.
	 * @param Keys The keys of the map. Must match Values in size.
	 * @param Values The values of the map.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3, AutoCreateRefTerm = "Keys,Values"))
	static UE_API FAnimGenControlObjectElement MakeMapControlFromArrays(UPARAM(ref) FAnimGenControlObject& Object, const TArray<FAnimGenControlObjectElement>& Keys, const TArray<FAnimGenControlObjectElement>& Values, const FName Tag = TEXT("MapControl"));

	/** Array view version of MakeMapControlFromArrays. */
	static UE_API FAnimGenControlObjectElement MakeMapControlFromArrayViews(UPARAM(ref) FAnimGenControlObject& Object, const TArrayView<const FAnimGenControlObjectElement> Keys, const TArrayView<const FAnimGenControlObjectElement> Values, const FName Tag = TEXT("MapControl"));

	/**
	 * Makes a new enum control from a single value of the given enum.
	 *
	 * @param Object The Control Object.
	 * @param Enum The enum whose values make up the options. Must match the enum given during Specify.
	 * @param EnumValue The chosen value of the enum.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3))
	static UE_API FAnimGenControlObjectElement MakeEnumControl(UPARAM(ref) FAnimGenControlObject& Object, const UEnum* Enum, const uint8 EnumValue, const FName Tag = TEXT("EnumControl"));

	/**
	 * Makes a new bitmask control from a bitmask of the given enum, where bit N corresponds to the Nth value of the enum.
	 *
	 * @param Object The Control Object.
	 * @param Enum The enum whose values make up the options. Must have at most 32 values, and match the enum given during Specify.
	 * @param BitmaskValue The bitmask of chosen values.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3))
	static UE_API FAnimGenControlObjectElement MakeBitmaskControl(UPARAM(ref) FAnimGenControlObject& Object, const UEnum* Enum, const int32 BitmaskValue, const FName Tag = TEXT("BitmaskControl"));

	/**
	 * Makes a new optional control which is either null or holds the given control, depending on Option.
	 *
	 * @param Object The Control Object.
	 * @param Element The control to use when Option is Valid. Ignored when Option is Null.
	 * @param Option Whether this control is absent (Null) or present (Valid) on this frame.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3))
	static UE_API FAnimGenControlObjectElement MakeOptionalControl(UPARAM(ref) FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const EAnimGenOptionalControl Option, const FName Tag = TEXT("OptionalControl"));

	/**
	 * Makes a new optional control which is null, i.e. the control is absent on this frame.
	 *
	 * @param Object The Control Object.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 1))
	static UE_API FAnimGenControlObjectElement MakeOptionalNullControl(UPARAM(ref) FAnimGenControlObject& Object, const FName Tag = TEXT("OptionalControl"));

	/**
	 * Makes a new optional control which is valid, i.e. the control is present on this frame and holds the given control.
	 *
	 * @param Object The Control Object.
	 * @param Element The control which is present.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlObjectElement MakeOptionalValidControl(UPARAM(ref) FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("OptionalControl"));

	/**
	 * Makes a new optional control which is valid when the given condition is true and null when it is false.
	 *
	 * @param Object The Control Object.
	 * @param Element The control to use when the condition is true. Note that this is evaluated either way, so use
	 *				  MakeOptionalControlOnConditionWithFunction when making it is expensive or only valid when the condition holds.
	 * @param bCondition Whether the control is present on this frame.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3))
	static UE_API FAnimGenControlObjectElement MakeOptionalControlOnCondition(UPARAM(ref) FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const bool bCondition, const FName Tag = TEXT("OptionalControl"));

	/**
	 * Makes a new optional control which is valid when the given condition is true and null when it is false, only
	 * making the sub-control when the condition holds.
	 *
	 * @param Object The Control Object.
	 * @param ElementFunction Function used to make the sub-control. Only called when bCondition is true.
	 * @param bCondition Whether the control is present on this frame.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	static UE_API FAnimGenControlObjectElement MakeOptionalControlOnConditionWithFunction(FAnimGenControlObject& Object, TFunctionRef<FAnimGenControlObjectElement(FAnimGenControlObject&)> ElementFunction, const bool bCondition, const FName Tag = TEXT("OptionalControl"));

	/**
	 * Makes a new either control holding the given control as whichever of the two options is indicated.
	 *
	 * @param Object The Control Object.
	 * @param Element The control which is present.
	 * @param Either Which of the two options the given control is.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3))
	static UE_API FAnimGenControlObjectElement MakeEitherControl(UPARAM(ref) FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const EAnimGenEitherControl Either, const FName Tag = TEXT("EitherControl"));

	/**
	 * Makes a new either control holding the given control as option A.
	 *
	 * @param Object The Control Object.
	 * @param A The control which is present.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2, DisplayName = "Make Either A Control"))
	static UE_API FAnimGenControlObjectElement MakeEitherAControl(UPARAM(ref) FAnimGenControlObject& Object, const FAnimGenControlObjectElement A, const FName Tag = TEXT("EitherControl"));

	/**
	 * Makes a new either control holding the given control as option B.
	 *
	 * @param Object The Control Object.
	 * @param B The control which is present.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2, DisplayName = "Make Either B Control"))
	static UE_API FAnimGenControlObjectElement MakeEitherBControl(UPARAM(ref) FAnimGenControlObject& Object, const FAnimGenControlObjectElement B, const FName Tag = TEXT("EitherControl"));

	/**
	 * Makes a new encoding control wrapping the given control. The encoding itself is done by the network, so this
	 * just marks the sub-control as being one which is encoded.
	 *
	 * @param Object The Control Object.
	 * @param Element The control being encoded.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlObjectElement MakeEncodingControl(UPARAM(ref) FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("EncodingControl"));

	/**
	 * Makes a new bool control.
	 *
	 * @param Object The Control Object.
	 * @param bValue The value of the control.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlObjectElement MakeBoolControl(UPARAM(ref) FAnimGenControlObject& Object, const bool bValue, const FName Tag = TEXT("BoolControl"));

	/**
	 * Makes a new float control.
	 *
	 * @param Object The Control Object.
	 * @param Value The value of the control.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlObjectElement MakeFloatControl(UPARAM(ref) FAnimGenControlObject& Object, const float Value, const FName Tag = TEXT("FloatControl"));

	/**
	 * Makes a new location control, storing the location in the space of the given relative transform.
	 *
	 * @param Object The Control Object.
	 * @param Location The location, in world space.
	 * @param RelativeTransform The transform the location is made relative to, usually the character's root transform.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3, AutoCreateRefTerm = "RelativeTransform"))
	static UE_API FAnimGenControlObjectElement MakeLocationControl(UPARAM(ref) FAnimGenControlObject& Object, const FVector Location, const FTransform& RelativeTransform = FTransform(), const FName Tag = TEXT("LocationControl"));

	/**
	 * Makes a new rotation control, storing the rotation relative to the given rotation.
	 *
	 * @param Object The Control Object.
	 * @param Rotation The rotation, in world space.
	 * @param RelativeRotation The rotation the given rotation is made relative to, usually the character's root rotation.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3))
	static UE_API FAnimGenControlObjectElement MakeRotationControl(UPARAM(ref) FAnimGenControlObject& Object, const FRotator Rotation, const FRotator RelativeRotation = FRotator::ZeroRotator, const FName Tag = TEXT("RotationControl"));

	/**
	 * Makes a new rotation control from quaternions. See MakeRotationControl.
	 *
	 * @param Object The Control Object.
	 * @param Rotation The rotation, in world space.
	 * @param RelativeRotation The rotation the given rotation is made relative to, usually the character's root rotation.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3))
	static UE_API FAnimGenControlObjectElement MakeRotationControlFromQuat(UPARAM(ref) FAnimGenControlObject& Object, const FQuat Rotation, const FQuat RelativeRotation, const FName Tag = TEXT("RotationControl"));

	/**
	 * Makes a new scale control, storing the scale relative to the given scale.
	 *
	 * @param Object The Control Object.
	 * @param Scale The scale.
	 * @param RelativeScale The scale the given scale is made relative to.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3))
	static UE_API FAnimGenControlObjectElement MakeScaleControl(UPARAM(ref) FAnimGenControlObject& Object, const FVector Scale, const FVector RelativeScale = FVector(1, 1, 1), const FName Tag = TEXT("ScaleControl"));

	/**
	 * Makes a new transform control, storing the transform in the space of the given relative transform.
	 *
	 * @param Object The Control Object.
	 * @param Transform The transform, in world space.
	 * @param RelativeTransform The transform the given transform is made relative to, usually the character's root transform.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3, AutoCreateRefTerm = "RelativeTransform"))
	static UE_API FAnimGenControlObjectElement MakeTransformControl(UPARAM(ref) FAnimGenControlObject& Object, const FTransform Transform, const FTransform& RelativeTransform = FTransform(), const FName Tag = TEXT("TransformControl"));

	/**
	 * Makes a new angle control from an angle in degrees, storing the shortest delta from the given relative angle.
	 *
	 * @param Object The Control Object.
	 * @param Angle The angle, in degrees.
	 * @param RelativeAngle The angle the given angle is made relative to, in degrees.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3))
	static UE_API FAnimGenControlObjectElement MakeAngleControl(UPARAM(ref) FAnimGenControlObject& Object, const float Angle, const float RelativeAngle = 0.0f, const FName Tag = TEXT("AngleControl"));

	/**
	 * Makes a new angle control from an angle in radians. See MakeAngleControl.
	 *
	 * @param Object The Control Object.
	 * @param Angle The angle, in radians.
	 * @param RelativeAngle The angle the given angle is made relative to, in radians.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3))
	static UE_API FAnimGenControlObjectElement MakeAngleControlRadians(UPARAM(ref) FAnimGenControlObject& Object, const float Angle, const float RelativeAngle = 0.0f, const FName Tag = TEXT("AngleControl"));

	/**
	 * Makes a new linear velocity control, storing the velocity in the space of the given relative transform.
	 *
	 * @param Object The Control Object.
	 * @param LinearVelocity The linear velocity, in world space.
	 * @param RelativeTransform The transform the velocity is made relative to, usually the character's root transform.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3, AutoCreateRefTerm = "RelativeTransform"))
	static UE_API FAnimGenControlObjectElement MakeLinearVelocityControl(UPARAM(ref) FAnimGenControlObject& Object, const FVector LinearVelocity, const FTransform& RelativeTransform = FTransform(), const FName Tag = TEXT("LinearVelocityControl"));

	/**
	 * Makes a new angular velocity control, storing the velocity in the space of the given relative transform.
	 *
	 * @param Object The Control Object.
	 * @param AngularVelocity The angular velocity, in world space.
	 * @param RelativeTransform The transform the velocity is made relative to, usually the character's root transform.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3, AutoCreateRefTerm = "RelativeTransform"))
	static UE_API FAnimGenControlObjectElement MakeAngularVelocityControl(UPARAM(ref) FAnimGenControlObject& Object, const FVector AngularVelocity, const FTransform& RelativeTransform = FTransform(), const FName Tag = TEXT("AngularVelocityControl"));

	/**
	 * Makes a new direction control, storing the direction in the space of the given relative transform. The direction
	 * is normalized, falling back to the forward vector when it is too small to normalize.
	 *
	 * @param Object The Control Object.
	 * @param Direction The direction, in world space.
	 * @param RelativeTransform The transform the direction is made relative to, usually the character's root transform.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3, AutoCreateRefTerm = "RelativeTransform"))
	static UE_API FAnimGenControlObjectElement MakeDirectionControl(UPARAM(ref) FAnimGenControlObject& Object, const FVector Direction, const FTransform& RelativeTransform = FTransform(), const FName Tag = TEXT("DirectionControl"));

	/**
	 * Makes a new time control, storing the time relative to the given time.
	 *
	 * @param Object The Control Object.
	 * @param Time The time, in seconds.
	 * @param RelativeTime The time the given time is made relative to, in seconds.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3))
	static UE_API FAnimGenControlObjectElement MakeTimeControl(UPARAM(ref) FAnimGenControlObject& Object, const float Time, const float RelativeTime = 0.0f, const FName Tag = TEXT("TimeControl"));


	/**
	 * Makes a new static array control of locations, each stored in the space of the given relative transform.
	 *
	 * @param Object The Control Object.
	 * @param Locations The locations, in world space. Must match the number given during Specify.
	 * @param RelativeTransform The transform the locations are made relative to, usually the character's root transform.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3, AutoCreateRefTerm = "RelativeTransform"))
	static UE_API FAnimGenControlObjectElement MakeLocationsStaticArrayControl(UPARAM(ref) FAnimGenControlObject& Object, const TArray<FVector>& Locations, const FTransform& RelativeTransform = FTransform(), const FName Tag = TEXT("LocationsStaticArrayControl"));

	/** Array view version of MakeLocationsStaticArrayControl. */
	static UE_API FAnimGenControlObjectElement MakeLocationsStaticArrayControlFromArrayView(UPARAM(ref) FAnimGenControlObject& Object, const TArrayView<const FVector> Locations, const FTransform& RelativeTransform = FTransform(), const FName Tag = TEXT("LocationsStaticArrayControl"));

	/**
	 * Makes a new static array control of linear velocities, each stored in the space of the given relative transform.
	 *
	 * @param Object The Control Object.
	 * @param LinearVelocities The linear velocities, in world space. Must match the number given during Specify.
	 * @param RelativeTransform The transform the velocities are made relative to, usually the character's root transform.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3, AutoCreateRefTerm = "RelativeTransform"))
	static UE_API FAnimGenControlObjectElement MakeLinearVelocitiesStaticArrayControl(UPARAM(ref) FAnimGenControlObject& Object, const TArray<FVector>& LinearVelocities, const FTransform& RelativeTransform = FTransform(), const FName Tag = TEXT("LinearVelocitiesStaticArrayControl"));

	/** Array view version of MakeLinearVelocitiesStaticArrayControl. */
	static UE_API FAnimGenControlObjectElement MakeLinearVelocitiesStaticArrayControlFromArrayView(UPARAM(ref) FAnimGenControlObject& Object, const TArrayView<const FVector> LinearVelocities, const FTransform& RelativeTransform = FTransform(), const FName Tag = TEXT("LinearVelocitiesStaticArrayControl"));

	/**
	 * Makes a new static array control of directions, each stored in the space of the given relative transform.
	 *
	 * @param Object The Control Object.
	 * @param Directions The directions, in world space. Must match the number given during Specify.
	 * @param RelativeTransform The transform the directions are made relative to, usually the character's root transform.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3, AutoCreateRefTerm = "RelativeTransform"))
	static UE_API FAnimGenControlObjectElement MakeDirectionsStaticArrayControl(UPARAM(ref) FAnimGenControlObject& Object, const TArray<FVector>& Directions, const FTransform& RelativeTransform = FTransform(), const FName Tag = TEXT("DirectionsStaticArrayControl"));

	/** Array view version of MakeDirectionsStaticArrayControl. */
	static UE_API FAnimGenControlObjectElement MakeDirectionsStaticArrayControlFromArrayView(UPARAM(ref) FAnimGenControlObject& Object, const TArrayView<const FVector> Directions, const FTransform& RelativeTransform = FTransform(), const FName Tag = TEXT("DirectionsStaticArrayControl"));

	/**
	 * Makes a new pose control from the locations and linear velocities of a set of bones.
	 *
	 * @param Object The Control Object.
	 * @param Locations The bone locations, in world space. Must match the bone number given during Specify.
	 * @param LinearVelocities The bone linear velocities, in world space. Must match Locations in size.
	 * @param RelativeTransform The transform the pose is made relative to, usually the character's root transform.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3, AutoCreateRefTerm = "RelativeTransform"))
	static UE_API FAnimGenControlObjectElement MakePoseControl(UPARAM(ref) FAnimGenControlObject& Object, const TArray<FVector>& Locations, const TArray<FVector>& LinearVelocities, const FTransform& RelativeTransform = FTransform(), const FName Tag = TEXT("PoseControl"));

	/** Array view version of MakePoseControl. */
	static UE_API FAnimGenControlObjectElement MakePoseControlFromArrayViews(UPARAM(ref) FAnimGenControlObject& Object, const TArrayView<const FVector> Locations, const TArrayView<const FVector> LinearVelocities, const FTransform& RelativeTransform = FTransform(), const FName Tag = TEXT("PoseControl"));

	/**
	 * Makes a new pose control from the given bones of a pose state, taken relative to that pose state's root transform.
	 *
	 * @param Object The Control Object.
	 * @param PoseState The pose state to take the bone locations and linear velocities from.
	 * @param BoneIndices The indices of the bones to use. Must match the bone number given during Specify.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3, AutoCreateRefTerm = "RelativeTransform"))
	static UE_API FAnimGenControlObjectElement MakePoseControlFromPoseState(UPARAM(ref) FAnimGenControlObject& Object, const FAnimDatabasePoseState& PoseState, const TArray<int32>& BoneIndices, const FName Tag = TEXT("PoseControl"));

	/** Array view version of MakePoseControlFromPoseState. */
	static UE_API FAnimGenControlObjectElement MakePoseControlFromPoseStateArrayViews(UPARAM(ref) FAnimGenControlObject& Object, const FAnimDatabasePoseState& PoseState, const TArrayView<const int32> BoneIndices, const FName Tag = TEXT("PoseControl"));

	/**
	 * Makes a new trajectory control from the locations and directions of the trajectory samples.
	 *
	 * @param Object The Control Object.
	 * @param Locations The sample locations, in world space. Must match the sample number given during Specify.
	 * @param Directions The sample directions, in world space. Must match Locations in size.
	 * @param RelativeTransform The transform the trajectory is made relative to, usually the character's root transform.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 4, AutoCreateRefTerm = "RelativeTransform"))
	static UE_API FAnimGenControlObjectElement MakeTrajectoryControl(UPARAM(ref) FAnimGenControlObject& Object, const TArray<FVector>& Locations, const TArray<FVector>& Directions, const FTransform& RelativeTransform = FTransform(), const FName Tag = TEXT("TrajectoryControl"));

	/** Array view version of MakeTrajectoryControl. */
	static UE_API FAnimGenControlObjectElement MakeTrajectoryControlFromArrayViews(UPARAM(ref) FAnimGenControlObject& Object, const TArrayView<const FVector> Locations, const TArrayView<const FVector> Directions, const FTransform& RelativeTransform = FTransform(), const FName Tag = TEXT("TrajectoryControl"));

	/**
	 * Makes a new location trajectory control from the locations of the trajectory samples.
	 *
	 * @param Object The Control Object.
	 * @param Locations The sample locations, in world space. Must match the sample number given during Specify.
	 * @param RelativeTransform The transform the trajectory is made relative to, usually the character's root transform.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3, AutoCreateRefTerm = "RelativeTransform"))
	static UE_API FAnimGenControlObjectElement MakeLocationTrajectoryControl(UPARAM(ref) FAnimGenControlObject& Object, const TArray<FVector>& Locations, const FTransform& RelativeTransform = FTransform(), const FName Tag = TEXT("LocationTrajectoryControl"));

	/** Array view version of MakeLocationTrajectoryControl. */
	static UE_API FAnimGenControlObjectElement MakeLocationTrajectoryControlFromArrayViews(UPARAM(ref) FAnimGenControlObject& Object, const TArrayView<const FVector> Locations, const FTransform& RelativeTransform = FTransform(), const FName Tag = TEXT("LocationTrajectoryControl"));

	/**
	 * Makes a new trajectory control by sampling a transform trajectory at evenly spaced times over the given range.
	 *
	 * @param Object The Control Object.
	 * @param TransformTrajectory The trajectory to sample.
	 * @param RelativeTransform The transform the trajectory is made relative to, usually the character's root transform.
	 * @param SampleNum The number of samples to take. Must match the sample number given during Specify.
	 * @param FutureTime How far into the future to sample, in seconds.
	 * @param PastTime How far into the past to sample, in seconds.
	 * @param ForwardVector The local direction of each sample's facing used as its direction.
	 * @param bExtrapolate If sample times beyond the ends of the trajectory should be extrapolated rather than clamped to the nearest end.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 6, AutoCreateRefTerm = "RelativeTransform"))
	static UE_API FAnimGenControlObjectElement MakeTrajectoryControlFromTransformTrajectory(UPARAM(ref) FAnimGenControlObject& Object, const FTransformTrajectory& TransformTrajectory, const FTransform& RelativeTransform = FTransform(), const int32 SampleNum = 4, const float FutureTime = 1.0f, const float PastTime = 0.0f, const FVector ForwardVector = FVector(0,1,0), const bool bExtrapolate = false, const FName Tag = TEXT("TrajectoryControl"));

	/**
	 * Makes a new location trajectory control by sampling a transform trajectory at evenly spaced times over the given range.
	 *
	 * @param Object The Control Object.
	 * @param TransformTrajectory The trajectory to sample.
	 * @param RelativeTransform The transform the trajectory is made relative to, usually the character's root transform.
	 * @param SampleNum The number of samples to take. Must match the sample number given during Specify.
	 * @param FutureTime How far into the future to sample, in seconds.
	 * @param PastTime How far into the past to sample, in seconds.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 5, AutoCreateRefTerm = "RelativeTransform"))
	static UE_API FAnimGenControlObjectElement MakeLocationTrajectoryControlFromTransformTrajectory(UPARAM(ref) FAnimGenControlObject& Object, const FTransformTrajectory& TransformTrajectory, const FTransform& RelativeTransform = FTransform(), const int32 SampleNum = 4, const float FutureTime = 1.0f, const float PastTime = 0.0f, const FName Tag = TEXT("LocationTrajectoryControl"));

	/**
	 * Makes a new event control from the time until an upcoming event. Times far from the event, and times where the
	 * event is not known about at all, both encode to values which the model can distinguish from an imminent event.
	 *
	 * @param Object The Control Object.
	 * @param bTimeUntilEventKnown When false, the control encodes that there is no known upcoming event and TimeUntilEvent is ignored.
	 * @param TimeUntilEvent The time until the event, in seconds. Negative when the event has already happened.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3))
	static UE_API FAnimGenControlObjectElement MakeEventControl(UPARAM(ref) FAnimGenControlObject& Object, const bool bTimeUntilEventKnown, const float TimeUntilEvent, const FName Tag = TEXT("EventControl"));

	/**
	 * Makes a new event control from an event frame attribute of a pose state. See MakeEventControl.
	 *
	 * @param Object The Control Object.
	 * @param PoseState The pose state to take the event timing from.
	 * @param FrameAttributeIndex The index of the pose state's frame attribute holding the event.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Specify.
	 * @return The newly created control object element.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3))
	static UE_API FAnimGenControlObjectElement MakeEventControlFromPoseState(UPARAM(ref) FAnimGenControlObject& Object, const FAnimDatabasePoseState& PoseState, const int32 FrameAttributeIndex, const FName Tag = TEXT("EventControl"));

public:

	/**
	 * Checks that the given control is a null control. Since a null control carries no data there is nothing to read,
	 * so this is only useful for validation.
	 *
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 2, ReturnDisplayName = "Success"))
	static UE_API bool GetNullControl(const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("NullControl"));

	/**
	 * Gets the number of values in a continuous control. Useful for sizing the output before calling
	 * GetContinuousControlToArrayView.
	 *
	 * @param OutNum Set to the number of values in the control.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 3, ReturnDisplayName = "Success"))
	static UE_API bool GetContinuousControlNum(int32& OutNum, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("ContinuousControl"));

	/**
	 * Gets the values of a continuous control.
	 *
	 * @param OutValues Set to the values of the control.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 3, ReturnDisplayName = "Success"))
	static UE_API bool GetContinuousControl(TArray<float>& OutValues, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("ContinuousControl"));

	/** Array view version of GetContinuousControl. The output must already be sized to match GetContinuousControlNum. */
	static UE_API bool GetContinuousControlToArrayView(TArrayView<float> OutValues, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("ContinuousControl"));

	/**
	 * Gets the chosen option of a named exclusive discrete control.
	 *
	 * @param OutElement Set to the name of the chosen option.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 3, ReturnDisplayName = "Success"))
	static UE_API bool GetNamedExclusiveDiscreteControl(FName& OutElement, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("NamedExclusiveDiscreteControl"));

	/**
	 * Gets the number of chosen options in a named inclusive discrete control. Useful for sizing the output before
	 * calling GetNamedInclusiveDiscreteControlToArrayView.
	 *
	 * @param OutNum Set to the number of chosen options.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 3, ReturnDisplayName = "Success"))
	static UE_API bool GetNamedInclusiveDiscreteControlNum(int32& OutNum, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("NamedInclusiveDiscreteControl"));

	/**
	 * Gets the chosen options of a named inclusive discrete control.
	 *
	 * @param OutElements Set to the names of the chosen options.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 3, ReturnDisplayName = "Success"))
	static UE_API bool GetNamedInclusiveDiscreteControl(TArray<FName>& OutElements, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("NamedInclusiveDiscreteControl"));

	/** Array view version of GetNamedInclusiveDiscreteControl. The output must already be sized to match GetNamedInclusiveDiscreteControlNum. */
	static UE_API bool GetNamedInclusiveDiscreteControlToArrayView(TArrayView<FName> OutElements, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("NamedInclusiveDiscreteControl"));

	/**
	 * Gets the chosen index of an exclusive discrete control.
	 *
	 * @param OutIndex Set to the chosen index.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 3, ReturnDisplayName = "Success"))
	static UE_API bool GetExclusiveDiscreteControl(int32& OutIndex, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("ExclusiveDiscreteControl"));

	/**
	 * Gets the number of chosen indices in an inclusive discrete control. Useful for sizing the output before calling
	 * GetInclusiveDiscreteControlToArrayView.
	 *
	 * @param OutNum Set to the number of chosen indices.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 3, ReturnDisplayName = "Success"))
	static UE_API bool GetInclusiveDiscreteControlNum(int32& OutNum, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("InclusiveDiscreteControl"));

	/**
	 * Gets the chosen indices of an inclusive discrete control.
	 *
	 * @param OutIndices Set to the chosen indices.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 3, ReturnDisplayName = "Success"))
	static UE_API bool GetInclusiveDiscreteControl(TArray<int32>& OutIndices, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("InclusiveDiscreteControl"));

	/** Array view version of GetInclusiveDiscreteControl. The output must already be sized to match GetInclusiveDiscreteControlNum. */
	static UE_API bool GetInclusiveDiscreteControlToArrayView(TArrayView<int32> OutIndices, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("InclusiveDiscreteControl"));

	/**
	 * Gets the count stored in a count control, un-normalizing it by the given maximum count.
	 *
	 * @param OutNum Set to the count, or -1 when the control could not be read.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param MaxNum The maximum count. Must match what was given during Make.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 3, ReturnDisplayName = "Success"))
	static UE_API bool GetCountControl(int32& OutNum, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const int32 MaxNum, const FName Tag = TEXT("CountControl"));

	/**
	 * Gets the number of sub-controls in a struct control. Useful for sizing the outputs before calling
	 * GetStructControlToArrayViews.
	 *
	 * @param OutNum Set to the number of sub-controls.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 3, ReturnDisplayName = "Success"))
	static UE_API bool GetStructControlNum(int32& OutNum, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("StructControl"));

	/**
	 * Gets the named sub-controls of a struct control.
	 *
	 * @param OutElements Set to the named sub-controls.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 3, ReturnDisplayName = "Success"))
	static UE_API bool GetStructControl(TMap<FName, FAnimGenControlObjectElement>& OutElements, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("StructControl"));

	/**
	 * Gets the sub-controls of a struct control as parallel arrays of names and sub-controls.
	 *
	 * @param OutElementNames Set to the names of the sub-controls.
	 * @param OutElements Set to the sub-controls.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 4, ReturnDisplayName = "Success"))
	static UE_API bool GetStructControlToArrays(TArray<FName>& OutElementNames, TArray<FAnimGenControlObjectElement>& OutElements, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("StructControl"));

	/** Array view version of GetStructControlToArrays. The outputs must already be sized to match GetStructControlNum. */
	static UE_API bool GetStructControlToArrayViews(TArrayView<FName> OutElementNames, TArrayView<FAnimGenControlObjectElement> OutElements, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("StructControl"));

	/**
	 * Gets a single named sub-control of a struct control.
	 *
	 * @param OutElement Set to the sub-control with the given name.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param ElementName The name of the sub-control to get. Must be one of the names given during Make.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 4, ReturnDisplayName = "Success"))
	static UE_API bool GetStructControlElement(FAnimGenControlObjectElement& OutElement, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName ElementName, const FName Tag = TEXT("StructControl"));

	/**
	 * Gets the single sub-control which is present in an exclusive union control, along with its name.
	 *
	 * @param OutElementName Set to the name of the sub-control which is present.
	 * @param OutElement Set to the sub-control which is present.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 4, ReturnDisplayName = "Success"))
	static UE_API bool GetExclusiveUnionControl(FName& OutElementName, FAnimGenControlObjectElement& OutElement, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("ExclusiveUnionControl"));

	/**
	 * Gets the number of sub-controls present in an inclusive union control. Useful for sizing the outputs before
	 * calling GetInclusiveUnionControlToArrayViews.
	 *
	 * @param OutNum Set to the number of sub-controls which are present.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 3, ReturnDisplayName = "Success"))
	static UE_API bool GetInclusiveUnionControlNum(int32& OutNum, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("InclusiveUnionControl"));

	/**
	 * Gets the sub-controls which are present in an inclusive union control.
	 *
	 * @param OutElements Set to the named sub-controls which are present.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 3, ReturnDisplayName = "Success"))
	static UE_API bool GetInclusiveUnionControl(TMap<FName, FAnimGenControlObjectElement>& OutElements, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("InclusiveUnionControl"));

	/**
	 * Gets the sub-controls which are present in an inclusive union control as parallel arrays of names and sub-controls.
	 *
	 * @param OutElementNames Set to the names of the sub-controls which are present.
	 * @param OutElements Set to the sub-controls which are present.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 4, ReturnDisplayName = "Success"))
	static UE_API bool GetInclusiveUnionControlToArrays(TArray<FName>& OutElementNames, TArray<FAnimGenControlObjectElement>& OutElements, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("InclusiveUnionControl"));

	/** Array view version of GetInclusiveUnionControlToArrays. The outputs must already be sized to match GetInclusiveUnionControlNum. */
	static UE_API bool GetInclusiveUnionControlToArrayViews(TArrayView<FName> OutElementNames, TArrayView<FAnimGenControlObjectElement> OutElements, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("InclusiveUnionControl"));

	/**
	 * Looks for a particular named sub-control in an inclusive union control. A sub-control not being present is not an
	 * error, so the return value and bFound are distinct: the former says whether the union could be read at all, and
	 * the latter whether that name was among the sub-controls present.
	 *
	 * @param OutElement Set to the sub-control with the given name, when it is present.
	 * @param bFound Set to true when a sub-control with the given name is present.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param ElementName The name of the sub-control to look for.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 5, ReturnDisplayName = "Success"))
	static UE_API bool FindInclusiveUnionControlElement(FAnimGenControlObjectElement& OutElement, bool& bFound, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName ElementName, const FName Tag = TEXT("InclusiveUnionControl"));

	/**
	 * Blueprint-friendly version of FindInclusiveUnionControlElement which branches on whether the named sub-control is
	 * present rather than returning it as a bool.
	 *
	 * @param OutElement Set to the sub-control with the given name, when it is present.
	 * @param bFound Expanded into execution pins, taken when a sub-control with the given name is present.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param ElementName The name of the sub-control to look for.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 5, ExpandBoolAsExecs = "bFound", ReturnDisplayName = "Success"))
	static UE_API bool SwitchOnHasInclusiveUnionControlElement(FAnimGenControlObjectElement& OutElement, bool& bFound, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName ElementName, const FName Tag = TEXT("InclusiveUnionControl"));

	/**
	 * Gets the number of entries in a static array control. Useful for sizing the output before calling
	 * GetStaticArrayControlToArrayView.
	 *
	 * @param OutNum Set to the number of entries.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 3, ReturnDisplayName = "Success"))
	static UE_API bool GetStaticArrayControlNum(int32& OutNum, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("StaticArrayControl"));

	/**
	 * Gets the entries of a static array control, in order.
	 *
	 * @param OutElements Set to the entries of the array.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 3, ReturnDisplayName = "Success"))
	static UE_API bool GetStaticArrayControl(TArray<FAnimGenControlObjectElement>& OutElements, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("StaticArrayControl"));

	/** Array view version of GetStaticArrayControl. The output must already be sized to match GetStaticArrayControlNum. */
	static UE_API bool GetStaticArrayControlToArrayView(TArrayView<FAnimGenControlObjectElement> OutElements, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("StaticArrayControl"));

	/**
	 * Gets the number of entries in a set control. Useful for sizing the output before calling GetSetControlToArrayView.
	 *
	 * @param OutNum Set to the number of entries.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 3, ReturnDisplayName = "Success"))
	static UE_API bool GetSetControlNum(int32& OutNum, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("SetControl"));

	/**
	 * Gets the entries of a set control.
	 *
	 * @param OutElements Set to the entries of the set.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 3, ReturnDisplayName = "Success"))
	static UE_API bool GetSetControl(TSet<FAnimGenControlObjectElement>& OutElements, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("SetControl"));

	/**
	 * Gets the entries of a set control as an array. Since the control is a set the order of the array is arbitrary.
	 *
	 * @param OutElements Set to the entries of the set.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 3, ReturnDisplayName = "Success"))
	static UE_API bool GetSetControlToArray(TArray<FAnimGenControlObjectElement>& OutElements, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("SetControl"));

	/** Array view version of GetSetControlToArray. The output must already be sized to match GetSetControlNum. */
	static UE_API bool GetSetControlToArrayView(TArrayView<FAnimGenControlObjectElement> OutElements, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("SetControl"));

	/**
	 * Gets the number of values set in a named sparse control. Useful for sizing the outputs before calling
	 * GetNamedSparseControlToArrayView.
	 *
	 * @param OutNum Set to the number of values which are set.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 3, ReturnDisplayName = "Success"))
	static UE_API bool GetNamedSparseControlNum(int32& OutNum, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("NamedSparseControl"));

	/**
	 * Gets the names and values which are set in a named sparse control.
	 *
	 * @param OutElements Set to the names of the values which are set.
	 * @param OutElementValues Set to the values of those names.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 3, ReturnDisplayName = "Success"))
	static UE_API bool GetNamedSparseControl(TArray<FName>& OutElements, TArray<float>& OutElementValues, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("NamedSparseControl"));

	/** Array view version of GetNamedSparseControl. The outputs must already be sized to match GetNamedSparseControlNum. */
	static UE_API bool GetNamedSparseControlToArrayView(TArrayView<FName> OutElements, TArrayView<float> OutElementValues, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("NamedSparseControl"));

	/**
	 * Gets the number of values set in a sparse control. Useful for sizing the outputs before calling
	 * GetSparseControlToArrayView.
	 *
	 * @param OutNum Set to the number of values which are set.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 3, ReturnDisplayName = "Success"))
	static UE_API bool GetSparseControlNum(int32& OutNum, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("SparseControl"));

	/**
	 * Gets the indices and values which are set in a sparse control.
	 *
	 * @param OutIndices Set to the indices of the values which are set.
	 * @param OutValues Set to the values at those indices.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 3, ReturnDisplayName = "Success"))
	static UE_API bool GetSparseControl(TArray<int32>& OutIndices, TArray<float>& OutValues, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("SparseControl"));

	/** Array view version of GetSparseControl. The outputs must already be sized to match GetSparseControlNum. */
	static UE_API bool GetSparseControlToArrayView(TArrayView<int32> OutIndices, TArrayView<float> OutValues, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("SparseControl"));

	/**
	 * Gets the key and value sub-controls of a pair control.
	 *
	 * @param OutKey Set to the key sub-control.
	 * @param OutValue Set to the value sub-control.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 4, ReturnDisplayName = "Success"))
	static UE_API bool GetPairControl(FAnimGenControlObjectElement& OutKey, FAnimGenControlObjectElement& OutValue, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("PairControl"));

	/**
	 * Gets the number of entries in an array control. Useful for sizing the output before calling
	 * GetArrayControlToArrayView.
	 *
	 * @param OutNum Set to the number of entries.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 3, ReturnDisplayName = "Success"))
	static UE_API bool GetArrayControlNum(int32& OutNum, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("ArrayControl"));

	/**
	 * Gets the entries of an array control, put back into order using the Count control each entry is paired with.
	 *
	 * @param OutElements Set to the entries of the array, in order.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param MaxNum The maximum number of entries. Must match what was given during Make, since it is what the entry indices were normalized by.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 3, ReturnDisplayName = "Success"))
	static UE_API bool GetArrayControl(TArray<FAnimGenControlObjectElement>& OutElements, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const int32 MaxNum, const FName Tag = TEXT("ArrayControl"));

	/** Array view version of GetArrayControl. The output must already be sized to match GetArrayControlNum. */
	static UE_API bool GetArrayControlToArrayView(TArrayView<FAnimGenControlObjectElement> OutElements, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const int32 MaxNum, const FName Tag = TEXT("ArrayControl"));

	/**
	 * Gets the number of key-value pairs in a map control. Useful for sizing the outputs before calling
	 * GetMapControlToArrayViews.
	 *
	 * @param OutNum Set to the number of pairs.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 3, ReturnDisplayName = "Success"))
	static UE_API bool GetMapControlNum(int32& OutNum, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("MapControl"));

	/**
	 * Gets the key-value pairs of a map control.
	 *
	 * @param OutElements Set to the key-value pairs of the map.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 3, ReturnDisplayName = "Success"))
	static UE_API bool GetMapControl(TMap<FAnimGenControlObjectElement, FAnimGenControlObjectElement>& OutElements, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("MapControl"));

	/**
	 * Gets the key-value pairs of a map control as parallel arrays of keys and values.
	 *
	 * @param OutKeys Set to the keys of the map.
	 * @param OutValues Set to the values of the map, matching OutKeys by index.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 4, ReturnDisplayName = "Success"))
	static UE_API bool GetMapControlToArrays(TArray<FAnimGenControlObjectElement>& OutKeys, TArray<FAnimGenControlObjectElement>& OutValues, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("MapControl"));

	/** Array view version of GetMapControlToArrays. The outputs must already be sized to match GetMapControlNum. */
	static UE_API bool GetMapControlToArrayViews(TArrayView<FAnimGenControlObjectElement> OutKeys, TArrayView<FAnimGenControlObjectElement> OutValues, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("MapControl"));

	/**
	 * Gets the chosen value of an enum control.
	 *
	 * @param OutEnumValue Set to the chosen value of the enum.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Enum The enum whose values make up the options. Must match the enum given during Make.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 4, ReturnDisplayName = "Success"))
	static UE_API bool GetEnumControl(uint8& OutEnumValue, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const UEnum* Enum, const FName Tag = TEXT("EnumControl"));

	/**
	 * Gets the chosen values of a bitmask control as a bitmask, where bit N corresponds to the Nth value of the enum.
	 *
	 * @param OutBitmaskValue Set to the bitmask of chosen values.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Enum The enum whose values make up the options. Must match the enum given during Make.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 4, ReturnDisplayName = "Success"))
	static UE_API bool GetBitmaskControl(int32& OutBitmaskValue, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const UEnum* Enum, const FName Tag = TEXT("BitmaskControl"));

	/**
	 * Gets whether an optional control is null or valid, and the sub-control it holds when it is valid.
	 *
	 * @param OutOption Expanded into execution pins, taken depending on whether the control is null or valid.
	 * @param OutElement Set to the sub-control which is present, when the control is valid.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 4, ExpandEnumAsExecs = "OutOption", ReturnDisplayName = "Success"))
	static UE_API bool GetOptionalControl(EAnimGenOptionalControl& OutOption, FAnimGenControlObjectElement& OutElement, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("OptionalControl"));

	/**
	 * Gets which of the two options an either control holds, and the sub-control it holds.
	 *
	 * @param OutEither Expanded into execution pins, taken depending on whether the control holds option A or option B.
	 * @param OutElement Set to the sub-control which is present.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 3, ExpandEnumAsExecs = "OutEither", ReturnDisplayName = "Success"))
	static UE_API bool GetEitherControl(EAnimGenEitherControl& OutEither, FAnimGenControlObjectElement& OutElement, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("EitherControl"));

	/**
	 * Gets the sub-control wrapped by an encoding control.
	 *
	 * @param OutElement Set to the sub-control being encoded.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 3, ReturnDisplayName = "Success"))
	static UE_API bool GetEncodingControl(FAnimGenControlObjectElement& OutElement, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("EncodingControl"));

	/**
	 * Gets the value of a bool control.
	 *
	 * @param bOutValue Set to the value of the control.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 3, ReturnDisplayName = "Success"))
	static UE_API bool GetBoolControl(bool& bOutValue, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("BoolControl"));

	/**
	 * Gets the value of a float control.
	 *
	 * @param OutValue Set to the value of the control.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 3, ReturnDisplayName = "Success"))
	static UE_API bool GetFloatControl(float& OutValue, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("FloatControl"));

	/**
	 * Gets the location of a location control, transformed out of the space of the given relative transform.
	 *
	 * @param OutLocation Set to the location, in the space of RelativeTransform.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param RelativeTransform The transform the stored location is put back into. Pass the same transform used during Make to get a world space location.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 4, ReturnDisplayName = "Success", AutoCreateRefTerm = "RelativeTransform"))
	static UE_API bool GetLocationControl(FVector& OutLocation, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FTransform& RelativeTransform = FTransform(), const FName Tag = TEXT("LocationControl"));

	/**
	 * Gets the rotation of a rotation control, taken back out of the space of the given relative rotation.
	 *
	 * @param OutRotation Set to the rotation, in the space of RelativeRotation.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param RelativeRotation The rotation the stored rotation is put back into. Pass the same rotation used during Make to get a world space rotation.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 4, ReturnDisplayName = "Success"))
	static UE_API bool GetRotationControl(FRotator& OutRotation, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FRotator RelativeRotation = FRotator::ZeroRotator, const FName Tag = TEXT("RotationControl"));

	/**
	 * Gets the rotation of a rotation control as a quaternion. See GetRotationControl.
	 *
	 * @param OutRotation Set to the rotation, in the space of RelativeRotation.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param RelativeRotation The rotation the stored rotation is put back into. Pass the same rotation used during Make to get a world space rotation.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 4, ReturnDisplayName = "Success"))
	static UE_API bool GetRotationControlAsQuat(FQuat& OutRotation, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FQuat RelativeRotation, const FName Tag = TEXT("RotationControl"));

	/**
	 * Gets the scale of a scale control, taken back out of the space of the given relative scale.
	 *
	 * @param OutScale Set to the scale, relative to RelativeScale.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param RelativeScale The scale the stored scale is put back into. Pass the same scale used during Make to get the original scale.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 4, ReturnDisplayName = "Success"))
	static UE_API bool GetScaleControl(FVector& OutScale, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FVector RelativeScale = FVector(1, 1, 1), const FName Tag = TEXT("ScaleControl"));

	/**
	 * Gets the transform of a transform control, transformed out of the space of the given relative transform.
	 *
	 * @param OutTransform Set to the transform, in the space of RelativeTransform.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param RelativeTransform The transform the stored transform is put back into. Pass the same transform used during Make to get a world space transform.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 3, ReturnDisplayName = "Success", AutoCreateRefTerm = "RelativeTransform"))
	static UE_API bool GetTransformControl(FTransform& OutTransform, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FTransform& RelativeTransform = FTransform(), const FName Tag = TEXT("TransformControl"));

	/**
	 * Gets the angle of an angle control in degrees, taken back out of the space of the given relative angle.
	 *
	 * @param OutAngle Set to the angle in degrees, relative to RelativeAngle.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param RelativeAngle The angle the stored angle is put back into, in degrees. Pass the same angle used during Make to get the original angle.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 4, ReturnDisplayName = "Success"))
	static UE_API bool GetAngleControl(float& OutAngle, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const float RelativeAngle = 0.0f, const FName Tag = TEXT("AngleControl"));

	/**
	 * Gets the angle of an angle control in radians. See GetAngleControl.
	 *
	 * @param OutAngle Set to the angle in radians, relative to RelativeAngle.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param RelativeAngle The angle the stored angle is put back into, in radians.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 4, ReturnDisplayName = "Success"))
	static UE_API bool GetAngleControlRadians(float& OutAngle, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const float RelativeAngle = 0.0f, const FName Tag = TEXT("AngleControl"));

	/**
	 * Gets the velocity of a linear velocity control, transformed out of the space of the given relative transform.
	 *
	 * @param OutLinearVelocity Set to the linear velocity, in the space of RelativeTransform.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param RelativeTransform The transform the stored velocity is put back into. Pass the same transform used during Make to get a world space velocity.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 4, ReturnDisplayName = "Success", AutoCreateRefTerm = "RelativeTransform"))
	static UE_API bool GetLinearVelocityControl(FVector& OutLinearVelocity, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FTransform& RelativeTransform = FTransform(), const FName Tag = TEXT("LinearVelocityControl"));

	/**
	 * Gets the velocity of an angular velocity control, transformed out of the space of the given relative transform.
	 *
	 * @param OutAngularVelocity Set to the angular velocity, in the space of RelativeTransform.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param RelativeTransform The transform the stored velocity is put back into. Pass the same transform used during Make to get a world space velocity.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 4, ReturnDisplayName = "Success", AutoCreateRefTerm = "RelativeTransform"))
	static UE_API bool GetAngularVelocityControl(FVector& OutAngularVelocity, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FTransform& RelativeTransform = FTransform(), const FName Tag = TEXT("AngularVelocityControl"));

	/**
	 * Gets the direction of a direction control, transformed out of the space of the given relative transform.
	 *
	 * @param OutDirection Set to the normalized direction, in the space of RelativeTransform.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param RelativeTransform The transform the stored direction is put back into. Pass the same transform used during Make to get a world space direction.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 4, ReturnDisplayName = "Success", AutoCreateRefTerm = "RelativeTransform"))
	static UE_API bool GetDirectionControl(FVector& OutDirection, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FTransform& RelativeTransform = FTransform(), const FName Tag = TEXT("DirectionControl"));

	/**
	 * Gets the time of a time control, taken back out of the space of the given relative time.
	 *
	 * @param OutTime Set to the time in seconds, relative to RelativeTime.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param RelativeTime The time the stored time is put back into, in seconds. Pass the same time used during Make to get the original time.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 4, ReturnDisplayName = "Success"))
	static UE_API bool GetTimeControl(float& OutTime, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const float RelativeTime = 0.0f, const FName Tag = TEXT("TimeControl"));



	/**
	 * Gets the number of locations in a locations static array control. Useful for sizing the output before calling
	 * GetLocationsStaticArrayControlToArrayView.
	 *
	 * @param OutNum Set to the number of locations.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 4, ReturnDisplayName = "Success"))
	static UE_API bool GetLocationsStaticArrayControlNum(int32& OutNum, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("LocationsStaticArrayControl"));

	/**
	 * Gets the locations of a locations static array control, transformed out of the space of the given relative transform.
	 *
	 * @param OutLocations Set to the locations, in the space of RelativeTransform.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param RelativeTransform The transform the stored locations are put back into. Pass the same transform used during Make to get world space locations.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 4, ReturnDisplayName = "Success", AutoCreateRefTerm = "RelativeTransform"))
	static UE_API bool GetLocationsStaticArrayControl(TArray<FVector>& OutLocations, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FTransform& RelativeTransform = FTransform(), const FName Tag = TEXT("LocationsStaticArrayControl"));

	/** Array view version of GetLocationsStaticArrayControl. The output must already be sized to match GetLocationsStaticArrayControlNum. */
	static UE_API bool GetLocationsStaticArrayControlToArrayView(TArrayView<FVector> OutLocations, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FTransform& RelativeTransform = FTransform(), const FName Tag = TEXT("LocationsStaticArrayControl"));

	/**
	 * Gets the number of velocities in a linear velocities static array control. Useful for sizing the output before
	 * calling GetLinearVelocitiesStaticArrayControlToArrayView.
	 *
	 * @param OutNum Set to the number of linear velocities.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 4, ReturnDisplayName = "Success", AutoCreateRefTerm = "RelativeTransform"))
	static UE_API bool GetLinearVelocitiesStaticArrayControlNum(int32& OutNum, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("LinearVelocitiesStaticArrayControl"));

	/**
	 * Gets the velocities of a linear velocities static array control, transformed out of the space of the given
	 * relative transform.
	 *
	 * @param OutLinearVelocities Set to the linear velocities, in the space of RelativeTransform.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param RelativeTransform The transform the stored velocities are put back into. Pass the same transform used during Make to get world space velocities.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 4, ReturnDisplayName = "Success"))
	static UE_API bool GetLinearVelocitiesStaticArrayControl(TArray<FVector>& OutLinearVelocities, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FTransform& RelativeTransform = FTransform(), const FName Tag = TEXT("LinearVelocitiesStaticArrayControl"));

	/** Array view version of GetLinearVelocitiesStaticArrayControl. The output must already be sized to match GetLinearVelocitiesStaticArrayControlNum. */
	static UE_API bool GetLinearVelocitiesStaticArrayControlToArrayView(TArrayView<FVector> OutLinearVelocities, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FTransform& RelativeTransform = FTransform(), const FName Tag = TEXT("LinearVelocitiesStaticArrayControl"));

	/**
	 * Gets the number of directions in a directions static array control. Useful for sizing the output before calling
	 * GetDirectionsStaticArrayControlToArrayView.
	 *
	 * @param OutNum Set to the number of directions.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 4, ReturnDisplayName = "Success"))
	static UE_API bool GetDirectionsStaticArrayControlNum(int32& OutNum, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("DirectionsStaticArrayControl"));

	/**
	 * Gets the directions of a directions static array control, transformed out of the space of the given relative transform.
	 *
	 * @param OutDirections Set to the normalized directions, in the space of RelativeTransform.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param RelativeTransform The transform the stored directions are put back into. Pass the same transform used during Make to get world space directions.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 4, ReturnDisplayName = "Success", AutoCreateRefTerm = "RelativeTransform"))
	static UE_API bool GetDirectionsStaticArrayControl(TArray<FVector>& OutDirections, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FTransform& RelativeTransform = FTransform(), const FName Tag = TEXT("DirectionsStaticArrayControl"));

	/** Array view version of GetDirectionsStaticArrayControl. The output must already be sized to match GetDirectionsStaticArrayControlNum. */
	static UE_API bool GetDirectionsStaticArrayControlToArrayView(TArrayView<FVector> OutDirections, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FTransform& RelativeTransform = FTransform(), const FName Tag = TEXT("DirectionsStaticArrayControl"));


	/**
	 * Gets the number of bones in a pose control. Useful for sizing the outputs before calling GetPoseControlToArrayViews.
	 *
	 * @param OutNum Set to the number of bones.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 4, ReturnDisplayName = "Success"))
	static UE_API bool GetPoseControlNum(int32& OutNum, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("PoseControl"));

	/**
	 * Gets the bone locations and linear velocities of a pose control, transformed out of the space of the given
	 * relative transform.
	 *
	 * @param OutLocations Set to the bone locations, in the space of RelativeTransform.
	 * @param OutLinearVelocities Set to the bone linear velocities, in the space of RelativeTransform.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param RelativeTransform The transform the stored pose is put back into. Pass the same transform used during Make to get a world space pose.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 5, ReturnDisplayName = "Success", AutoCreateRefTerm = "RelativeTransform"))
	static UE_API bool GetPoseControl(TArray<FVector>& OutLocations, TArray<FVector>& OutLinearVelocities, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FTransform& RelativeTransform = FTransform(), const FName Tag = TEXT("PoseControl"));

	/** Array view version of GetPoseControl. The outputs must already be sized to match GetPoseControlNum. */
	static UE_API bool GetPoseControlToArrayViews(TArrayView<FVector> OutLocations, TArrayView<FVector> OutLinearVelocities, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FTransform& RelativeTransform = FTransform(), const FName Tag = TEXT("PoseControl"));


	/**
	 * Gets the number of samples in a trajectory control. Useful for sizing the outputs before calling
	 * GetTrajectoryControlToArrayViews.
	 *
	 * @param OutLocationNum Set to the number of sample locations.
	 * @param OutDirectionNum Set to the number of sample directions.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 4, ReturnDisplayName = "Success"))
	static UE_API bool GetTrajectoryControlNum(int32& OutLocationNum, int32& OutDirectionNum, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("TrajectoryControl"));

	/**
	 * Gets the sample locations and directions of a trajectory control, transformed out of the space of the given
	 * relative transform.
	 *
	 * @param OutLocations Set to the sample locations, in the space of RelativeTransform.
	 * @param OutDirections Set to the sample directions, in the space of RelativeTransform.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param RelativeTransform The transform the stored trajectory is put back into. Pass the same transform used during Make to get a world space trajectory.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 5, ReturnDisplayName = "Success", AutoCreateRefTerm = "RelativeTransform"))
	static UE_API bool GetTrajectoryControl(TArray<FVector>& OutLocations, TArray<FVector>& OutDirections, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FTransform& RelativeTransform = FTransform(), const FName Tag = TEXT("TrajectoryControl"));

	/** Array view version of GetTrajectoryControl. The outputs must already be sized to match GetTrajectoryControlNum. */
	static UE_API bool GetTrajectoryControlToArrayViews(TArrayView<FVector> OutLocations, TArrayView<FVector> OutDirections, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FTransform& RelativeTransform = FTransform(), const FName Tag = TEXT("TrajectoryControl"));


	/**
	 * Gets the number of samples in a location trajectory control. Useful for sizing the output before calling
	 * GetLocationTrajectoryControlToArrayViews.
	 *
	 * @param OutLocationNum Set to the number of sample locations.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 3, ReturnDisplayName = "Success"))
	static UE_API bool GetLocationTrajectoryControlNum(int32& OutLocationNum, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("LocationTrajectoryControl"));

	/**
	 * Gets the sample locations of a location trajectory control, transformed out of the space of the given relative transform.
	 *
	 * @param OutLocations Set to the sample locations, in the space of RelativeTransform.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param RelativeTransform The transform the stored trajectory is put back into. Pass the same transform used during Make to get a world space trajectory.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 4, ReturnDisplayName = "Success", AutoCreateRefTerm = "RelativeTransform"))
	static UE_API bool GetLocationTrajectoryControl(TArray<FVector>& OutLocations, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FTransform& RelativeTransform = FTransform(), const FName Tag = TEXT("LocationTrajectoryControl"));

	/** Array view version of GetLocationTrajectoryControl. The output must already be sized to match GetLocationTrajectoryControlNum. */
	static UE_API bool GetLocationTrajectoryControlToArrayViews(TArrayView<FVector> OutLocations, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FTransform& RelativeTransform = FTransform(), const FName Tag = TEXT("LocationTrajectoryControl"));


	/**
	 * Gets the time until the event of an event control, decoding it back from the way MakeEventControl stored it.
	 *
	 * @param bOutTimeUntilEventKnown Set to false when the control encodes that there is no known upcoming event.
	 * @param OutTimeUntilEvent Set to the time until the event in seconds, or the maximum float when it is not known.
	 * @param Object The Control Object.
	 * @param Element The control object element to read.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 4, ReturnDisplayName = "Success"))
	static UE_API bool GetEventControl(bool& bOutTimeUntilEventKnown, float& OutTimeUntilEvent, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Tag = TEXT("EventControl"));

public:

	/**
	 * Makes a frame attribute giving, for every frame covered by the given location frame attribute, the matching
	 * distance between that frame's location and the location held by the given control. Useful for searching the
	 * database for the frames which best match a control.
	 *
	 * @param OutFrameAttribute Set to the per-frame distances, or an invalid frame attribute when the control could not be read.
	 * @param Object The Control Object.
	 * @param Element The location control object element to match against.
	 * @param LocationFrameAttribute The per-frame locations to measure the distance to.
	 * @param Scale The distance in centimetres which counts as a distance of one.
	 * @param Weight How much this distance is scaled by, for combining with other distances.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 6, ReturnDisplayName = "Success"))
	static UE_API bool FrameAttributeLocationDistanceFromControl(FAnimDatabaseFrameAttribute& OutFrameAttribute, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FAnimDatabaseFrameAttribute& LocationFrameAttribute, const float Scale = 100.0f, const float Weight = 1.0f, const FName Tag = TEXT("LocationControl"));

	/**
	 * Makes a frame attribute giving, for every frame covered by the given velocity frame attribute, the matching
	 * distance between that frame's velocity and the velocity held by the given control.
	 *
	 * @param OutFrameAttribute Set to the per-frame distances, or an invalid frame attribute when the control could not be read.
	 * @param Object The Control Object.
	 * @param Element The linear velocity control object element to match against.
	 * @param VelocityFrameAttribute The per-frame velocities to measure the distance to.
	 * @param Scale The velocity difference which counts as a distance of one.
	 * @param Weight How much this distance is scaled by, for combining with other distances.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 6, ReturnDisplayName = "Success"))
	static UE_API bool FrameAttributeVelocityDistanceFromControl(FAnimDatabaseFrameAttribute& OutFrameAttribute, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FAnimDatabaseFrameAttribute& VelocityFrameAttribute, const float Scale = 200.0f, const float Weight = 1.0f, const FName Tag = TEXT("LinearVelocityControl"));

	/**
	 * Makes a frame attribute giving, for every frame covered by the given direction frame attribute, the matching
	 * distance between that frame's direction and the direction held by the given control.
	 *
	 * @param OutFrameAttribute Set to the per-frame distances, or an invalid frame attribute when the control could not be read.
	 * @param Object The Control Object.
	 * @param Element The direction control object element to match against.
	 * @param DirectionFrameAttribute The per-frame directions to measure the distance to.
	 * @param Weight How much this distance is scaled by, for combining with other distances.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 5, ReturnDisplayName = "Success"))
	static UE_API bool FrameAttributeDirectionDistanceFromControl(FAnimDatabaseFrameAttribute& OutFrameAttribute, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FAnimDatabaseFrameAttribute& DirectionFrameAttribute, const float Weight = 1.0f, const FName Tag = TEXT("DirectionControl"));

	/**
	 * Makes a frame attribute giving, for every frame covered by the given rotation frame attribute, the matching
	 * distance between that frame's rotation and the rotation held by the given control.
	 *
	 * @param OutFrameAttribute Set to the per-frame distances, or an invalid frame attribute when the control could not be read.
	 * @param Object The Control Object.
	 * @param Element The rotation control object element to match against.
	 * @param RotationFrameAttribute The per-frame rotations to measure the distance to.
	 * @param Weight How much this distance is scaled by, for combining with other distances.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 5, ReturnDisplayName = "Success"))
	static UE_API bool FrameAttributeRotationDistanceFromControl(FAnimDatabaseFrameAttribute& OutFrameAttribute, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FAnimDatabaseFrameAttribute& RotationFrameAttribute, const float Weight = 1.0f, const FName Tag = TEXT("RotationControl"));

	/**
	 * Makes a frame attribute giving, for every frame covered by the given event frame attribute, the matching
	 * distance between that frame's event timing and the event timing held by the given control.
	 *
	 * @param OutFrameAttribute Set to the per-frame distances, or an invalid frame attribute when the control could not be read.
	 * @param Object The Control Object.
	 * @param Element The event control object element to match against.
	 * @param FrameAttribute The per-frame event timings to measure the distance to.
	 * @param Weight How much this distance is scaled by, for combining with other distances.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 5, ReturnDisplayName = "Success"))
	static UE_API bool FrameAttributeEventDistanceFromControl(FAnimDatabaseFrameAttribute& OutFrameAttribute, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FAnimDatabaseFrameAttribute& FrameAttribute, const float Weight = 1.0f, const FName Tag = TEXT("EventControl"));

	/**
	 * Makes a frame attribute giving, for every frame, the summed matching distance between that frame's trajectory
	 * and the trajectory held by the given control.
	 *
	 * @param OutFrameAttribute Set to the per-frame distances, or an invalid frame attribute when the control could not be read.
	 * @param Object The Control Object.
	 * @param Element The trajectory control object element to match against.
	 * @param LocationFrameAttributes The per-frame sample locations, one frame attribute per trajectory sample. Must match the control's sample number.
	 * @param DirectionFrameAttributes The per-frame sample directions, one frame attribute per trajectory sample. Must match the control's sample number.
	 * @param LocationScale The distance in centimetres which counts as a location distance of one.
	 * @param LocationWeight How much the location distances are scaled by.
	 * @param DirectionWeight How much the direction distances are scaled by.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 8, ReturnDisplayName = "Success"))
	static UE_API bool FrameAttributeTrajectoryDistanceFromControl(FAnimDatabaseFrameAttribute& OutFrameAttribute, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const TArray<FAnimDatabaseFrameAttribute>& LocationFrameAttributes, const TArray<FAnimDatabaseFrameAttribute>& DirectionFrameAttributes, const float LocationScale = 100.0f, const float LocationWeight = 1.0f, const float DirectionWeight = 1.0f, const FName Tag = TEXT("TrajectoryControl"));

	/**
	 * Makes a frame attribute giving, for every frame, the summed matching distance between that frame's pose and the
	 * pose held by the given control. The distance is an inertialization distance, so it accounts for how closely the
	 * poses would line up after being blended over the given blend time rather than just how different they are now.
	 *
	 * @param OutFrameAttribute Set to the per-frame distances, or an invalid frame attribute when the control could not be read.
	 * @param Object The Control Object.
	 * @param Element The pose control object element to match against.
	 * @param LocationFrameAttributes The per-frame bone locations, one frame attribute per bone. Must match the control's bone number.
	 * @param LinearVelocityFrameAttributes The per-frame bone linear velocities, one frame attribute per bone. Must match the control's bone number.
	 * @param LocationScale The distance in centimetres which counts as a location distance of one.
	 * @param LinearVelocityScale The velocity difference which counts as a velocity distance of one.
	 * @param LocationWeight How much the location distances are scaled by.
	 * @param LinearVelocityWeight How much the velocity distances are scaled by.
	 * @param BlendTime The blend time to assume when measuring how well the poses would line up, in seconds.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 10, ReturnDisplayName = "Success"))
	static UE_API bool FrameAttributePoseDistanceFromControl(FAnimDatabaseFrameAttribute& OutFrameAttribute, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const TArray<FAnimDatabaseFrameAttribute>& LocationFrameAttributes, const TArray<FAnimDatabaseFrameAttribute>& LinearVelocityFrameAttributes, const float LocationScale = 100.0f, const float LinearVelocityScale = 100.0f, const float LocationWeight = 1.0f, const float LinearVelocityWeight = 1.0f, const float BlendTime = 0.2f, const FName Tag = TEXT("PoseControl"));

public:

	/**
	 * Gets the frame ranges of the database which the given control set covers.
	 *
	 * @param ControlSet The Control Set.
	 * @return The frame ranges covered by the control set, or invalid frame ranges when the control set is invalid.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen")
	static UE_API FAnimDatabaseFrameRanges ControlSetFrameRanges(const FAnimGenControlSet& ControlSet);

	/**
	 * Makes a new, valid control set which covers no frames at all.
	 *
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen")
	static UE_API FAnimGenControlSet MakeEmptyControlSet();

	/**
	 * Makes a control set holding a null control for every frame in the given frame ranges.
	 *
	 * @param ControlSetFrameRanges The frames the control set covers.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 1))
	static UE_API FAnimGenControlSet MakeNullControlSet(const FAnimDatabaseFrameRanges& ControlSetFrameRanges, const FName Tag = TEXT("NullControl"));

	/**
	 * Makes a control set holding a bool control for every frame covered by the given frame attribute.
	 *
	 * @param BoolFrameAttribute The per-frame bool values. Must be of Bool type, and its frame ranges are the frames the control set covers.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 1))
	static UE_API FAnimGenControlSet MakeBoolControlSet(const FAnimDatabaseFrameAttribute& BoolFrameAttribute, const FName Tag = TEXT("BoolControl"));

	/**
	 * Makes a control set holding a float control for every frame covered by the given frame attribute.
	 *
	 * @param FloatFrameAttribute The per-frame float values. Its frame ranges are the frames the control set covers.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 1))
	static UE_API FAnimGenControlSet MakeFloatControlSet(const FAnimDatabaseFrameAttribute& FloatFrameAttribute, const FName Tag = TEXT("FloatControl"));

	/**
	 * Makes a control set holding a location control for every frame covered by the given frame attributes.
	 *
	 * @param LocationFrameAttribute The per-frame locations. Its frame ranges are the frames the control set covers.
	 * @param RelativeTransformFrameAttribute The per-frame transforms the locations are made relative to, usually the root transform. Must cover the same frames.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlSet MakeLocationControlSet(const FAnimDatabaseFrameAttribute& LocationFrameAttribute, const FAnimDatabaseFrameAttribute& RelativeTransformFrameAttribute, const FName Tag = TEXT("LocationControl"));

	/**
	 * Makes a control set holding a rotation control for every frame covered by the given frame attributes.
	 *
	 * @param RotationFrameAttribute The per-frame rotations. Its frame ranges are the frames the control set covers.
	 * @param RelativeTransformFrameAttribute The per-frame transforms the rotations are made relative to, usually the root transform. Must cover the same frames.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlSet MakeRotationControlSet(const FAnimDatabaseFrameAttribute& RotationFrameAttribute, const FAnimDatabaseFrameAttribute& RelativeTransformFrameAttribute, const FName Tag = TEXT("RotationControl"));

	/**
	 * Makes a control set holding a linear velocity control for every frame covered by the given frame attributes.
	 *
	 * @param LinearVelocityFrameAttribute The per-frame linear velocities. Its frame ranges are the frames the control set covers.
	 * @param RelativeTransformFrameAttribute The per-frame transforms the velocities are made relative to, usually the root transform. Must cover the same frames.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlSet MakeLinearVelocityControlSet(const FAnimDatabaseFrameAttribute& LinearVelocityFrameAttribute, const FAnimDatabaseFrameAttribute& RelativeTransformFrameAttribute, const FName Tag = TEXT("LinearVelocityControl"));

	/**
	 * Makes a control set holding an angular velocity control for every frame covered by the given frame attributes.
	 *
	 * @param AngularVelocityFrameAttribute The per-frame angular velocities. Its frame ranges are the frames the control set covers.
	 * @param RelativeTransformFrameAttribute The per-frame transforms the velocities are made relative to, usually the root transform. Must cover the same frames.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlSet MakeAngularVelocityControlSet(const FAnimDatabaseFrameAttribute& AngularVelocityFrameAttribute, const FAnimDatabaseFrameAttribute& RelativeTransformFrameAttribute, const FName Tag = TEXT("AngularVelocityControl"));

	/**
	 * Makes a control set holding a direction control for every frame covered by the given frame attributes.
	 *
	 * @param DirectionFrameAttribute The per-frame directions. Its frame ranges are the frames the control set covers.
	 * @param RelativeTransformFrameAttribute The per-frame transforms the directions are made relative to, usually the root transform. Must cover the same frames.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlSet MakeDirectionControlSet(const FAnimDatabaseFrameAttribute& DirectionFrameAttribute, const FAnimDatabaseFrameAttribute& RelativeTransformFrameAttribute, const FName Tag = TEXT("DirectionControl"));

	/**
	 * Makes a control set holding a time control for every frame covered by the given frame attributes.
	 *
	 * @param TimeFrameAttribute The per-frame times in seconds. Its frame ranges are the frames the control set covers.
	 * @param RelativeTimeFrameAttribute The per-frame times the times are made relative to. Must cover the same frames.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlSet MakeTimeControlSet(const FAnimDatabaseFrameAttribute& TimeFrameAttribute, const FAnimDatabaseFrameAttribute& RelativeTimeFrameAttribute, const FName Tag = TEXT("TimeControl"));

	/**
	 * Makes a control set holding the same exclusive discrete control for every frame in the given frame ranges.
	 *
	 * @param ControlSetFrameRanges The frames the control set covers.
	 * @param DiscreteIndex The index chosen on every frame.
	 * @param Size The number of options which can be chosen between. Must match the size given during Specify.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3))
	static UE_API FAnimGenControlSet MakeExclusiveDiscreteControlSetFromConstant(const FAnimDatabaseFrameRanges& ControlSetFrameRanges, const int32 DiscreteIndex, const int32 Size, const FName Tag = TEXT("ExclusiveDiscreteControl"));

	/**
	 * Makes a control set holding a trajectory control for every frame covered by the given frame attributes.
	 *
	 * @param LocationFrameAttributes The per-frame sample locations, one frame attribute per trajectory sample.
	 * @param DirectionFrameAttributes The per-frame sample directions, one frame attribute per trajectory sample. Must match LocationFrameAttributes in size.
	 * @param RelativeTransformFrameAttribute The per-frame transforms the trajectories are made relative to, usually the root transform.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3))
	static UE_API FAnimGenControlSet MakeTrajectoryControlSet(const TArray<FAnimDatabaseFrameAttribute>& LocationFrameAttributes, const TArray<FAnimDatabaseFrameAttribute>& DirectionFrameAttributes, const FAnimDatabaseFrameAttribute& RelativeTransformFrameAttribute, const FName Tag = TEXT("TrajectoryControl"));

	/** Array view version of MakeTrajectoryControlSet. */
	static UE_API FAnimGenControlSet MakeTrajectoryControlSetFromArrayViews(const TArrayView<const FAnimDatabaseFrameAttribute> LocationFrameAttributes, const TArrayView<const FAnimDatabaseFrameAttribute> DirectionFrameAttributes, const FAnimDatabaseFrameAttribute& RelativeTransformFrameAttribute, const FName Tag = TEXT("TrajectoryControl"));

	/**
	 * Makes a control set holding a location trajectory control for every frame covered by the given frame attributes.
	 *
	 * @param LocationFrameAttributes The per-frame sample locations, one frame attribute per trajectory sample.
	 * @param RelativeTransformFrameAttribute The per-frame transforms the trajectories are made relative to, usually the root transform.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3))
	static UE_API FAnimGenControlSet MakeLocationTrajectoryControlSet(const TArray<FAnimDatabaseFrameAttribute>& LocationFrameAttributes, const FAnimDatabaseFrameAttribute& RelativeTransformFrameAttribute, const FName Tag = TEXT("LocationTrajectoryControl"));

	/** Array view version of MakeLocationTrajectoryControlSet. */
	static UE_API FAnimGenControlSet MakeLocationTrajectoryControlSetFromArrayView(const TArrayView<const FAnimDatabaseFrameAttribute> LocationFrameAttributes, const FAnimDatabaseFrameAttribute& RelativeTransformFrameAttribute, const FName Tag = TEXT("LocationTrajectoryControl"));

	/**
	 * Makes a control set holding a pose control for every frame covered by the given frame attributes.
	 *
	 * @param LocationFrameAttributes The per-frame bone locations, one frame attribute per bone.
	 * @param LinearVelocityFrameAttributes The per-frame bone linear velocities, one frame attribute per bone. Must match LocationFrameAttributes in size.
	 * @param RelativeTransformFrameAttribute The per-frame transforms the poses are made relative to, usually the root transform.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3))
	static UE_API FAnimGenControlSet MakePoseControlSet(const TArray<FAnimDatabaseFrameAttribute>& LocationFrameAttributes, const TArray<FAnimDatabaseFrameAttribute>& LinearVelocityFrameAttributes, const FAnimDatabaseFrameAttribute& RelativeTransformFrameAttribute, const FName Tag = TEXT("PoseControl"));

	/** Array view version of MakePoseControlSet. */
	static UE_API FAnimGenControlSet MakePoseControlSetFromArrayViews(const TArrayView<const FAnimDatabaseFrameAttribute> LocationFrameAttributes, const TArrayView<const FAnimDatabaseFrameAttribute> LinearVelocityFrameAttributes, const FAnimDatabaseFrameAttribute& RelativeTransformFrameAttribute, const FName Tag = TEXT("PoseControl"));

	/**
	 * Makes a control set combining the given control sets into a struct control on every frame. All of the given
	 * control sets must cover exactly the same frames, which are the frames the result covers.
	 *
	 * @param Elements The named control sets making up the struct.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 1))
	static UE_API FAnimGenControlSet MakeStructControlSet(const TMap<FName, FAnimGenControlSet>& Elements, const FName Tag = TEXT("StructControl"));

	/** Parallel arrays version of MakeStructControlSet. ElementNames and Elements must match in size. */
	static UE_API FAnimGenControlSet MakeStructControlSetFromArrays(const TArray<FName>& ElementNames, TArray<FAnimGenControlSet>& Elements, const FName Tag = TEXT("StructControl"));

	/** Array view version of MakeStructControlSetFromArrays. */
	static UE_API FAnimGenControlSet MakeStructControlSetFromArrayViews(const TArrayView<const FName> ElementNames, TArrayView<const FAnimGenControlSet> Elements, const FName Tag = TEXT("StructControl"));

	/**
	 * Makes a control set wrapping the given control set in an exclusive union control on every frame, always choosing
	 * the same named option.
	 *
	 * @param ElementName The name of the option the given control set is. Must be one of the names given during Specify.
	 * @param Element The control set holding the sub-control, which is what determines the frames the result covers.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlSet MakeExclusiveUnionControlSet(const FName ElementName, const FAnimGenControlSet& Element, const FName Tag = TEXT("ExclusiveUnionControl"));

	/**
	 * Makes a control set holding an inclusive union control with no sub-controls present for every frame in the given
	 * frame ranges.
	 *
	 * @param ControlSetFrameRanges The frames the control set covers.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 1))
	static UE_API FAnimGenControlSet MakeEmptyInclusiveUnionControlSet(const FAnimDatabaseFrameRanges& ControlSetFrameRanges, const FName Tag = TEXT("InclusiveUnionControl"));

	/**
	 * Makes a control set combining the given control sets into an inclusive union control on every frame, with all of
	 * them present. All of the given control sets must cover exactly the same frames, which are the frames the result
	 * covers. Use MakeEmptyInclusiveUnionControlSet when there are no sub-controls at all.
	 *
	 * @param Elements The named control sets making up the union. Must not be empty.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 1))
	static UE_API FAnimGenControlSet MakeInclusiveUnionControlSet(const TMap<FName, FAnimGenControlSet>& Elements, const FName Tag = TEXT("InclusiveUnionControl"));

	/**
	 * Makes a control set wrapping the given control set in an optional control which is valid on the frames where the
	 * given frame attribute is true and null on the frames where it is false.
	 *
	 * @param InControlSet The control set holding the sub-control used on the valid frames.
	 * @param ValidFrameAttribute The per-frame flags saying which frames are valid. Must be of Bool type and cover exactly the same frames as InControlSet.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlSet MakeOptionalControlSet(const FAnimGenControlSet& InControlSet, const FAnimDatabaseFrameAttribute& ValidFrameAttribute, const FName Tag = TEXT("OptionalControl"));

	/**
	 * Makes a control set holding a null optional control for every frame in the given frame ranges, i.e. the control
	 * is absent on every frame.
	 *
	 * @param ControlSetFrameRanges The frames the control set covers.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 1))
	static UE_API FAnimGenControlSet MakeOptionalNullControlSet(const FAnimDatabaseFrameRanges& ControlSetFrameRanges, const FName Tag = TEXT("OptionalControl"));

	/**
	 * Makes a control set wrapping the given control set in an optional control which is valid on every frame.
	 *
	 * @param InControlSet The control set holding the sub-control, which is what determines the frames the result covers.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 1))
	static UE_API FAnimGenControlSet MakeOptionalValidControlSet(const FAnimGenControlSet& InControlSet, const FName Tag = TEXT("OptionalControl"));

	/**
	 * Makes a control set holding the same enum control for every frame in the given frame ranges.
	 *
	 * @param Enum The enum whose values make up the options. Must match the enum given during Specify.
	 * @param EnumValue The value chosen on every frame.
	 * @param ControlSetFrameRanges The frames the control set covers.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3))
	static UE_API FAnimGenControlSet MakeEnumControlSet(const UEnum* Enum, const uint8 EnumValue, const FAnimDatabaseFrameRanges& ControlSetFrameRanges, const FName Tag = TEXT("EnumControl"));

	/**
	 * Makes a control set holding an event control for every frame covered by the given frame attribute.
	 *
	 * @param EventFrameAttribute The per-frame event timings. Its frame ranges are the frames the control set covers.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 1))
	static UE_API FAnimGenControlSet MakeEventControlSet(const FAnimDatabaseFrameAttribute& EventFrameAttribute, const FName Tag = TEXT("EventControl"));

	/**
	 * Makes a control set combining the given control sets into a set control on every frame, with each entry only
	 * included on the frames where its mask is true. All of the given control sets must cover exactly the same frames,
	 * which are the frames the result covers.
	 *
	 * @param Elements The control sets making up the entries of the set. Must not be empty.
	 * @param ElementMasks The per-frame flags saying which frames each entry is included on. Must be of Bool type and cover the same frames.
	 *					  May be shorter than Elements, in which case the entries past its end are always included.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlSet MakeSetControlSetFromArray(const TArray<FAnimGenControlSet>& Elements, const TArray<FAnimDatabaseFrameAttribute>& ElementMasks, const FName Tag = TEXT("SetControl"));

	/** Array view version of MakeSetControlSetFromArray. */
	static UE_API FAnimGenControlSet MakeSetControlSetFromArrayView(const TArrayView<const FAnimGenControlSet> Elements, const TArrayView<const FAnimDatabaseFrameAttribute> ElementMasks, const FName Tag = TEXT("SetControl"));

	/**
	 * Makes a control set wrapping the given control set in an encoding control on every frame.
	 *
	 * @param Element The control set holding the sub-control, which is what determines the frames the result covers.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 1))
	static UE_API FAnimGenControlSet MakeEncodingControlSet(const FAnimGenControlSet& Element, const FName Tag = TEXT("EncodingControl"));

	/**
	 * Makes a control set holding, for every frame, a named inclusive discrete control choosing whichever of the given
	 * names have frame ranges covering that frame. A frame covered by none of them chooses nothing.
	 *
	 * @param FrameRanges The frames the control set covers.
	 * @param ElementMap The frame ranges each name is active over. Names must not be duplicated.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlSet MakeNamedInclusiveDiscreteControlSetFromFrameRanges(const FAnimDatabaseFrameRanges& FrameRanges, const TMap<FName, FAnimDatabaseFrameRanges>& ElementMap, const FName Tag = TEXT("NamedInclusiveDiscreteControl"));

	/** Array view version of MakeNamedInclusiveDiscreteControlSetFromFrameRanges. ElementNames and ElementFrameRanges must match in size. */
	static UE_API FAnimGenControlSet MakeNamedInclusiveDiscreteControlSetFromFrameRangesArrayViews(const FAnimDatabaseFrameRanges& FrameRanges, const TArrayView<const FName> ElementNames, const TArrayView<const FAnimDatabaseFrameRanges> ElementFrameRanges, const FName Tag = TEXT("NamedInclusiveDiscreteControl"));

	/**
	 * Makes a control set holding, for every frame, a named inclusive discrete control choosing whichever of the given
	 * names have their anim notify state active on that frame. See MakeNamedInclusiveDiscreteControlSetFromFrameRanges.
	 *
	 * @param Database The Anim Database to look the anim notify states up in.
	 * @param FrameRanges The frames the control set covers.
	 * @param AnimNotifyStateMap The anim notify state whose active ranges give each name. Names must not be duplicated.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3))
	static UE_API FAnimGenControlSet MakeNamedInclusiveDiscreteControlSetFromAnimNotifyStates(const UAnimDatabase* Database, const FAnimDatabaseFrameRanges& FrameRanges, const TMap<FName, TSubclassOf<UAnimNotifyState>>& AnimNotifyStateMap, const FName Tag = TEXT("NamedInclusiveDiscreteControl"));

	/** Array view version of MakeNamedInclusiveDiscreteControlSetFromAnimNotifyStates. ElementNames and ElementAnimNotifyStates must match in size. */
	static UE_API FAnimGenControlSet MakeNamedInclusiveDiscreteControlSetFromAnimNotifyStatesArrayViews(const UAnimDatabase* Database, const FAnimDatabaseFrameRanges& FrameRanges, const TArrayView<const FName> ElementNames, const TArrayView<const TSubclassOf<UAnimNotifyState>> ElementAnimNotifyStates, const FName Tag = TEXT("NamedInclusiveDiscreteControl"));

	/**
	 * Makes a control set holding, for every frame, a named exclusive discrete control choosing the first of the given
	 * names whose frame ranges cover that frame, or the default name when none of them do.
	 *
	 * @param FrameRanges The frames the control set covers.
	 * @param ElementMap The frame ranges each name is active over. Names must not be duplicated.
	 * @param DefaultElementName The name chosen on frames which none of the given frame ranges cover.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3))
	static UE_API FAnimGenControlSet MakeNamedExclusiveDiscreteControlSetFromFrameRanges(const FAnimDatabaseFrameRanges& FrameRanges, const TMap<FName, FAnimDatabaseFrameRanges>& ElementMap, const FName DefaultElementName, const FName Tag = TEXT("NamedExclusiveDiscreteControl"));

	/** Array view version of MakeNamedExclusiveDiscreteControlSetFromFrameRanges. ElementNames and ElementFrameRanges must match in size. */
	static UE_API FAnimGenControlSet MakeNamedExclusiveDiscreteControlSetFromFrameRangesArrayViews(const FAnimDatabaseFrameRanges& FrameRanges, const TArrayView<const FName> ElementNames, const TArrayView<const FAnimDatabaseFrameRanges> ElementFrameRanges, const FName DefaultElementName, const FName Tag = TEXT("NamedExclusiveDiscreteControl"));

	/**
	 * Makes a control set holding, for every frame, a named exclusive discrete control choosing the first of the given
	 * names whose anim notify state is active on that frame, or the default name when none of them are.
	 * See MakeNamedExclusiveDiscreteControlSetFromFrameRanges.
	 *
	 * @param Database The Anim Database to look the anim notify states up in.
	 * @param FrameRanges The frames the control set covers.
	 * @param AnimNotifyStateMap The anim notify state whose active ranges give each name. Names must not be duplicated.
	 * @param DefaultElementName The name chosen on frames where none of the anim notify states are active.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 4))
	static UE_API FAnimGenControlSet MakeNamedExclusiveDiscreteControlSetFromAnimNotifyStates(const UAnimDatabase* Database, const FAnimDatabaseFrameRanges& FrameRanges, const TMap<FName, TSubclassOf<UAnimNotifyState>>& AnimNotifyStateMap, const FName DefaultElementName, const FName Tag = TEXT("NamedExclusiveDiscreteControl"));

	/** Array view version of MakeNamedExclusiveDiscreteControlSetFromAnimNotifyStates. ElementNames and ElementAnimNotifyStates must match in size. */
	static UE_API FAnimGenControlSet MakeNamedExclusiveDiscreteControlSetFromAnimNotifyStatesArrayViews(const UAnimDatabase* Database, const FAnimDatabaseFrameRanges& FrameRanges, const TArrayView<const FName> ElementNames, const TArrayView<const TSubclassOf<UAnimNotifyState>> ElementAnimNotifyStates, const FName DefaultElementName, const FName Tag = TEXT("NamedExclusiveDiscreteControl"));

	/**
	 * Makes a control set holding, for every frame, a named sparse control giving the value of each of the named frame
	 * attributes on that frame.
	 *
	 * @param FrameRanges The frames the control set covers.
	 * @param ElementMap The per-frame values of each name. Names must not be duplicated.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlSet MakeNamedSparseControlSetFromFrameRanges(const FAnimDatabaseFrameRanges& FrameRanges, const TMap<FName, FAnimDatabaseFrameAttribute>& ElementMap, const FName Tag = TEXT("NamedSparseControl"));

	/** Array view version of MakeNamedSparseControlSetFromFrameRanges. ElementNames and ElementFrameValues must match in size. */
	static UE_API FAnimGenControlSet MakeNamedSparseControlSetFromFrameRangesArrayViews(const FAnimDatabaseFrameRanges& FrameRanges, const TArrayView<const FName> ElementNames, const TArrayView<const FAnimDatabaseFrameAttribute> ElementFrameValues, const FName Tag = TEXT("NamedSparseControl"));

public:

	/**
	 * Makes a control set holding, for every frame, a linear velocity control of the root motion velocity of that
	 * frame, in the space of its own root transform.
	 *
	 * @param Database The Anim Database to take the root motion from.
	 * @param FrameRanges The frames the control set covers.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlSet MakeRootLinearVelocityControlSetFromDatabase(const UAnimDatabase* Database, const FAnimDatabaseFrameRanges& FrameRanges, const FName Tag = TEXT("LinearVelocityControl"));

	/**
	 * Makes a control set holding, for every frame, an angular velocity control of the root motion angular velocity of
	 * that frame, in the space of its own root transform.
	 *
	 * @param Database The Anim Database to take the root motion from.
	 * @param FrameRanges The frames the control set covers.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlSet MakeRootAngularVelocityControlSetFromDatabase(const UAnimDatabase* Database, const FAnimDatabaseFrameRanges& FrameRanges, const FName Tag = TEXT("AngularVelocityControl"));

	/**
	 * Makes a control set holding, for every frame, a linear velocity control of the root motion velocity a short time
	 * in the future, which is useful as a control saying where the character is about to head.
	 *
	 * @param Database The Anim Database to take the root motion from.
	 * @param FrameRanges The frames the control set covers.
	 * @param FutureTime How far into the future to look, in seconds.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3))
	static UE_API FAnimGenControlSet MakeFutureRootLinearVelocityControlSetFromDatabase(const UAnimDatabase* Database, const FAnimDatabaseFrameRanges& FrameRanges, const float FutureTime = 0.25f, const FName Tag = TEXT("LinearVelocityControl"));

	/**
	 * Makes a control set holding, for every frame, a direction control of the root facing direction a short time in
	 * the future.
	 *
	 * @param Database The Anim Database to take the root motion from.
	 * @param FrameRanges The frames the control set covers.
	 * @param FutureTime How far into the future to look, in seconds.
	 * @param ForwardVector The local direction of the root transform used as its facing direction.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 4))
	static UE_API FAnimGenControlSet MakeFutureRootDirectionControlSetFromDatabase(const UAnimDatabase* Database, const FAnimDatabaseFrameRanges& FrameRanges, const float FutureTime = 0.25f, const FVector ForwardVector = FVector(0.0f, 1.0f, 0.0f), const FName Tag = TEXT("DirectionControl"));

	/**
	 * Makes a control set holding, for every frame, a location control of the root location at the end of the frame
	 * range that frame belongs to, which is useful as a control saying where the character ends up.
	 *
	 * @param Database The Anim Database to take the root motion from.
	 * @param FrameRanges The frames the control set covers.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlSet MakeRootLocationAtRangeEndControlSetFromDatabase(const UAnimDatabase* Database, const FAnimDatabaseFrameRanges& FrameRanges, const FName Tag = TEXT("LocationControl"));

	/**
	 * Makes a control set holding, for every frame, a direction control of the root facing direction at the end of the
	 * frame range that frame belongs to.
	 *
	 * @param Database The Anim Database to take the root motion from.
	 * @param FrameRanges The frames the control set covers.
	 * @param ForwardVector The local direction of the root transform used as its facing direction.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3))
	static UE_API FAnimGenControlSet MakeRootDirectionAtRangeEndControlSetFromDatabase(const UAnimDatabase* Database, const FAnimDatabaseFrameRanges& FrameRanges, const FVector ForwardVector = FVector(0.0, 1.0f, 0.0f), const FName Tag = TEXT("DirectionControl"));

	/**
	 * Makes a control set holding, for every frame, a trajectory control sampling the root motion over the given time
	 * range around that frame.
	 *
	 * @param Database The Anim Database to take the root motion from.
	 * @param FrameRanges The frames the control set covers.
	 * @param SampleNum The number of trajectory samples. Must match the sample number given during Specify.
	 * @param FutureTime How far into the future to sample, in seconds.
	 * @param PastTime How far into the past to sample, in seconds.
	 * @param ForwardVector The local direction of the root transform used as each sample's direction.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 6))
	static UE_API FAnimGenControlSet MakeTrajectoryControlSetFromDatabase(const UAnimDatabase* Database, const FAnimDatabaseFrameRanges& FrameRanges, const int32 SampleNum = 4, const float FutureTime = 1.0f, const float PastTime = 0.0f, const FVector ForwardVector = FVector(0.0, 1.0f, 0.0f), const FName Tag = TEXT("TrajectoryControl"));

	/**
	 * Makes a control set holding, for every frame, a trajectory control sampling the root motion over the given time
	 * range, but with each sample's direction being the direction that sample looks towards the given bone rather than
	 * the root's own facing.
	 *
	 * @param Database The Anim Database to take the root motion and bone transforms from.
	 * @param FrameRanges The frames the control set covers.
	 * @param LookAtBoneIndex The index of the bone the trajectory samples look at.
	 * @param SampleNum The number of trajectory samples. Must match the sample number given during Specify.
	 * @param FutureTime How far into the future to sample, in seconds.
	 * @param PastTime How far into the past to sample, in seconds.
	 * @param LocalDirection The local direction of the root transform which is aimed at the bone.
	 * @param DirectionSmoothingAmount How much the look-at directions are smoothed over time.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 8))
	static UE_API FAnimGenControlSet MakeLookAtTrajectoryControlSetFromDatabase(const UAnimDatabase* Database, const FAnimDatabaseFrameRanges& FrameRanges, const int32 LookAtBoneIndex, const int32 SampleNum = 4, const float FutureTime = 1.0f, const float PastTime = 0.0f, const FVector LocalDirection = FVector(0.0, 1.0f, 0.0f), const float DirectionSmoothingAmount = 15.0f, const FName Tag = TEXT("TrajectoryControl"));

	/**
	 * Makes a control set holding, for every frame, a location trajectory control sampling the root motion over the
	 * given time range around that frame.
	 *
	 * @param Database The Anim Database to take the root motion from.
	 * @param FrameRanges The frames the control set covers.
	 * @param SampleNum The number of trajectory samples. Must match the sample number given during Specify.
	 * @param FutureTime How far into the future to sample, in seconds.
	 * @param PastTime How far into the past to sample, in seconds.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 4))
	static UE_API FAnimGenControlSet MakeLocationTrajectoryControlSetFromDatabase(const UAnimDatabase* Database, const FAnimDatabaseFrameRanges& FrameRanges, const int32 SampleNum = 4, const float FutureTime = 1.0f, const float PastTime = 0.0f, const FName Tag = TEXT("LocationTrajectoryControl"));

	/**
	 * Makes a control set holding the same bool control for every frame in the given frame ranges.
	 *
	 * @param FrameRanges The frames the control set covers.
	 * @param bValue The value used on every frame.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlSet MakeBoolControlSetFromConstant(const FAnimDatabaseFrameRanges& FrameRanges, const bool bValue, const FName Tag = TEXT("BoolControl"));

	/**
	 * Makes a control set holding, for every frame, a bool control which is true when that frame is mirrored.
	 *
	 * @param Database The Anim Database to take the mirroring from.
	 * @param FrameRanges The frames the control set covers.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlSet MakeBoolControlSetFromMirrored(const UAnimDatabase* Database, const FAnimDatabaseFrameRanges& FrameRanges, const FName Tag = TEXT("BoolControl"));

	/**
	 * Makes a control set holding, for every frame, a bool control which is true when that frame is not mirrored.
	 *
	 * @param Database The Anim Database to take the mirroring from.
	 * @param FrameRanges The frames the control set covers.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlSet MakeBoolControlSetFromNotMirrored(const UAnimDatabase* Database, const FAnimDatabaseFrameRanges& FrameRanges, const FName Tag = TEXT("BoolControl"));

	/**
	 * Makes a control set holding, for every frame, a bool control which is true when that frame falls inside the
	 * given active frame ranges.
	 *
	 * @param Active The frame ranges over which the control is true.
	 * @param FrameRanges The frames the control set covers.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 2))
	static UE_API FAnimGenControlSet MakeBoolControlSetFromActiveRanges(const FAnimDatabaseFrameRanges& Active, const FAnimDatabaseFrameRanges& FrameRanges, const FName Tag = TEXT("BoolControl"));

	/**
	 * Makes a control set holding, for every frame, a bool control which is true when the given anim notify state is
	 * active on that frame.
	 *
	 * @param Database The Anim Database to look the anim notify state up in.
	 * @param AnimNotifyState The anim notify state whose active ranges make the control true.
	 * @param FrameRanges The frames the control set covers.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3))
	static UE_API FAnimGenControlSet MakeBoolControlSetFromAnimNotifyState(const UAnimDatabase* Database, const TSubclassOf<UAnimNotifyState> AnimNotifyState, const FAnimDatabaseFrameRanges& FrameRanges, const FName Tag = TEXT("BoolControl"));

	/**
	 * Makes a control set holding, for every frame, a location control of the global location of the given bone, in
	 * the space of that frame's root transform.
	 *
	 * @param Database The Anim Database to take the bone transforms from.
	 * @param FrameRanges The frames the control set covers.
	 * @param BoneIndex The index of the bone to use.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3))
	static UE_API FAnimGenControlSet MakeBoneGlobalLocationControlSet(const UAnimDatabase* Database, const FAnimDatabaseFrameRanges& FrameRanges, const int32 BoneIndex, const FName Tag = TEXT("LocationControl"));

	/**
	 * Makes a control set of a bone's global location, looking the bone up by name. See MakeBoneGlobalLocationControlSet.
	 *
	 * @param Database The Anim Database to take the bone transforms from.
	 * @param FrameRanges The frames the control set covers.
	 * @param BoneName The name of the bone to use.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3))
	static UE_API FAnimGenControlSet MakeBoneGlobalLocationControlSetFromName(const UAnimDatabase* Database, const FAnimDatabaseFrameRanges& FrameRanges, const FName BoneName, const FName Tag = TEXT("LocationControl"));

	/**
	 * Makes a control set holding, for every frame, a location control of the global location the given bone has at
	 * the nearest of the given frames, which is useful as a control saying where a bone is going to end up.
	 *
	 * @param Database The Anim Database to take the bone transforms from.
	 * @param FrameRanges The frames the control set covers.
	 * @param BoneIndex The index of the bone to use.
	 * @param Frames The frames whose bone locations are used, each frame taking the nearest of them.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 4))
	static UE_API FAnimGenControlSet MakeBoneGlobalLocationAtNearestFramesControlSetFromDatabase(const UAnimDatabase* Database, const FAnimDatabaseFrameRanges& FrameRanges, const int32 BoneIndex, const FAnimDatabaseFrames& Frames, const FName Tag = TEXT("LocationControl"));

	/**
	 * Makes a control set of a bone's global location at the nearest of the given frames, looking the bone up by name.
	 * See MakeBoneGlobalLocationAtNearestFramesControlSetFromDatabase.
	 *
	 * @param Database The Anim Database to take the bone transforms from.
	 * @param FrameRanges The frames the control set covers.
	 * @param BoneName The name of the bone to use.
	 * @param Frames The frames whose bone locations are used, each frame taking the nearest of them.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 4))
	static UE_API FAnimGenControlSet MakeBoneGlobalLocationAtNearestFramesControlSetFromDatabaseBoneName(const UAnimDatabase* Database, const FAnimDatabaseFrameRanges& FrameRanges, const FName BoneName, const FAnimDatabaseFrames& Frames, const FName Tag = TEXT("LocationControl"));

	/**
	 * Makes a control set holding, for every frame, a direction control of the global direction the given bone faces
	 * at the nearest of the given frames.
	 *
	 * @param Database The Anim Database to take the bone transforms from.
	 * @param FrameRanges The frames the control set covers.
	 * @param BoneIndex The index of the bone to use.
	 * @param Frames The frames whose bone directions are used, each frame taking the nearest of them.
	 * @param LocalDirection The local direction of the bone used as its facing direction.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 5))
	static UE_API FAnimGenControlSet MakeBoneGlobalDirectionAtNearestFramesControlSetFromDatabase(const UAnimDatabase* Database, const FAnimDatabaseFrameRanges& FrameRanges, const int32 BoneIndex, const FAnimDatabaseFrames& Frames, const FVector LocalDirection = FVector::ForwardVector, const FName Tag = TEXT("DirectionControl"));

	/**
	 * Makes a control set of a bone's global direction at the nearest of the given frames, looking the bone up by name.
	 * See MakeBoneGlobalDirectionAtNearestFramesControlSetFromDatabase.
	 *
	 * @param Database The Anim Database to take the bone transforms from.
	 * @param FrameRanges The frames the control set covers.
	 * @param BoneName The name of the bone to use.
	 * @param Frames The frames whose bone directions are used, each frame taking the nearest of them.
	 * @param LocalDirection The local direction of the bone used as its facing direction.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 5))
	static UE_API FAnimGenControlSet MakeBoneGlobalDirectionAtNearestFramesControlSetFromDatabaseBoneName(const UAnimDatabase* Database, const FAnimDatabaseFrameRanges& FrameRanges, const FName BoneName, const FAnimDatabaseFrames& Frames, const FVector LocalDirection = FVector::ForwardVector, const FName Tag = TEXT("DirectionControl"));

	/**
	 * Makes a control set holding, for every frame, a direction control of the global direction the given bone faces,
	 * in the space of that frame's root transform.
	 *
	 * @param Database The Anim Database to take the bone transforms from.
	 * @param FrameRanges The frames the control set covers.
	 * @param BoneIndex The index of the bone to use.
	 * @param ForwardVector The local direction of the bone used as its facing direction.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 4))
	static UE_API FAnimGenControlSet MakeBoneGlobalDirectionControlSet(const UAnimDatabase* Database, const FAnimDatabaseFrameRanges& FrameRanges, const int32 BoneIndex, const FVector ForwardVector = FVector(0.0, 1.0f, 0.0f), const FName Tag = TEXT("DirectionControl"));

	/**
	 * Makes a control set of a bone's global direction, looking the bone up by name. See MakeBoneGlobalDirectionControlSet.
	 *
	 * @param Database The Anim Database to take the bone transforms from.
	 * @param FrameRanges The frames the control set covers.
	 * @param BoneName The name of the bone to use.
	 * @param ForwardVector The local direction of the bone used as its facing direction.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 4))
	static UE_API FAnimGenControlSet MakeBoneGlobalDirectionControlSetFromName(const UAnimDatabase* Database, const FAnimDatabaseFrameRanges& FrameRanges, const FName BoneName, const FVector ForwardVector = FVector(0.0, 1.0f, 0.0f), const FName Tag = TEXT("DirectionControl"));

	/**
	 * Makes a control set holding, for every frame, a pose control of the locations and linear velocities of the given
	 * bones on that frame, in the space of its own root transform.
	 *
	 * @param Database The Anim Database to take the bone transforms from.
	 * @param FrameRanges The frames the control set covers.
	 * @param BoneIndices The indices of the bones to use. Must match the bone number given during Specify.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3))
	static UE_API FAnimGenControlSet MakePoseControlSetFromDatabase(const UAnimDatabase* Database, const FAnimDatabaseFrameRanges& FrameRanges, const TArray<int32>& BoneIndices, const FName Tag = TEXT("PoseControl"));

	/** Array view version of MakePoseControlSetFromDatabase. */
	static UE_API FAnimGenControlSet MakePoseControlSetFromDatabaseArrayView(const UAnimDatabase* Database, const FAnimDatabaseFrameRanges& FrameRanges, const TArrayView<const int32> BoneIndices, const FName Tag = TEXT("PoseControl"));

	/**
	 * Makes a control set holding, for every frame, a time control of how long it is until the nearest occurrence of
	 * the given anim notify.
	 *
	 * @param Database The Anim Database to look the anim notify up in.
	 * @param FrameRanges The frames the control set covers.
	 * @param AnimNotifyClass The class of anim notify to measure the time to.
	 * @param Tag The tag of the controls in this control set. Must match the tag given during Specify.
	 * @return The newly created control set.
	 */
	UFUNCTION(BlueprintPure, Category = "AnimGen", meta = (AdvancedDisplay = 3))
	static UE_API FAnimGenControlSet MakeTimeUntilNearestAnimNotifyControlSet(const UAnimDatabase* Database, const FAnimDatabaseFrameRanges& FrameRanges, TSubclassOf<UAnimNotify> AnimNotifyClass, const FName Tag = TEXT("TimeControl"));


public:

	/**
	 * Draws the location held by a location control as a sphere.
	 *
	 * @param Drawer The debug drawer to draw with.
	 * @param Object The Control Object.
	 * @param Element The location control object element to draw.
	 * @param RelativeTransform The transform the stored location is put back into. Pass the same transform used during Make to draw in world space.
	 * @param DrawColor The color to draw with.
	 * @param DrawRadius The radius of the sphere.
	 * @param Thickness The line thickness to draw with.
	 * @param SegmentNum The number of segments used to draw the sphere.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read and drawn successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 5, ReturnDisplayName = "Success", AutoCreateRefTerm = "RelativeTransform"))
	static UE_API bool DrawDebugLocationControl(const FDebugDrawer& Drawer, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FTransform& RelativeTransform = FTransform(), const FLinearColor DrawColor = FLinearColor::Red, const float DrawRadius = 10.0f, const float Thickness = 0.0f, const int32 SegmentNum = 8, const FName Tag = TEXT("LocationControl"));

	/**
	 * Draws the rotation held by a rotation control as a set of axes.
	 *
	 * @param Drawer The debug drawer to draw with.
	 * @param Object The Control Object.
	 * @param Element The rotation control object element to draw.
	 * @param RelativeTransform The transform whose rotation the stored rotation is put back into. Pass the same rotation used during Make to draw in world space.
	 * @param DrawLocation The location to draw the axes at.
	 * @param DrawRadius The length of the axes.
	 * @param Thickness The line thickness to draw with.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read and drawn successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 5, ReturnDisplayName = "Success", AutoCreateRefTerm = "RelativeTransform"))
	static UE_API bool DrawDebugRotationControl(const FDebugDrawer& Drawer, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FTransform& RelativeTransform = FTransform(), const FVector DrawLocation = FVector::ZeroVector, const float DrawRadius = 10.0f, const float Thickness = 0.0f, const FName Tag = TEXT("RotationControl"));

	/**
	 * Draws the velocity held by a linear velocity control as a line.
	 *
	 * @param Drawer The debug drawer to draw with.
	 * @param Object The Control Object.
	 * @param Element The linear velocity control object element to draw.
	 * @param RelativeTransform The transform the stored velocity is put back into. Pass the same transform used during Make to draw in world space.
	 * @param DrawLocation The location to draw the line from.
	 * @param DrawColor The color to draw with.
	 * @param DrawVelocityScale How much the velocity is scaled by to give the length of the line.
	 * @param Thickness The line thickness to draw with.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read and drawn successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 6, ReturnDisplayName = "Success", AutoCreateRefTerm = "RelativeTransform"))
	static UE_API bool DrawDebugLinearVelocityControl(const FDebugDrawer& Drawer, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FTransform& RelativeTransform = FTransform(), const FVector DrawLocation = FVector::ZeroVector, const FLinearColor DrawColor = FLinearColor::Red, const float DrawVelocityScale = 1.0f, const float Thickness = 0.0f, const FName Tag = TEXT("LinearVelocityControl"));

	/**
	 * Draws the velocity held by an angular velocity control as a line.
	 *
	 * @param Drawer The debug drawer to draw with.
	 * @param Object The Control Object.
	 * @param Element The angular velocity control object element to draw.
	 * @param RelativeTransform The transform the stored velocity is put back into. Pass the same transform used during Make to draw in world space.
	 * @param DrawLocation The location to draw the line from.
	 * @param DrawColor The color to draw with.
	 * @param DrawVelocityScale How much the velocity is scaled by to give the length of the line.
	 * @param Thickness The line thickness to draw with.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read and drawn successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 6, ReturnDisplayName = "Success", AutoCreateRefTerm = "RelativeTransform"))
	static UE_API bool DrawDebugAngularVelocityControl(const FDebugDrawer& Drawer, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FTransform& RelativeTransform = FTransform(), const FVector DrawLocation = FVector::ZeroVector, const FLinearColor DrawColor = FLinearColor::Red, const float DrawVelocityScale = 1.0f, const float Thickness = 0.0f, const FName Tag = TEXT("AngularVelocityControl"));

	/**
	 * Draws the direction held by a direction control as an arrow.
	 *
	 * @param Drawer The debug drawer to draw with.
	 * @param Object The Control Object.
	 * @param Element The direction control object element to draw.
	 * @param RelativeTransform The transform the stored direction is put back into. Pass the same transform used during Make to draw in world space.
	 * @param DrawLocation The location to draw the arrow from.
	 * @param DrawColor The color to draw with.
	 * @param DrawArrowLength The length of the arrow.
	 * @param ArrowHeadScale How much the arrow head is scaled by.
	 * @param Thickness The line thickness to draw with.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read and drawn successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 6, ReturnDisplayName = "Success", AutoCreateRefTerm = "RelativeTransform"))
	static UE_API bool DrawDebugDirectionControl(const FDebugDrawer& Drawer, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FTransform& RelativeTransform = FTransform(), const FVector DrawLocation = FVector::ZeroVector, const FLinearColor DrawColor = FLinearColor::Red, const float DrawArrowLength = 100.0f, const float ArrowHeadScale = 1.0f, const float Thickness = 0.0f, const FName Tag = TEXT("DirectionControl"));

	/**
	 * Draws the bone locations and linear velocities held by a pose control, in the space of the given pose state's
	 * root transform so that it lines up with that pose.
	 *
	 * @param Drawer The debug drawer to draw with.
	 * @param Object The Control Object.
	 * @param Element The pose control object element to draw.
	 * @param PoseState The pose state whose root transform the pose is drawn relative to.
	 * @param BoneIndices The indices of the bones held by the control, used to connect them up when drawing.
	 * @param DrawColor The color to draw with.
	 * @param DrawVelocityLineScale How much the velocities are scaled by to give the length of their lines.
	 * @param Thickness The line thickness to draw with.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read and drawn successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 6, ReturnDisplayName = "Success"))
	static UE_API bool DrawDebugPoseControlFromPoseState(const FDebugDrawer& Drawer, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FAnimDatabasePoseState& PoseState, const TArray<int32>& BoneIndices, const FLinearColor DrawColor = FLinearColor::Red, const float DrawVelocityLineScale = 0.1f, const float Thickness = 0.0f, const FName Tag = TEXT("PoseControl"));

	/** Array view version of DrawDebugPoseControlFromPoseState. */
	static UE_API bool DrawDebugPoseControlFromPoseStateArrayViews(const FDebugDrawer& Drawer, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FAnimDatabasePoseState& PoseState, const TArrayView<const int32> BoneIndices, const FLinearColor DrawColor = FLinearColor::Red, const float DrawVelocityLineScale = 0.1f, const float Thickness = 0.0f, const FName Tag = TEXT("PoseControl"));

	/**
	 * Draws the trajectory held by a trajectory control as a series of points with direction arrows.
	 *
	 * @param Drawer The debug drawer to draw with.
	 * @param Object The Control Object.
	 * @param Element The trajectory control object element to draw.
	 * @param RelativeTransform The transform the stored trajectory is put back into. Pass the same transform used during Make to draw in world space.
	 * @param DrawColor The color to draw with.
	 * @param DrawArrowLength The length of each sample's direction arrow.
	 * @param PointRadius The radius of each sample's point.
	 * @param ArrowHeadScale How much the arrow heads are scaled by.
	 * @param Thickness The line thickness to draw with.
	 * @param SegmentNum The number of segments used to draw each point.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read and drawn successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 5, ReturnDisplayName = "Success", AutoCreateRefTerm = "RelativeTransform"))
	static UE_API bool DrawDebugTrajectoryControl(const FDebugDrawer& Drawer, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FTransform& RelativeTransform = FTransform(), const FLinearColor DrawColor = FLinearColor::Red, const float DrawArrowLength = 25.0f, const float PointRadius = 5.0f, const float ArrowHeadScale = 1.0f, const float Thickness = 0.0f, const int32 SegmentNum = 8, const FName Tag = TEXT("TrajectoryControl"));

	/**
	 * Draws the trajectory held by a location trajectory control as a series of points.
	 *
	 * @param Drawer The debug drawer to draw with.
	 * @param Object The Control Object.
	 * @param Element The location trajectory control object element to draw.
	 * @param RelativeTransform The transform the stored trajectory is put back into. Pass the same transform used during Make to draw in world space.
	 * @param DrawColor The color to draw with.
	 * @param PointRadius The radius of each sample's point.
	 * @param Thickness The line thickness to draw with.
	 * @param SegmentNum The number of segments used to draw each point.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read and drawn successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 5, ReturnDisplayName = "Success", AutoCreateRefTerm = "RelativeTransform"))
	static UE_API bool DrawDebugLocationTrajectoryControl(const FDebugDrawer& Drawer, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FTransform& RelativeTransform = FTransform(), const FLinearColor DrawColor = FLinearColor::Red, const float PointRadius = 5.0f, const float Thickness = 0.0f, const int32 SegmentNum = 8, const FName Tag = TEXT("LocationTrajectoryControl"));

	/**
	 * Draws the chosen option of a named exclusive discrete control as text.
	 *
	 * @param Drawer The debug drawer to draw with.
	 * @param Object The Control Object.
	 * @param Element The named exclusive discrete control object element to draw.
	 * @param Label The label drawn in front of the chosen option.
	 * @param Location The location to draw the text at.
	 * @param Rotation The rotation to draw the text with.
	 * @param Scale The size of the text.
	 * @param DrawColor The color to draw with.
	 * @param Thickness The line thickness to draw with.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read and drawn successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 8, ReturnDisplayName = "Success", AutoCreateRefTerm = "Location, Rotation"))
	static UE_API bool DrawDebugNamedExclusiveDiscreteControl(const FDebugDrawer& Drawer, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Label, const FVector& Location, const FRotator& Rotation, const float Scale = 10.0f, const FLinearColor DrawColor = FLinearColor::Red, const float Thickness = 0.0f, const FName Tag = TEXT("NamedExclusiveDiscreteControl"));

	/**
	 * Draws the chosen options of a named inclusive discrete control as text.
	 *
	 * @param Drawer The debug drawer to draw with.
	 * @param Object The Control Object.
	 * @param Element The named inclusive discrete control object element to draw.
	 * @param Label The label drawn in front of the chosen options.
	 * @param Location The location to draw the text at.
	 * @param Rotation The rotation to draw the text with.
	 * @param Scale The size of the text.
	 * @param DrawColor The color to draw with.
	 * @param Thickness The line thickness to draw with.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read and drawn successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 8, ReturnDisplayName = "Success", AutoCreateRefTerm = "Location, Rotation"))
	static UE_API bool DrawDebugNamedInclusiveDiscreteControl(const FDebugDrawer& Drawer, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Label, const FVector& Location, const FRotator& Rotation, const float Scale = 10.0f, const FLinearColor DrawColor = FLinearColor::Red, const float Thickness = 0.0f, const FName Tag = TEXT("NamedInclusiveDiscreteControl"));

	/**
	 * Draws the names and values set in a named sparse control as text.
	 *
	 * @param Drawer The debug drawer to draw with.
	 * @param Object The Control Object.
	 * @param Element The named sparse control object element to draw.
	 * @param Label The label drawn in front of the names and values.
	 * @param Location The location to draw the text at.
	 * @param Rotation The rotation to draw the text with.
	 * @param Scale The size of the text.
	 * @param DrawColor The color to draw with.
	 * @param Thickness The line thickness to draw with.
	 * @param Tag The tag of the corresponding control. Must match the tag given during Make.
	 * @return true if the control was read and drawn successfully, otherwise false.
	 */
	UFUNCTION(BlueprintPure = false, Category = "AnimGen", meta = (AdvancedDisplay = 8, ReturnDisplayName = "Success", AutoCreateRefTerm = "Location, Rotation"))
	static UE_API bool DrawDebugNamedSparseControl(const FDebugDrawer& Drawer, const FAnimGenControlObject& Object, const FAnimGenControlObjectElement Element, const FName Label, const FVector& Location, const FRotator& Rotation, const float Scale = 10.0f, const FLinearColor DrawColor = FLinearColor::Red, const float Thickness = 0.0f, const FName Tag = TEXT("NamedSparseControl"));
};

#undef UE_API