// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Math/IntPoint.h"
#include "Math/Vector.h"
#include "Templates/SubclassOf.h"
#include "UObject/Object.h"
#include "UObject/SoftObjectPtr.h"

#include "GraphDslTestAsset.generated.h"

/** This UObject and its USTRUCTs back the built-in test domain. They are declared unconditionally
 * (no WITH_DEV_AUTOMATION_TESTS guard) because UnrealHeaderTool cannot see preprocessor guards
 * around reflected types; only the test-only domain logic is guarded. */

// Enum fixture with a hidden entry for schema-rendering tests.
UENUM()
enum class EGraphDslTestSchemaKind : uint8
{
	Alpha,
	Beta,
	Secret UMETA(Hidden),
};

// Nested struct fixture whose editable fields appear in the outer schema.
USTRUCT()
struct FGraphDslTestSchemaInner
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Test")
	int32 A = 0;

	UPROPERTY(EditAnywhere, Category = "Test")
	FVector B = FVector::ZeroVector;
};

// Covers the reflected property families supported by Schema::PropertyTypeForm.
USTRUCT()
struct FGraphDslTestSchemaProbe
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Test")
	bool bFlag = false;

	UPROPERTY(EditAnywhere, Category = "Test")
	int32 Count = 0;

	UPROPERTY(EditAnywhere, Category = "Test")
	float Alpha = 0.0f;

	UPROPERTY(EditAnywhere, Category = "Test")
	FString Label;

	UPROPERTY(EditAnywhere, Category = "Test")
	FName Id;

	UPROPERTY(EditAnywhere, Category = "Test")
	EGraphDslTestSchemaKind Kind = EGraphDslTestSchemaKind::Alpha;

	UPROPERTY(EditAnywhere, Category = "Test")
	FVector Offset = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, Category = "Test")
	FGraphDslTestSchemaInner Inner;

	UPROPERTY(EditAnywhere, Category = "Test")
	TArray<double> Weights;

	UPROPERTY(EditAnywhere, Category = "Test")
	TMap<FString, int32> Ranks;

	UPROPERTY(EditAnywhere, Category = "Test")
	TSoftObjectPtr<UObject> Ref;

	UPROPERTY(EditAnywhere, Instanced, Category = "Test")
	TObjectPtr<UObject> Inst;

	UPROPERTY(EditAnywhere, Category = "Test")
	TSubclassOf<UObject> MetaKind;
};

// Test node value stored as formatted DSL text to support every literal kind.
USTRUCT()
struct FTestDslNodeValue
{
	GENERATED_BODY()

	UPROPERTY()
	FString Key;

	// Formatted DSL value text, such as 5, "hello", or [1 2].
	UPROPERTY()
	FString ValueText;
};

// Test graph node with literal values, position, and an optional note.
USTRUCT()
struct FTestDslNode
{
	GENERATED_BODY()

	UPROPERTY()
	FString Name;

	// Opaque node ID assigned at creation and preserved across renames.
	UPROPERTY()
	FString Id;

	UPROPERTY()
	FString Type;

	UPROPERTY()
	TArray<FTestDslNodeValue> Values;

	UPROPERTY()
	FIntPoint Pos = FIntPoint::ZeroValue;

	UPROPERTY()
	FString Note;

	// The note bubble's pinned state (the :!pinned meta keyword). False is the implicit default.
	UPROPERTY()
	bool bPinned = false;
};

// Directed connection between two node pins.
USTRUCT()
struct FTestDslEdge
{
	GENERATED_BODY()

	UPROPERTY()
	FString SrcNode;

	UPROPERTY()
	FString SrcPin;

	UPROPERTY()
	FString DstNode;

	UPROPERTY()
	FString DstPin;
};

// Comment box rebuilt from a header and its following contiguous bind run.
USTRUCT()
struct FTestDslComment
{
	GENERATED_BODY()

	UPROPERTY()
	FString Text;

	UPROPERTY()
	TArray<FString> Nodes;
};

// One named `(Head Name ...)` entry used by the entry-aware test domain.
USTRUCT()
struct FTestDslEntry
{
	GENERATED_BODY()

	UPROPERTY()
	FString Head;

	UPROPERTY()
	FString Name;

	UPROPERTY()
	TArray<FTestDslNode> Nodes;

	UPROPERTY()
	TArray<FTestDslEdge> Edges;

	UPROPERTY()
	TArray<FTestDslComment> Comments;

	// Signature sections such as (returns ...), as inline DSL text; used only by the statement test domain.
	UPROPERTY()
	TArray<FString> Signature;
};

/** Minimal second asset type used to exercise two domains through one FGraphDslService instance.
 * Its dialect is a flat list of tagged strings with no edges or positions. */
UCLASS()
class UGraphDslSecondTestAsset : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY()
	TArray<FString> Tags;
};

// Minimal graph asset read and written by the test domain.
UCLASS()
class UGraphDslTestAsset : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY()
	TArray<FTestDslNode> Nodes;

	UPROPERTY()
	TArray<FTestDslEdge> Edges;

	UPROPERTY()
	TArray<FTestDslComment> Comments;

	// Used only by the entry-aware test domain; the flat test domain ignores it.
	UPROPERTY()
	TArray<FTestDslEntry> Entries;

	// Incremented on every mutation to exercise change-counter staleness detection.
	UPROPERTY()
	uint64 ChangeCounter = 0;

	// Returns the opaque ID for a test node name.
	static FString MakeInternalNodeId(const FString& Name)
	{
		return FString::Printf(TEXT("testid_%s"), *Name);
	}

	// Constructs a node with its ID derived from Name.
	static FTestDslNode MakeTestNode(const FString& Name, const FString& Type)
	{
		FTestDslNode Node;
		Node.Name = Name;
		Node.Type = Type;
		Node.Id = MakeInternalNodeId(Name);
		return Node;
	}

	// Resolves an opaque ID case-sensitively; bare names do not match.
	int32 FindNodeIndex(const FString& NodeId) const
	{
		return Nodes.IndexOfByPredicate([&NodeId](const FTestDslNode& Node)
		{
			return Node.Id.Equals(NodeId, ESearchCase::CaseSensitive);
		});
	}

	// Resolves an opaque ID to the plain node name stored in edges and emitted as DSL.
	FString FindNodeNameById(const FString& NodeId) const
	{
		const int32 Index = FindNodeIndex(NodeId);
		return Index != INDEX_NONE ? Nodes[Index].Name : FString();
	}
};
