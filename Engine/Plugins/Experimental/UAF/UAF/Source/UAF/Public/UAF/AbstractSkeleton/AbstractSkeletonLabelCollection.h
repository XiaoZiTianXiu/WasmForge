// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "AbstractSkeletonLabelCollection.generated.h"

#define UE_API UAF_API

USTRUCT(BlueprintType)
struct FUAFLabelGuid
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid Guid;

	void Regenerate();
	[[nodiscard]] UE_API bool IsValid() const;
	
	bool operator==(const FUAFLabelGuid& Other) const
	{
		return Guid == Other.Guid;
	}
};

USTRUCT()
struct FUAFLabel
{
	GENERATED_BODY()

	UPROPERTY()
	FUAFLabelGuid Guid;
	
	UPROPERTY()
	FName Label;

private:
	UPROPERTY()
	FSoftObjectPath TypePath;
	
	UPROPERTY(Transient)
	TObjectPtr<const UScriptStruct> TypeStruct;

public:
	UE_API bool Serialize(FArchive& Ar);

	UE_API FSoftObjectPath GetTypePath() const;
	UE_API TObjectPtr<const UScriptStruct> GetTypeStruct() const;

	void SetType(const UScriptStruct* InType);
};

template<>
struct TStructOpsTypeTraits<FUAFLabel> : public TStructOpsTypeTraitsBase2<FUAFLabel>
{
	enum
	{
		WithSerializer = true,
	};
};

UCLASS(MinimalAPI, BlueprintType)
class UAbstractSkeletonLabelCollection : public UObject
{
	GENERATED_BODY()

public:
	UE_API bool AddLabel(const FName InLabel, TNonNullPtr<const UScriptStruct> InType);

#if WITH_EDITOR
	// UObject implementation
	virtual void PostLoad() override;
	virtual void PostEditUndo() override;
	virtual void PostDuplicate(bool bDuplicateForPIE) override;

	UE_API bool MoveLabelBefore(const FUAFLabelGuid LabelToMove, const FUAFLabelGuid ExistingLabel);
	
	UE_API bool MoveLabelAfter(const FUAFLabelGuid LabelToMove, const FUAFLabelGuid ExistingLabel);
	
	UE_API bool SwapLabels(const FUAFLabelGuid LabelA, const FUAFLabelGuid LabelB);
	
	UE_API bool RenameLabel(const FUAFLabelGuid Label, const FName NewLabel);

	UE_API bool RemoveLabel(const FUAFLabelGuid InLabelGuid);

	UE_API bool SetLabelType(const FUAFLabelGuid Label, const UScriptStruct* NewType);
	
	[[nodiscard]] UE_API FDelegateHandle RegisterOnLabelsChanged(FSimpleMulticastDelegate::FDelegate&& InDelegate);
	UE_API bool UnregisterOnLabelsChanged(const FDelegateHandle InHandle);
#endif // WITH_EDITOR

	UE_API FName FindLabelName(const FUAFLabelGuid InLabelGuid) const; // O(n)
	UE_API const UScriptStruct* FindLabelType(const FUAFLabelGuid InLabelGuid) const; // O(n)

	UE_API bool HasLabel(FUAFLabelGuid InLabelGuid) const;
	UE_API bool HasLabel(FName InLabelName) const;

	UE_API TConstArrayView<FUAFLabel> GetLabels() const;

private:
	int32 FindLabelIndex(FUAFLabelGuid InLabelGuid) const; // O(n)
	int32 FindLabelIndex(FName InLabelName) const; // O(n)

	// Called internally whenever a change is made to the labels
	void OnLabelsChanged() const;
	
#if WITH_EDITORONLY_DATA
	UPROPERTY(meta = (DeprecatedProperty))
	TArray<FName> Labels_DEPRECATED;
#endif

	UPROPERTY()
	TArray<FUAFLabel> TypedLabels;

#if WITH_EDITOR
	FSimpleMulticastDelegate OnLabelsChangedDelegate;

	int32 SuppressOnLabelsChangedDelegate = 0;
#endif
};

#undef UE_API
