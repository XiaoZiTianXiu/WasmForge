// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "AssetRegistry/AssetData.h"
#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "ChooserPropertyAccess.h"
#include "StructUtils/InstancedStruct.h"
#include "Misc/Guid.h"
#include "ProxyAsset.h"
#include "ProxyTable.generated.h"

#define UE_API PROXYTABLE_API

USTRUCT()
struct FProxyStructOutput
{
	GENERATED_BODY()

	// Pre-parameter binding: a raw property access chain, which can only ever name a blueprint property. Converted into OutputBinding on load.
	UPROPERTY()
	FChooserStructPropertyBinding Binding_DEPRECATED;

	// Where Value is written. Held as a chooser parameter so that every registered FChooserParameterStructBase implementation is available here
	UPROPERTY(EditAnywhere, NoClear, Meta = (ExcludeBaseStruct, BaseStruct = "/Script/Chooser.ChooserParameterStructBase"), Category = "Data")
	FInstancedStruct OutputBinding;

	UPROPERTY(EditAnywhere, NoClear, Category = "Data")
	FInstancedStruct Value;

#if WITH_EDITORONLY_DATA
	// Moves a pre-parameter Binding into OutputBinding. Returns true if it converted anything.
	UE_API bool ConvertDeprecatedBinding();
#endif
};

USTRUCT()
struct FProxyEntry
{
	GENERATED_BODY()

	UE_API bool operator== (const FProxyEntry& Other) const;
	UE_API bool operator< (const FProxyEntry& Other) const;
	
	UPROPERTY(EditAnywhere, Category = "Data")
	TObjectPtr<UProxyAsset> Proxy;

	// temporarily leaving this property for backwards compatibility with old content which used FNames rather than UProxyAsset
	UPROPERTY(EditAnywhere, Category = "Data")
	FName Key;
	
	UPROPERTY(DisplayName="Value", EditAnywhere, NoClear, Meta = (ExcludeBaseStruct, BaseStruct = "/Script/Chooser.ObjectChooserBase"), Category = "Data")
	FInstancedStruct ValueStruct;

	UPROPERTY(EditAnywhere, NoClear, Category = "Data")
	TArray<FProxyStructOutput> OutputStructData;

	UPROPERTY(EditAnywhere, Category = "Data")
	FString Comment;

	UE_API const FGuid GetGuid() const;
};

#if WITH_EDITORONLY_DATA
inline uint32 GetTypeHash(const FProxyEntry& Entry) { return GetTypeHash(Entry.GetGuid()); }
#endif

USTRUCT()
struct FProxyTableGroup
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid GroupId;

	UPROPERTY()
	FString GroupName;

	UPROPERTY()
	TArray<FGuid> RowGuids;
};

DECLARE_MULTICAST_DELEGATE(FProxyTableChanged);

USTRUCT()
struct FRuntimeProxyValue
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<UProxyAsset> ProxyAsset;

	UPROPERTY()
	FInstancedStruct Value;

	UPROPERTY()
	TArray<FProxyStructOutput> OutputStructData;
};

/**
* EXPERIMENTAL: Table mapping of proxy assets to a specific asset.
*/
UCLASS(MinimalAPI, BlueprintType, Experimental)
class UProxyTable : public UObject
{
	GENERATED_UCLASS_BODY()
public:
	UProxyTable() {}
	UE_API virtual void BeginDestroy() override;

	UPROPERTY()
	TArray<FGuid> Keys;

	UPROPERTY()
	TArray<FRuntimeProxyValue> RuntimeValues;

	UE_API FObjectChooserBase::EIteratorStatus FindProxyObjectMulti(const FGuid& Key, FChooserEvaluationContext &Context, FObjectChooserBase::FObjectChooserIteratorCallback Callback) const;
	UE_API UObject* FindProxyObject(const FGuid& Key, FChooserEvaluationContext& Context) const;
	UE_API void FindProxyObject(const FGuid& Key, FChooserEvaluationContext& Context, TSoftObjectPtr<UObject>& Result) const;
	FObjectChooserBase::EIteratorStatus FindProxyObjectMulti(const FGuid& Key, FChooserEvaluationContext& Context,
	                                                         FObjectChooserBase::FObjectChooserSoftObjectIteratorCallback Callback) const;
	UE_API FObjectChooserBase::EIteratorStatus IterateProxyObjects(const FGuid& Key, FChooserEvaluationContext& Context, FObjectChooserBase::FObjectChooserIteratorCallback Callback) const;
	UE_API FObjectChooserBase::EIteratorStatus IterateProxyObjects(const FGuid& Key, FObjectChooserBase::FObjectChooserIteratorCallback Callback) const;

	UE_API virtual void PostLoad() override;
#if WITH_EDITORONLY_DATA
public:
	FProxyTableChanged OnProxyTableChanged;
	
	UPROPERTY(EditAnywhere, Category = "Hidden")
	TArray<FProxyEntry> Entries;
	
	UPROPERTY(EditAnywhere, Category = "Inheritance")
	TArray<TObjectPtr<UProxyTable>> InheritEntriesFrom;

	UFUNCTION()
	UE_API bool ResultAssetFilter(const FAssetData& AssetData);
	
	// Editor-only asset browser filters. The base struct lives in ProxyTableEditor (editor module),
	// which is always loaded when this property is accessed.
	UPROPERTY(EditAnywhere, Category = "Asset Browser Settings", Meta = (BaseStruct = "/Script/ProxyTableEditor.AssetBrowserFilterBase", ExcludeBaseStruct))
	TArray<FInstancedStruct> AssetBrowserFilters;

	UPROPERTY()
	TArray<FProxyTableGroup> Groups;

	UE_API virtual void PostTransacted(const FTransactionObjectEvent& TransactionEvent) override;
private:
	UE_API void BuildRuntimeData();
	TArray<TWeakObjectPtr<UProxyTable>> TableDependencies;
	TArray<TWeakObjectPtr<UProxyAsset>> ProxyDependencies;
#endif

};

#undef UE_API
