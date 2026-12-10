// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "BindableValue/UAFBindableTypes.h"
#include "UAFBindableArrayTestTypes.h"

#include "UAFBindableArrayTypeTests.generated.h"

// Fixtures for the array element-type restriction tests, driven through IPropertyRowGenerator (which
// runs the real FBindableValueCustomization on every member). The generator builds the whole object,
// so each scenario lives on its own UObject to keep one test's expected log messages from leaking
// into another's.

// Members that resolve a valid type: no errors expected.
UCLASS()
class UUAFBindableArrayCleanTestObject : public UObject
{
	GENERATED_BODY()

public:
	// Restricts elements to FTransformTrajectory (exact USTRUCT match).
	UPROPERTY(EditAnywhere, Category = "Test", meta = (BindableStructType = "/Script/Engine.TransformTrajectory"))
	TArray<FBindableStruct> TaggedStructs;

	// Restricts elements to AActor (IsChildOf -- subclasses permitted).
	UPROPERTY(EditAnywhere, Category = "Test", meta = (BindableObjectType = "/Script/Engine.Actor"))
	TArray<FBindableObject> TaggedObjects;

	// No tag: objects default to UObject and stay pickable, so this is valid (not an error).
	UPROPERTY(EditAnywhere, Category = "Test")
	TArray<FBindableObject> UntaggedObjects;
};

// FBindableStruct members that cannot resolve a type: each stays untyped and is flagged in the UI.
UCLASS()
class UUAFBindableUntypedStructTestObject : public UObject
{
	GENERATED_BODY()

public:
	// Single FBindableStruct with no constructor type and no tag.
	UPROPERTY(EditAnywhere, Category = "Test")
	FBindableStruct UntypedStruct;

	// Untagged array: elements are default-constructed with no type.
	UPROPERTY(EditAnywhere, Category = "Test")
	TArray<FBindableStruct> UntaggedStructs;
};

// Tag naming a type that does not exist: must not crash, element stays unrestricted, warning logged.
UCLASS()
class UUAFBindableBadTagTestObject : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "Test", meta = (BindableStructType = "/Script/Engine.ThisStructDoesNotExist"))
	TArray<FBindableStruct> BadTagStructs;
};

// FBindableObject members with and without an asset registry tag filter for the object picker.
UCLASS()
class UUAFBindableRequiredTagsTestObject : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "Test", meta = (RequiredAssetDataTags = "UAFTestKind=Wanted"))
	FBindableObject TaggedObject;

	// An element reads the tag from the array property
	UPROPERTY(EditAnywhere, Category = "Test", meta = (RequiredAssetDataTags = "UAFTestKind=Wanted"))
	TArray<FBindableObject> TaggedObjects;

	UPROPERTY(EditAnywhere, Category = "Test")
	FBindableObject UntaggedObject;
};

// FBindableBool members named as a bool property is named, for the name that their details panel row displays.
UCLASS()
class UUAFBindableBoolNameTestObject : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "Test")
	FBindableBool bPrefixedFlag;

	UPROPERTY(EditAnywhere, Category = "Test", meta = (DisplayName = "bKept Name"))
	FBindableBool bNamedFlag;

	// An element displays its index
	UPROPERTY(EditAnywhere, Category = "Test")
	TArray<FBindableBool> bFlags;

	UPROPERTY(EditAnywhere, Category = "Test")
	FBindableFloat bScale;
};

// FBindableContainer members: the constant bag must surface as fixed-layout value rows.
UCLASS()
class UUAFBindableContainerTestObject : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "Test")
	FBindableContainer Elements = FBindableContainer::Make<TArray<FUAFContainerElementStruct>>();
};
