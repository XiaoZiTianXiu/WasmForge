// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "RigVMCore/RigVMExecuteContext.h"
#include "Serialization/StructuredArchive.h"

#include "ControlRigAssetReference.generated.h"

#define UE_API CONTROLRIG_API

struct FControlRigAssetSoftReference;
struct FModularRigModel;
struct FRigVMExternalVariable;
class UControlRigRuntimeAsset;
class UControlRig;
class URigHierarchy;
struct FRigModuleSettings;
struct FRigVMVariant;

USTRUCT(BlueprintType)
struct FControlRigAssetStrongReference 
{
	GENERATED_BODY()
	
private:
	// Legacy
	UPROPERTY()
	TSubclassOf<UControlRig> BlueprintRigClass;
	
	UPROPERTY()
	TObjectPtr<UControlRigRuntimeAsset> ControlRigAsset;
	
public:
	
	FControlRigAssetStrongReference()
		: BlueprintRigClass(nullptr), ControlRigAsset(nullptr)
	{}
	
	UE_API FControlRigAssetStrongReference(UObject* InAsset);
	UE_API FControlRigAssetStrongReference(TSubclassOf<UControlRig> InClass);
	UE_API FControlRigAssetStrongReference(TObjectPtr<UControlRigRuntimeAsset> InRuntimeAsset);
	
	void Set(TSubclassOf<UControlRig> InClass) { BlueprintRigClass = InClass; ControlRigAsset = nullptr; }
	void Set(TObjectPtr<UControlRigRuntimeAsset> InAsset) { ControlRigAsset = InAsset; BlueprintRigClass= nullptr; }
	
	UE_API void Reset();
	
	TSubclassOf<UControlRig> GetBlueprintClass() const { return BlueprintRigClass; }
	TObjectPtr<UControlRigRuntimeAsset> GetControlRigAsset() const { return ControlRigAsset; }
	
	UE_API bool operator==(const FControlRigAssetStrongReference& InOtherValue) const;

	UE_API UControlRig* CreateInstance(UObject* InOuter, FName InName = NAME_None, EObjectFlags InFlags = RF_NoFlags) const;

	UE_API bool SerializeFromMismatchedTag(struct FPropertyTag const& Tag, FStructuredArchive::FSlot Slot);

	UE_API bool IsValid() const;
	UE_API FString GetName() const;
	UE_API FString GetPathName() const;
	UE_API FSoftObjectPath ToSoftObjectPath() const;
	UE_API UObject* Get() const;
	UE_API UStruct* GetVariablesStruct() const;
	UE_API uint8* GetVariablesMemory() const;

	/**
	 * Where an override on this asset's variables is rooted: the struct the path resolves against, the
	 * memory it walks, and the prefix that reaches the variables from there. Build paths as
	 * GetOverrideRootPath() + <path relative to the variables>, so callers never have to know which
	 * representation they hold. A blueprint rig reports its generated class, its CDO and no prefix; a
	 * blueprint-independent rig reports the runtime asset's class, the asset and "Variables->" - never
	 * the transient hash-named UPropertyBag behind the bag.
	 */
	UE_API const UStruct* GetOverrideOwnerStruct() const;
	UE_API uint8* GetOverrideSubjectMemory() const;
	UE_API const FString& GetOverrideRootPath() const;

	/**
	 * Rewrites an override path authored against another rig module so it addresses this asset's
	 * variables. The representations differ by more than the root prefix: a blueprint variable named
	 * 'Default IK' is sanitized to 'Default_IK' once it lives in a property bag, so a path cannot simply
	 * be re-prefixed. Returns an empty string when the leading variable has no counterpart here.
	 */
	UE_API FString ConvertOverridePath(const FString& InPath) const;
#if WITH_EDITORONLY_DATA
	UE_API UObject* GetEditorAsset() const;
#endif
	UE_API bool IsSourceOf(UObject* InObject) const;

	UE_API bool IsRigModule() const;
	UE_API bool IsModularRig() const;
	UE_API UClass* GetRigClass() const;
	UE_API const FRigModuleSettings& GetRigModuleSettings() const;
	UE_API const TArray<FName>& GetSupportedEvents() const;
	UE_API TArray<FRigVMExternalVariable> GetExternalVariables() const;
	UE_API FRigVMExtendedExecuteContext& GetRigVMExtendedExecuteContext() const;
	UE_API const FModularRigModel& GetModularRigModel() const;
	UE_API URigHierarchy* GetDefaultHierarchy() const;
	UE_API bool IsNative() const;
	UE_API void ForEachVariableProperty(TFunction<bool(const FProperty*)> PerVariableProperty);
	UE_API const FProperty* FindVariablePropertyByName(const FName& InName) const;
	UE_API FRigVMVariant GetVariant() const;
	
	friend uint32 GetTypeHash(const FControlRigAssetStrongReference& InSource);
};

template<>
struct TStructOpsTypeTraits<FControlRigAssetStrongReference> : public TStructOpsTypeTraitsBase2<FControlRigAssetStrongReference>
{
	enum
	{
		WithStructuredSerializeFromMismatchedTag = true,
	};
};


USTRUCT(BlueprintType)
struct FControlRigAssetSoftReference 
{
	GENERATED_BODY()
	
private:
	// Legacy
	UPROPERTY()
	TSoftClassPtr<UControlRig> BlueprintRigClass;
	
	UPROPERTY()
	TSoftObjectPtr<UControlRigRuntimeAsset> ControlRigAsset;
	
public:
	
	FControlRigAssetSoftReference()	{}
	
	UE_API FControlRigAssetSoftReference(UObject* InAsset);
	UE_API FControlRigAssetSoftReference(TSoftClassPtr<UControlRig> InClass);
	UE_API FControlRigAssetSoftReference(TSoftObjectPtr<UControlRigRuntimeAsset> InRuntimeAsset);
	/** A class path (a generated class ending in _C, or a native class in a script package) names the rig class; any other path names a runtime asset. */
	UE_API explicit FControlRigAssetSoftReference(const FSoftObjectPath& InAssetPath);
	
	void Set(TSoftClassPtr<UControlRig> InClass) { BlueprintRigClass = InClass; ControlRigAsset.Reset(); }
	void Set(TSoftObjectPtr<UControlRigRuntimeAsset> InAsset) { ControlRigAsset = InAsset; BlueprintRigClass.Reset(); }
	
	UE_API bool operator==(const FControlRigAssetSoftReference& InOtherValue) const;
	
	UE_API bool IsValid() const;
	UE_API UObject* Get() const;
	UE_API UObject* LoadSynchronous(bool bForceLoad = false) const;
	UE_API FString GetName() const;
	UE_API FString GetPathName() const;
	UE_API FSoftObjectPath ToSoftObjectPath() const;
	UE_API FRigVMVariant GetVariant() const;
	
	UE_API FControlRigAssetStrongReference LoadStrongReference(bool bForceLoad = false) const;

	UE_API bool SerializeFromMismatchedTag(struct FPropertyTag const& Tag, FStructuredArchive::FSlot Slot);

	friend uint32 GetTypeHash(const FControlRigAssetSoftReference& InSource);
};

template<>
struct TStructOpsTypeTraits<FControlRigAssetSoftReference> : public TStructOpsTypeTraitsBase2<FControlRigAssetSoftReference>
{
	enum
	{
		WithStructuredSerializeFromMismatchedTag = true,
	};
};


#undef UE_API