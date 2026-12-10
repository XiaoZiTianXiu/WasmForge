// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Scripting/BlackboardEditingSubsystem.h"

#include "AISystem.h"
#include "AssetRegistry/AssetData.h"
#include "Algo/Count.h"
#include "AssetScriptingUtils.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Bool.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Class.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Enum.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Float.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Int.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Name.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_NativeEnum.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Object.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Rotator.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_String.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Struct.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Vector.h"
#include "BehaviorTree/BlackboardAssetProvider.h"
#include "BehaviorTree/BlackboardData.h"
#include "BehaviorTreeDebugger.h"
#include "BehaviorTreeEditorModule.h"
#include "BehaviorTreeEditorUtils.h"
#include "Blueprint/BlueprintSupport.h"
#include "Engine/UserDefinedEnum.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/Optional.h"
#include "Misc/PackageName.h"
#include "ObjectTools.h"
#include "PropertyAccessCheck.h"
#include "Templates/ValueOrError.h"
#include "UObject/Class.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectAnnotation.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(BlackboardEditingSubsystem)

#define LOCTEXT_NAMESPACE "BlackboardEditingSubsystem"

namespace UE::BehaviorTreeEditor::Private
{
	FString JoinKeyNames(const TArray<FName>& Names)
	{
		return FString::JoinBy(Names, TEXT(", "), [](const FName& Name)
		{
			return Name.ToString();
		});
	}

	void AppendKeyNames(const UBlackboardData& Blackboard, TArray<FName>& OutNames)
	{
		OutNames.Reserve(OutNames.Num() + Blackboard.Keys.Num());
		for (const FBlackboardEntry& Entry : Blackboard.Keys)
		{
			OutNames.Add(Entry.EntryName);
		}
	}

	// the key names of Blackboard and then its parent chain
	FString JoinChainKeyNames(const UBlackboardData& Blackboard)
	{
		TArray<FName> Names;
		for (const UBlackboardData* It = &Blackboard; It; It = It->Parent)
		{
			AppendKeyNames(*It, Names);
		}
		return JoinKeyNames(Names);
	}

	// "A <- B <- C": Blackboard and its parent chain, root last
	FString DescribeChain(const UBlackboardData& Blackboard)
	{
		FString Chain;
		for (const UBlackboardData* It = &Blackboard; It; It = It->Parent)
		{
			Chain += Chain.IsEmpty() ? It->GetName() : TEXT(" <- ") + It->GetName();
		}
		return Chain;
	}

	// why KeyName cannot be removed, renamed or retyped: the AI system owns its persistent SelfActor key, an Actor Object key it re-adds
	// on every key update; unset otherwise
	TOptional<FString> FindPersistentKeyRefusal(FName KeyName)
	{
		if (KeyName == FBlackboard::KeySelf && GET_AI_CONFIG_VAR(bAddBlackboardSelfKey))
		{
			return FString::Printf(TEXT("key '%s' is the AI system's persistent key, which it manages and re-adds on every key update.")
				, *KeyName.ToString());
		}
		return {};
	}

	// why the user could not edit Blackboard: hidden or read-only in the content browser, or a play session;
	// unset when they could
	TOptional<FString> FindWriteRefusal(const UBlackboardData& Blackboard)
	{
		if (Blackboard.GetOutermost() != GetTransientPackage()
			&& AssetScriptingUtils::GetAssetAccess(Blackboard, /*bRequireWritable*/ true) != AssetScriptingUtils::EAssetAccess::Allowed)
		{
			return FString::Printf(TEXT("blackboard '%s' is hidden or read-only in this editor."), *Blackboard.GetName());
		}
		if (FBehaviorTreeDebugger::IsPIESimulating())
		{
			return FString::Printf(TEXT("blackboard '%s' cannot be edited while Play In Editor or Simulate runs."), *Blackboard.GetName());
		}
		return {};
	}

	// why Blackboard may not reference Object: the object belongs to no asset (a transient one, or a non-native class in the transient
	// package) while Blackboard is saved, or the asset reference filter the editor's pickers apply refuses it, a class picker checking a
	// non-native class, an asset picker the asset the object belongs to; unset when it may
	TOptional<FString> FindReferenceRefusal(const UBlackboardData& Blackboard, const UObject* Object)
	{
		// native classes, enums and structs live in compiled-in packages, which hold no asset and need none
		if (!Object || Object->GetPackage()->HasAnyPackageFlags(PKG_CompiledIn))
		{
			return {};
		}
		const UClass* Class = Cast<UClass>(Object);
		const UObject* Asset = Class ? Class : AssetScriptingUtils::GetOwningAsset(Object);
		if (!Asset || Asset->GetOutermost() == GetTransientPackage())
		{
			// a blackboard in the transient package is never saved either
			if (Blackboard.GetOutermost() == GetTransientPackage())
			{
				return {};
			}
			return FString::Printf(TEXT("blackboard '%s' cannot reference '%s': it belongs to no asset, so a saved blackboard would lose it.")
				, *Blackboard.GetName(), *Object->GetPathName());
		}
		if (Asset->GetPackage() == Blackboard.GetPackage())
		{
			return {};
		}
		FText Reason;
		if (AssetScriptingUtils::PassesAssetReferenceFilter(&Blackboard, FAssetData(Asset), &Reason))
		{
			return {};
		}
		return FString::Printf(TEXT("blackboard '%s' cannot reference '%s': %s")
			, *Blackboard.GetName(), *AssetScriptingUtils::ConvertToVirtualPath(*Asset), *Reason.ToString());
	}

	// why Default could not be picked as an Object key's default, whose editor picker lists assets only; unset when it could
	TOptional<FString> FindObjectDefaultRefusal(const UObject& Default)
	{
		// IsAsset also accepts an actor stored in its own external package, which the picker does not list
		if (!Default.IsAsset() || !Default.GetOuter()->IsA<UPackage>())
		{
			return FString::Printf(TEXT("'%s' is not an asset; the editor's picker offers assets only, not transient objects, actors or subobjects.")
				, *Default.GetPathName());
		}
		return {};
	}

	// why Class could not be picked as a Class key's default: the class viewer leaves out deprecated, superseded, hidden, placeholder,
	// skeleton and reinstancing classes, and the class property picker also those hidden from drop-downs; unset when it could
	TOptional<FString> FindClassDefaultRefusal(const UClass& Class)
	{
		if (Class.HasAnyClassFlags(CLASS_Deprecated | CLASS_NewerVersionExists | CLASS_Hidden | CLASS_HideDropDown)
			|| Class.GetOutermost() == GetTransientPackage()
			|| Class.GetName().StartsWith(TEXT("REINST"))
			|| FBlueprintSupport::IsClassPlaceholder(&Class)
			|| FKismetEditorUtilities::IsClassABlueprintSkeleton(&Class))
		{
			return FString::Printf(
				TEXT("class '%s' is not offered by the editor's class picker: it is deprecated, hidden, transient, or a Blueprint intermediate.")
				, *Class.GetName());
		}
		return {};
	}

	// the entry for KeyName in Blackboard's chain and the blackboard declaring it, or why there is none (lists the chain's keys)
	TValueOrError<TPair<const FBlackboardEntry*, const UBlackboardData*>, FString> FindKeyEntry(const UBlackboardData& Blackboard, FName KeyName)
	{
		const UBlackboardData* Owner = Blackboard.FindKeyOwner(KeyName);
		if (!Owner)
		{
			return MakeError(FString::Printf(TEXT("key '%s' not found in blackboard '%s' or its parent chain. Its keys: %s.")
				, *KeyName.ToString(), *Blackboard.GetName()
				, *JoinChainKeyNames(Blackboard)));
		}
		const FBlackboardEntry* Entry = Owner->Keys.FindByPredicate([KeyName](const FBlackboardEntry& Candidate)
		{
			return Candidate.EntryName == KeyName;
		});
		check(Entry);
		return MakeValue(MakeTuple(Entry, Owner));
	}

	// Blackboard's own entry for KeyName, or why there is none: unknown in the chain or inherited (names the owner)
	TValueOrError<FBlackboardEntry*, FString> FindOwnKeyEntry(UBlackboardData& Blackboard, FName KeyName)
	{
		TValueOrError<TPair<const FBlackboardEntry*, const UBlackboardData*>, FString> Found = FindKeyEntry(Blackboard, KeyName);
		if (Found.HasError())
		{
			return MakeError(Found.StealError());
		}
		if (Found.GetValue().Value != &Blackboard)
		{
			return MakeError(FString::Printf(TEXT("key '%s' is inherited from parent blackboard '%s'; edit it there.")
				, *KeyName.ToString(), *Found.GetValue().Value->GetName()));
		}
		// the entry lives in Blackboard's own Keys, which the caller edits
		return MakeValue(const_cast<FBlackboardEntry*>(Found.GetValue().Key));
	}

	// why Entry, declared by Owner, is not a Wanted key: its actual type is named; unset when it is one
	TOptional<FString> FindKeyTypeMismatch(const FBlackboardEntry& Entry, const UBlackboardData& Owner, const UClass& Wanted)
	{
		if (Entry.KeyType && Entry.KeyType->IsA(&Wanted))
		{
			return {};
		}
		return FString::Printf(TEXT("key '%s' of blackboard '%s' is %s, not a %s.")
			, *Entry.EntryName.ToString(), *Owner.GetName()
			, Entry.KeyType ? *FString::Printf(TEXT("a %s"), *Entry.KeyType->GetClass()->GetName()) : TEXT("typeless")
			, *Wanted.GetName());
	}

	// one blackboard edit that also records KeyType, a key-type object of the blackboard, for undo
	class FKeyTypeEdit
	{
	public:
		FKeyTypeEdit(UBlackboardData& Blackboard, UBlackboardKeyType& KeyType, const FText& TransactionDescription)
			: KeysEdit(Blackboard, TransactionDescription)
		{
			KeyType.SetFlags(RF_Transactional);
			KeyType.Modify();
		}

	private:
		FBlackboardKeysEdit KeysEdit;
	};

	// Enum, validated by the caller, becomes Key's enum; EnumName is what the key's EnumName field records for it
	void SetEnumKeyEnum(UBlackboardData& Blackboard, UBlackboardKeyType_Enum& Key, UEnum& Enum, const FString& EnumName)
	{
		FKeyTypeEdit Edit(Blackboard, Key, LOCTEXT("SetEnumKeyTypeTransaction", "Set Blackboard Enum Key Type"));
		Key.EnumType = &Enum;
		Key.EnumName = EnumName;
		Key.bIsEnumNameValid = !EnumName.IsEmpty();
		// the default value indexed the previous enum
		Key.DefaultValue = 0;
	}

	// Value becomes Key's default inside the edit scope; the key re-derives its value size and instancing from the struct
	void SetStructKeyDefault(UBlackboardData& Blackboard, UBlackboardKeyType_Struct& Key, FInstancedStruct&& Value)
	{
		FKeyTypeEdit Edit(Blackboard, Key, LOCTEXT("SetStructKeyDefaultTransaction", "Set Blackboard Struct Key Default"));
		Key.DefaultValue = MoveTemp(Value);
		FPropertyChangedEvent Changed(
			FindFieldChecked<FProperty>(UBlackboardKeyType_Struct::StaticClass(), GET_MEMBER_NAME_CHECKED(UBlackboardKeyType_Struct, DefaultValue)));
		Key.PostEditChangeProperty(Changed);
	}

	// the entries of Enum a key can be set to: all but its internal MAX entry
	int32 NumSelectableEntries(const UEnum& Enum)
	{
		return Enum.ContainsExistingMax() ? Enum.NumEnums() - 1 : Enum.NumEnums();
	}

	// the editor's enum pickers leave out entries with Hidden metadata
	bool IsHiddenEntry(const UEnum& Enum, int32 Index)
	{
		return Enum.HasMetaData(TEXT("Hidden"), Index);
	}

	FString JoinEnumEntries(const UEnum& Enum)
	{
		FString Entries;
		for (int32 Index = 0, Num = NumSelectableEntries(Enum); Index < Num; ++Index)
		{
			if (!IsHiddenEntry(Enum, Index))
			{
				Entries += (Entries.IsEmpty() ? TEXT("") : TEXT(", ")) + Enum.GetNameStringByIndex(Index);
			}
		}
		return Entries;
	}

	// the enum EnumName names, as the key's EnumName field resolves it (a short name finds the native enum first) but without
	// TryFindTypeSlow's warning and callstack for a short name; null when there is none
	UEnum* FindEnumByName(const FString& EnumName)
	{
		if (EnumName.IsEmpty() || EnumName == TEXT("None"))
		{
			return nullptr;
		}
		if (!FPackageName::IsShortPackageName(EnumName))
		{
			return FindObject<UEnum>(nullptr, EnumName, EFindObjectFlags::ExactClass);
		}
		return Cast<UEnum>(StaticFindFirstObject(UEnum::StaticClass(), EnumName
			, EFindFirstObjectOptions::ExactClass | EFindFirstObjectOptions::NativeFirst));
	}

	// why KeyType cannot type a key: null, abstract, or filtered out of the Blackboard editor's key type picker (the deprecated
	// NativeEnum); unset for a class the picker offers
	TOptional<FString> FindKeyClassRefusal(TSubclassOf<UBlackboardKeyType> KeyType)
	{
		if (!*KeyType || KeyType->HasAnyClassFlags(CLASS_Abstract))
		{
			return FString::Printf(TEXT("KeyType must be a concrete BlackboardKeyType class (got '%s')."), *GetNameSafe(*KeyType));
		}
		if (KeyType->HasAnyClassFlags(CLASS_HideDropDown) || !KeyType->HasAnyClassFlags(CLASS_EditInlineNew))
		{
			return FString::Printf(TEXT("key type class '%s' is not offered by the Blackboard editor."), *KeyType->GetName());
		}
		return {};
	}

	// Blackboard's own entry for KeyName, ready to edit; raises and returns null otherwise
	FBlackboardEntry* ResolveOwnKeyForEdit(const TCHAR* Function, UBlackboardData* Blackboard, FName KeyName)
	{
		if (!Blackboard)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s: Blackboard is null."), Function));
			return nullptr;
		}
		if (const TOptional<FString> Refusal = FindWriteRefusal(*Blackboard))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s: %s"), Function, *Refusal.GetValue()));
			return nullptr;
		}
		TValueOrError<FBlackboardEntry*, FString> Entry = FindOwnKeyEntry(*Blackboard, KeyName);
		if (Entry.HasError())
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s: %s"), Function, *Entry.GetError()));
			return nullptr;
		}
		return Entry.GetValue();
	}

	// the key-type object of Blackboard's own key KeyName as KeyTypeClass, ready to edit; raises and returns null otherwise
	template <typename KeyTypeClass>
	KeyTypeClass* ResolveOwnKeyTypeForEdit(const TCHAR* Function, UBlackboardData* Blackboard, FName KeyName)
	{
		FBlackboardEntry* Entry = ResolveOwnKeyForEdit(Function, Blackboard, KeyName);
		if (!Entry)
		{
			return nullptr;
		}
		if (const TOptional<FString> Mismatch = FindKeyTypeMismatch(*Entry, *Blackboard, *KeyTypeClass::StaticClass()))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s: %s"), Function, *Mismatch.GetValue()));
			return nullptr;
		}
		return CastChecked<KeyTypeClass>(Entry->KeyType);
	}

	// applies Edit to Blackboard's own key KeyName as KeyTypeClass, inside one blackboard edit; raises and changes nothing otherwise
	template <typename KeyTypeClass>
	void EditOwnKeyType(const TCHAR* Function, UBlackboardData* Blackboard, FName KeyName, const FText& TransactionDescription
		, TFunctionRef<void(KeyTypeClass&)> Edit)
	{
		KeyTypeClass* Key = ResolveOwnKeyTypeForEdit<KeyTypeClass>(Function, Blackboard, KeyName);
		if (!Key)
		{
			return;
		}
		FKeyTypeEdit KeyEdit(*Blackboard, *Key, TransactionDescription);
		Edit(*Key);
	}

	// what ApplyKeyType compares a script copy against, as transient duplicates of the key type it copies:
	// CopyAtLastApply holds each setting as the copy held it at its last apply of the setting (at creation if never applied), LiveBase
	// as the key held it then, PreApply as the key held it just before that apply; Applied names the settings this copy applied
	struct FScriptCopyOrigin
	{
		TWeakObjectPtr<UBlackboardKeyType> Live;
		TStrongObjectPtr<UBlackboardKeyType> CopyAtLastApply;
		TStrongObjectPtr<UBlackboardKeyType> LiveBase;
		TStrongObjectPtr<UBlackboardKeyType> PreApply;
		TSet<FName> Applied;

		bool IsDefault() const
		{
			return !CopyAtLastApply.IsValid();
		}
	};

	// one origin per script copy, dropped with the copy, which releases its duplicates
	FUObjectAnnotationSparse<FScriptCopyOrigin, /*bAutoRemove*/ true>& GetScriptCopyOrigins()
	{
		static FUObjectAnnotationSparse<FScriptCopyOrigin, true> Origins;
		return Origins;
	}

	// instanced subobjects compare by content, as each duplicate holds its own
	bool HaveSameValue(const FProperty& Property, const UObject& A, const UObject& B)
	{
		for (int32 Index = 0; Index < Property.ArrayDim; ++Index)
		{
			if (!Property.Identical_InContainer(&A, &B, Index, PPF_DeepCompareInstances))
			{
				return false;
			}
		}
		return true;
	}

	TStrongObjectPtr<UBlackboardKeyType> MakeBaseline(const UBlackboardKeyType& Live)
	{
		UBlackboardKeyType* Baseline = DuplicateObject<UBlackboardKeyType>(&Live, GetTransientPackage());
		Baseline->ClearFlags(RF_Transactional);
		Baseline->SetFlags(RF_Transient);
		return TStrongObjectPtr<UBlackboardKeyType>(Baseline);
	}

	// what script receives for KeyName's key type Live: an editable copy that ApplyKeyType writes back, named <KeyName>_ScriptCopy_<N>
	// RF_ArchetypeObject lets EditDefaultsOnly settings take script writes and makes the copy a template to IsTemplate checks;
	// TEDS and ODSC skip it as an untracked, transient object; a write that sends PreEditChange(FEditPropertyChain&), as
	// set_editor_property does, sets RF_Transactional on it, so such a write inside an open transaction records it there
	UBlackboardKeyType* MakeDetachedCopy(const UBlackboardKeyType& Live, FName KeyName)
	{
		const FName BaseName(*ObjectTools::SanitizeObjectName(KeyName.ToString() + TEXT("_ScriptCopy")));
		UBlackboardKeyType* Copy = DuplicateObject<UBlackboardKeyType>(
			&Live, GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), Live.GetClass(), BaseName));
		Copy->ClearFlags(RF_Transactional);
		Copy->SetFlags(RF_Transient | RF_ArchetypeObject);

		FScriptCopyOrigin Origin;
		// the origin only compares against the key type, never writes through this pointer
		Origin.Live = const_cast<UBlackboardKeyType*>(&Live);
		Origin.CopyAtLastApply = MakeBaseline(Live);
		Origin.LiveBase = MakeBaseline(Live);
		Origin.PreApply = MakeBaseline(Live);
		GetScriptCopyOrigins().AddAnnotation(Copy, MoveTemp(Origin));
		return Copy;
	}

	// why ApplyKeyType cannot write Property, an editable property changed on the script copy Copy, to the key: a setting with its own
	// setter, one edit-const, template-disabled, transient, deprecated or instanced, or one the property editor would not let the user
	// edit in Copy's final state (CanEditChange and EditCondition, evaluated on the copy so a toggle and the value it enables can change
	// together); unset when it can
	TOptional<FString> FindApplyRefusal(const FProperty& Property, const UBlackboardKeyType& Copy)
	{
		const FString Name = Property.GetName();
		if (Property.HasMetaData(TEXT("ScriptNoExport")))
		{
			return FString::Printf(TEXT("setting '%s' has its own setter on BlackboardEditingSubsystem."), *Name);
		}
		// EnumType, which the key resolves from EnumName in no PostEditChangeProperty, would keep naming the old enum
		if (Property.GetOwnerClass() == UBlackboardKeyType_NativeEnum::StaticClass()
			&& Property.GetFName() == GET_MEMBER_NAME_CHECKED(UBlackboardKeyType_NativeEnum, EnumName))
		{
			return FString::Printf(TEXT("setting '%s' of the deprecated NativeEnum key type cannot be applied; retype the key to Enum."), *Name);
		}
		if (Property.HasAnyPropertyFlags(CPF_EditConst | CPF_DisableEditOnTemplate | CPF_Transient | CPF_Deprecated
				| CPF_InstancedReference | CPF_ContainsInstancedReference))
		{
			return FString::Printf(TEXT("'%s' is not an editable key-type setting, so a change to it cannot be applied."), *Name);
		}
		const UE::PropertyEditor::FPropertyAccessResult Access = UE::PropertyEditor::CheckCanSetProperty(&Copy, &Property);
		if (!Access.IsAllowed())
		{
			return Access.Denial == UE::PropertyEditor::EPropertyAccessDenial::DisabledByEditCondition
				? FString::Printf(TEXT("setting '%s' is disabled by its EditCondition '%s' in the copy's state."), *Name, *Access.Detail)
				: FString::Printf(TEXT("setting '%s' cannot be edited in the copy's state."), *Name);
		}
		return {};
	}

	// the key-type object of KeyName in Blackboard's chain as KeyTypeClass, for reading; raises and returns null otherwise
	template <typename KeyTypeClass>
	const KeyTypeClass* ResolveKeyTypeForRead(const TCHAR* Function, const UBlackboardData* Blackboard, FName KeyName)
	{
		if (!Blackboard)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s: Blackboard is null."), Function));
			return nullptr;
		}
		TValueOrError<TPair<const FBlackboardEntry*, const UBlackboardData*>, FString> Found = FindKeyEntry(*Blackboard, KeyName);
		if (Found.HasError())
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s: %s"), Function, *Found.GetError()));
			return nullptr;
		}
		if (const TOptional<FString> Mismatch = FindKeyTypeMismatch(*Found.GetValue().Key, *Found.GetValue().Value, *KeyTypeClass::StaticClass()))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s: %s"), Function, *Mismatch.GetValue()));
			return nullptr;
		}
		return CastChecked<KeyTypeClass>(Found.GetValue().Key->KeyType);
	}

	FBlackboardKeyInfo DescribeKey(const FBlackboardEntry& Entry, const UBlackboardData& Owner)
	{
		FBlackboardKeyInfo Info;
		Info.Name = Entry.EntryName;
		Info.KeyType = Entry.KeyType ? Entry.KeyType->GetClass() : nullptr;
		Info.bInstanceSynced = Entry.bInstanceSynced;
		Info.Description = Entry.EntryDescription;
		Info.Category = Entry.EntryCategory;
		// script gets the owner back as an asset to pass to the setters, which take it mutable
		Info.Owner = const_cast<UBlackboardData*>(&Owner);
		return Info;
	}

	// why KeyName cannot be declared by Blackboard: taken by Blackboard itself, by its parent chain, or by one of Derived, the blackboards
	// deriving from it (the chain duplicate UBlackboardData::IsValid rejects at runtime); unset when the name is free
	TOptional<FString> FindKeyNameCollision(const UBlackboardData& Blackboard, FName KeyName, TConstArrayView<UBlackboardData*> Derived)
	{
		if (const UBlackboardData* Owner = Blackboard.FindKeyOwner(KeyName))
		{
			return Owner == &Blackboard
				? FString::Printf(TEXT("key '%s' already exists in blackboard '%s'."), *KeyName.ToString(), *Blackboard.GetName())
				: FString::Printf(TEXT("key '%s' is inherited from parent blackboard '%s'.")
					, *KeyName.ToString(), *Owner->GetName());
		}

		for (const UBlackboardData* DerivedBlackboard : Derived)
		{
			if (DerivedBlackboard->FindKeyOwner(KeyName) == DerivedBlackboard)
			{
				return FString::Printf(TEXT("key '%s' is already declared by derived blackboard '%s'.")
					, *KeyName.ToString(), *DerivedBlackboard->GetName());
			}
		}

		return {};
	}

	// why Blackboard or one of Derived, the blackboards deriving from it, cannot take KeyCountChange more keys in its chain: the count would
	// reach FBlackboard::InvalidKey, the key ID UpdateKeyIDs and the key lookups check against; unset when every count stays below it
	TOptional<FString> FindKeyCapacityRefusal(const UBlackboardData& Blackboard, int32 KeyCountChange, TConstArrayView<UBlackboardData*> Derived)
	{
		const int32 InvalidKey = static_cast<int32>(FBlackboard::InvalidKey);
		const auto Refuse = [InvalidKey, KeyCountChange](const UBlackboardData& Asset)
		{
			return FString::Printf(TEXT("blackboard '%s' would hold %d keys with its parent chain; a chain holds at most %d.")
				, *Asset.GetName(), Asset.GetNumKeys() + KeyCountChange, InvalidKey - 1);
		};
		if (Blackboard.GetNumKeys() + KeyCountChange >= InvalidKey)
		{
			return Refuse(Blackboard);
		}
		for (const UBlackboardData* DerivedBlackboard : Derived)
		{
			if (DerivedBlackboard->GetNumKeys() + KeyCountChange >= InvalidKey)
			{
				return Refuse(*DerivedBlackboard);
			}
		}
		return {};
	}

	// why the game's UBlackboardData::OnUpdateKeys handlers would undo Edit of Blackboard's own keys: afterwards Gone, unless None, is among
	// them again, or Wanted, unless None, is not; unset when neither
	TOptional<FString> FindKeyUpdateRefusal(const UBlackboardData& Blackboard, TFunctionRef<void(TArray<FBlackboardEntry>&)> Edit, FName Gone
		, FName Wanted)
	{
		// the handlers run on a transient duplicate, so Blackboard and its derived blackboards are not touched
		UBlackboardData* DryRun = DuplicateObject<UBlackboardData>(&Blackboard, GetTransientPackage()
			, MakeUniqueObjectName(GetTransientPackage(), UBlackboardData::StaticClass(), *(Blackboard.GetName() + TEXT("_KeyUpdateDryRun"))));
		DryRun->ClearFlags(RF_Public | RF_Standalone | RF_Transactional);
		DryRun->SetFlags(RF_Transient);
		Edit(DryRun->Keys);
		DryRun->UpdateParentKeys();
		const auto Declares = [DryRun](FName KeyName)
		{
			return DryRun->Keys.ContainsByPredicate([KeyName](const FBlackboardEntry& Entry) { return Entry.EntryName == KeyName; });
		};
		const bool bGoneIsBack = !Gone.IsNone() && Declares(Gone);
		const bool bWantedIsDropped = !Wanted.IsNone() && !Declares(Wanted);
		// until collected, a duplicate keeping Blackboard's parent would pass for a derived blackboard of that parent
		DryRun->Parent = nullptr;
		DryRun->MarkAsGarbage();

		if (bGoneIsBack)
		{
			return FString::Printf(TEXT("key '%s' is a persistent key: the game's key update handlers (UBlackboardData::OnUpdateKeys) re-add it.")
				, *Gone.ToString());
		}
		if (bWantedIsDropped)
		{
			return FString::Printf(
				TEXT("key name '%s' is reserved: the game's key update handlers (UBlackboardData::OnUpdateKeys) drop such a key from '%s'.")
				, *Wanted.ToString(), *Blackboard.GetName());
		}
		return {};
	}

	bool PassesStructReferenceFilter(const UBlackboardData& Blackboard, const UScriptStruct& Struct, const void* Memory, FText& OutReason
		, FAssetData& OutRefusedAsset);

	// AssetScriptingUtils::PassesAssetReferenceFilter for each element of Property, a fixed-size array's included, in Container, and for
	// the payload of an element that is an FInstancedStruct, which that filter does not enter
	bool PassesReferenceFilter(const UBlackboardData& Blackboard, const FProperty& Property, const void* Container, FText& OutReason
		, FAssetData& OutRefusedAsset)
	{
		const FStructProperty* StructProperty = CastField<FStructProperty>(&Property);
		const bool bIsInstancedStruct = StructProperty && StructProperty->Struct == TBaseStructure<FInstancedStruct>::Get();
		for (int32 Index = 0; Index < Property.ArrayDim; ++Index)
		{
			const void* Value = Property.ContainerPtrToValuePtr<void>(Container, Index);
			if (!AssetScriptingUtils::PassesAssetReferenceFilter(&Blackboard, Property, Value, &OutReason, &OutRefusedAsset))
			{
				return false;
			}
			const FInstancedStruct* Instanced = bIsInstancedStruct ? static_cast<const FInstancedStruct*>(Value) : nullptr;
			if (Instanced && Instanced->GetScriptStruct()
				&& !PassesStructReferenceFilter(Blackboard, *Instanced->GetScriptStruct(), Instanced->GetMemory(), OutReason, OutRefusedAsset))
			{
				return false;
			}
		}
		return true;
	}

	// PassesReferenceFilter for each field of Struct in the struct value at Memory
	bool PassesStructReferenceFilter(const UBlackboardData& Blackboard, const UScriptStruct& Struct, const void* Memory, FText& OutReason
		, FAssetData& OutRefusedAsset)
	{
		for (TFieldIterator<FProperty> It(&Struct); It; ++It)
		{
			if (!PassesReferenceFilter(Blackboard, **It, Memory, OutReason, OutRefusedAsset))
			{
				return false;
			}
		}
		return true;
	}
}

UBlackboardKeyType* UBlackboardEditingSubsystem::AddKey(
	UBlackboardData* Blackboard
	, FName KeyName
	, TSubclassOf<UBlackboardKeyType> KeyType
	, bool bInstanceSynced)
{
	using namespace UE::BehaviorTreeEditor;

	if (!Blackboard)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("AddKey: Blackboard is null."));
		return nullptr;
	}
	if (const TOptional<FString> Refusal = Private::FindWriteRefusal(*Blackboard))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("AddKey: ") + Refusal.GetValue());
		return nullptr;
	}
	if (KeyName.IsNone())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("AddKey: KeyName is None."));
		return nullptr;
	}
	if (const TOptional<FString> Refusal = Private::FindKeyClassRefusal(KeyType))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("AddKey: ") + Refusal.GetValue());
		return nullptr;
	}
	const TArray<UBlackboardData*> Derived = LoadDerivedBlackboards(*Blackboard);
	if (const TOptional<FString> Collision = Private::FindKeyNameCollision(*Blackboard, KeyName, Derived))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("AddKey: ") + Collision.GetValue());
		return nullptr;
	}
	if (const TOptional<FString> Refusal = Private::FindKeyCapacityRefusal(*Blackboard, /*KeyCountChange*/ 1, Derived))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("AddKey: ") + Refusal.GetValue());
		return nullptr;
	}

	UBlackboardKeyType* NewKeyType = nullptr;
	{
		FBlackboardKeysEdit Edit(*Blackboard, LOCTEXT("AddKeyTransaction", "Add Blackboard Entry"));

		FBlackboardEntry& Entry = Blackboard->Keys.AddDefaulted_GetRef();
		Entry.EntryName = KeyName;
		Entry.bInstanceSynced = bInstanceSynced;
		Entry.KeyType = NewObject<UBlackboardKeyType>(Blackboard, *KeyType, NAME_None, RF_Transactional);
		NewKeyType = Entry.KeyType;
	}
	return Private::MakeDetachedCopy(*NewKeyType, KeyName);
}

void UBlackboardEditingSubsystem::RemoveKey(UBlackboardData* Blackboard, FName KeyName)
{
	using namespace UE::BehaviorTreeEditor;

	const FBlackboardEntry* Entry = Private::ResolveOwnKeyForEdit(TEXT("RemoveKey"), Blackboard, KeyName);
	if (!Entry)
	{
		return;
	}
	const int32 KeyIndex = static_cast<int32>(Entry - Blackboard->Keys.GetData());

	if (const TOptional<FString> Refusal = Private::FindPersistentKeyRefusal(KeyName))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("RemoveKey: ") + Refusal.GetValue());
		return;
	}
	if (const TOptional<FString> Refusal = Private::FindKeyUpdateRefusal(*Blackboard
		, [KeyIndex](TArray<FBlackboardEntry>& Keys) { Keys.RemoveAt(KeyIndex); }, /*Gone*/ KeyName, /*Wanted*/ NAME_None))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("RemoveKey: ") + Refusal.GetValue());
		return;
	}

	FBlackboardKeysEdit Edit(*Blackboard, LOCTEXT("RemoveKeyTransaction", "Delete Blackboard Entry"));
	Blackboard->Keys.RemoveAt(KeyIndex);
}

UBlackboardKeyType* UBlackboardEditingSubsystem::CopyKey(UBlackboardData* Source, FName KeyName, UBlackboardData* Target, FName NewName)
{
	using namespace UE::BehaviorTreeEditor;

	if (!Source || !Target)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("CopyKey: Source and Target blackboards are required."));
		return nullptr;
	}
	if (const TOptional<FString> Refusal = Private::FindWriteRefusal(*Target))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("CopyKey: ") + Refusal.GetValue());
		return nullptr;
	}
	TValueOrError<TPair<const FBlackboardEntry*, const UBlackboardData*>, FString> Found = Private::FindKeyEntry(*Source, KeyName);
	if (Found.HasError())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("CopyKey: ") + Found.GetError());
		return nullptr;
	}
	const FBlackboardEntry* SourceEntry = Found.GetValue().Key;
	const UBlackboardData* Owner = Found.GetValue().Value;
	if (NewName.IsNone() && Source == Target)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("CopyKey: a copy of '%s' within blackboard '%s' needs a NewName."), *KeyName.ToString(), *Source->GetName()));
		return nullptr;
	}
	const FName CopyName = NewName.IsNone() ? KeyName : NewName;
	const TArray<UBlackboardData*> Derived = LoadDerivedBlackboards(*Target);
	if (const TOptional<FString> Collision = Private::FindKeyNameCollision(*Target, CopyName, Derived))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("CopyKey: ") + Collision.GetValue());
		return nullptr;
	}
	if (const TOptional<FString> Refusal = Private::FindKeyCapacityRefusal(*Target, /*KeyCountChange*/ 1, Derived))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("CopyKey: ") + Refusal.GetValue());
		return nullptr;
	}
	if (!SourceEntry->KeyType)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("CopyKey: key '%s' of blackboard '%s' has no type to copy."), *KeyName.ToString(), *Owner->GetName()));
		return nullptr;
	}
	FText ReferenceRefusal;
	FAssetData RefusedAsset;
	for (TFieldIterator<FProperty> It(SourceEntry->KeyType->GetClass()); It; ++It)
	{
		if (!Private::PassesReferenceFilter(*Target, **It, SourceEntry->KeyType.Get(), ReferenceRefusal, RefusedAsset))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("CopyKey: blackboard '%s' cannot reference '%s': %s")
				, *Target->GetName(), *AssetScriptingUtils::ConvertToVirtualPath(RefusedAsset.PackageName.ToString())
				, *ReferenceRefusal.ToString()));
			return nullptr;
		}
	}

	// the source entry may live in the array being appended to, so copy it before Add_GetRef can reallocate
	FBlackboardEntry Copy = *SourceEntry;
	Copy.EntryName = CopyName;

	UBlackboardKeyType* NewKeyType = nullptr;
	{
		FBlackboardKeysEdit Edit(*Target, LOCTEXT("CopyKeyTransaction", "Duplicate Blackboard Entry"));
		Copy.KeyType = DuplicateObject<UBlackboardKeyType>(Copy.KeyType, Target);
		Copy.KeyType->SetFlags(RF_Transactional);
		NewKeyType = Target->Keys.Add_GetRef(MoveTemp(Copy)).KeyType;
	}
	return Private::MakeDetachedCopy(*NewKeyType, CopyName);
}

void UBlackboardEditingSubsystem::RenameKey(UBlackboardData* Blackboard, FName OldName, FName NewName)
{
	using namespace UE::BehaviorTreeEditor;

	const FBlackboardEntry* Entry = Private::ResolveOwnKeyForEdit(TEXT("RenameKey"), Blackboard, OldName);
	if (!Entry)
	{
		return;
	}
	const int32 KeyIndex = static_cast<int32>(Entry - Blackboard->Keys.GetData());
	if (NewName.IsNone())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("RenameKey: NewName is None."));
		return;
	}
	if (const TOptional<FString> Refusal = Private::FindPersistentKeyRefusal(OldName))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("RenameKey: ") + Refusal.GetValue());
		return;
	}
	if (NewName.IsEqual(OldName, ENameCase::CaseSensitive))
	{
		return;
	}
	const TArray<UBlackboardData*> Derived = LoadDerivedBlackboards(*Blackboard);
	// a case-only rename keeps the same FName and so cannot collide with anything but itself
	const bool bCaseOnly = NewName == OldName;
	if (!bCaseOnly)
	{
		if (const TOptional<FString> Collision = Private::FindKeyNameCollision(*Blackboard, NewName, Derived))
		{
			UKismetSystemLibrary::RaiseScriptError(TEXT("RenameKey: ") + Collision.GetValue());
			return;
		}
	}
	if (const TOptional<FString> Refusal = Private::FindKeyUpdateRefusal(*Blackboard
		, [KeyIndex, NewName](TArray<FBlackboardEntry>& Keys) { Keys[KeyIndex].EntryName = NewName; }
		, /*Gone*/ bCaseOnly ? NAME_None : OldName, /*Wanted*/ NewName))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("RenameKey: ") + Refusal.GetValue());
		return;
	}

	// trees bound to a derived blackboard select this key through the chain, so they are renamed too;
	// loading before the transaction keeps untouched objects out of the undo buffer, as the editor's rename does
	TArray<const UBlackboardData*> Bound = { Blackboard };
	Bound.Append(Derived);
	const TArray<UObject*> Referencers = LoadBlackboardReferencers(Bound, /*bShowProgress*/ false);
	for (const UObject* Referencer : Referencers)
	{
		if (AssetScriptingUtils::GetAssetAccess(*Referencer, /*bRequireWritable*/ true) != AssetScriptingUtils::EAssetAccess::Allowed)
		{
			const IBlackboardAssetProvider* Provider = Cast<IBlackboardAssetProvider>(Referencer);
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("RenameKey: '%s' is bound to blackboard '%s' and is hidden or read-only in this editor.")
				, *Referencer->GetName(), *GetNameSafe(Provider ? Provider->GetBlackboardAsset() : nullptr)));
			return;
		}
	}
	if (!Blackboard->Keys.IsValidIndex(KeyIndex) || Blackboard->Keys[KeyIndex].EntryName != OldName)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("RenameKey: loading the trees bound to blackboard '%s' changed its keys; retry."), *Blackboard->GetName()));
		return;
	}

	FBlackboardKeysEdit Edit(*Blackboard, LOCTEXT("RenameKeyTransaction", "Rename Blackboard Entry"));
	Blackboard->Keys[KeyIndex].EntryName = NewName;
	RenameBlackboardKeyReferences(OldName, NewName, Referencers);
}

void UBlackboardEditingSubsystem::SetParent(UBlackboardData* Blackboard, UBlackboardData* Parent)
{
	using namespace UE::BehaviorTreeEditor;

	if (!Blackboard)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("SetParent: Blackboard is null."));
		return;
	}
	if (const TOptional<FString> Refusal = Private::FindWriteRefusal(*Blackboard))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("SetParent: ") + Refusal.GetValue());
		return;
	}
	if (Parent == Blackboard->Parent)
	{
		return;
	}
	if (const TOptional<FString> Refusal = Private::FindReferenceRefusal(*Blackboard, Parent))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("SetParent: ") + Refusal.GetValue());
		return;
	}
	if (Parent && (Parent == Blackboard || Parent->IsChildOf(*Blackboard)))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("SetParent: '%s' cannot be the parent of '%s': it would form a cycle (%s).")
			, *Parent->GetName(), *Blackboard->GetName(), *Private::DescribeChain(*Parent)));
		return;
	}
	if (Parent)
	{
		// every key the blackboard and its derived blackboards declare must be free in the new chain;
		// the blackboard's own persistent SelfActor key is dropped by UpdateParentKeys once it has a parent, so it is not a collision
		const bool bSelfKeyIsManaged = GET_AI_CONFIG_VAR(bAddBlackboardSelfKey);
		TArray<UBlackboardData*> Declaring = LoadDerivedBlackboards(*Blackboard);
		Declaring.Insert(Blackboard, 0);
		for (const UBlackboardData* Asset : Declaring)
		{
			for (const FBlackboardEntry& Entry : Asset->Keys)
			{
				if (bSelfKeyIsManaged && Asset == Blackboard && Entry.EntryName == FBlackboard::KeySelf)
				{
					continue;
				}
				if (const UBlackboardData* Owner = Parent->FindKeyOwner(Entry.EntryName))
				{
					UKismetSystemLibrary::RaiseScriptError(FString::Printf(
						TEXT("SetParent: key '%s' of blackboard '%s' is already declared by '%s' in the new parent chain.")
						, *Entry.EntryName.ToString(), *Asset->GetName(), *Owner->GetName()));
					return;
				}
			}
		}

		// UpdateParentKeys drops the blackboard's own keys the new chain declares, which past the check above can only be the SelfActor
		// key; clearing the parent never grows a chain, as the only key a root re-adds is the SelfActor key the chain it leaves holds
		const int32 DroppedOwnKeys = Algo::CountIf(Blackboard->Keys, [Parent](const FBlackboardEntry& Entry)
		{
			return Parent->FindKeyOwner(Entry.EntryName) != nullptr;
		});
		const int32 KeyCountChange = Parent->GetNumKeys() - (Blackboard->Parent ? Blackboard->Parent->GetNumKeys() : 0) - DroppedOwnKeys;
		if (const TOptional<FString> Refusal = Private::FindKeyCapacityRefusal(*Blackboard, KeyCountChange
			, TConstArrayView<UBlackboardData*>(Declaring).RightChop(1)))
		{
			UKismetSystemLibrary::RaiseScriptError(TEXT("SetParent: ") + Refusal.GetValue());
			return;
		}
	}

	FBlackboardKeysEdit Edit(*Blackboard, GET_MEMBER_NAME_CHECKED(UBlackboardData, Parent), LOCTEXT("SetParentTransaction", "Set Blackboard Parent"));
	Blackboard->Parent = Parent;
}

UBlackboardData* UBlackboardEditingSubsystem::GetParent(UBlackboardData* Blackboard)
{
	if (!Blackboard)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("GetParent: Blackboard is null."));
		return nullptr;
	}
	return Blackboard->Parent;
}

void UBlackboardEditingSubsystem::SetEnumKeyType(UBlackboardData* Blackboard, FName KeyName, UEnum* Enum)
{
	using namespace UE::BehaviorTreeEditor;

	UBlackboardKeyType_Enum* Key = Private::ResolveOwnKeyTypeForEdit<UBlackboardKeyType_Enum>(TEXT("SetEnumKeyType"), Blackboard, KeyName);
	if (!Key)
	{
		return;
	}
	if (!Enum)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("SetEnumKeyType: an enum is required."));
		return;
	}
	if (const TOptional<FString> Reason = UBlackboardKeyType_Enum::ValidateEnumRange(Enum))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("SetEnumKeyType: ") + Reason.GetValue());
		return;
	}
	if (const TOptional<FString> Refusal = Private::FindReferenceRefusal(*Blackboard, Enum))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("SetEnumKeyType: ") + Refusal.GetValue());
		return;
	}

	// a C++ enum is recorded by name, as typing it into the key's EnumName field does; a user-defined enum asset leaves the name empty
	Private::SetEnumKeyEnum(*Blackboard, *Key, *Enum, Enum->IsA<UUserDefinedEnum>() ? FString() : Enum->GetName());
}

void UBlackboardEditingSubsystem::SetEnumKeyTypeByName(UBlackboardData* Blackboard, FName KeyName, const FString& EnumName)
{
	using namespace UE::BehaviorTreeEditor;

	UBlackboardKeyType_Enum* Key = Private::ResolveOwnKeyTypeForEdit<UBlackboardKeyType_Enum>(TEXT("SetEnumKeyTypeByName"), Blackboard, KeyName);
	if (!Key)
	{
		return;
	}
	UEnum* Enum = Private::FindEnumByName(EnumName);
	if (!Enum)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("SetEnumKeyTypeByName: no enum named '%s' was found."), *EnumName));
		return;
	}
	if (const TOptional<FString> Reason = UBlackboardKeyType_Enum::ValidateEnumRange(Enum))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("SetEnumKeyTypeByName: ") + Reason.GetValue());
		return;
	}
	if (const TOptional<FString> Refusal = Private::FindReferenceRefusal(*Blackboard, Enum))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("SetEnumKeyTypeByName: ") + Refusal.GetValue());
		return;
	}

	Private::SetEnumKeyEnum(*Blackboard, *Key, *Enum, Enum->GetName());
}

void UBlackboardEditingSubsystem::SetEnumKeyDefaultValue(UBlackboardData* Blackboard, FName KeyName, FName EntryName)
{
	using namespace UE::BehaviorTreeEditor;

	UBlackboardKeyType_Enum* Key = Private::ResolveOwnKeyTypeForEdit<UBlackboardKeyType_Enum>(TEXT("SetEnumKeyDefaultValue"), Blackboard, KeyName);
	if (!Key)
	{
		return;
	}
	if (!Key->EnumType)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("SetEnumKeyDefaultValue: key '%s' of blackboard '%s' holds no enum; set one with SetEnumKeyType first.")
			, *KeyName.ToString(), *Blackboard->GetName()));
		return;
	}
	const UEnum& Enum = *Key->EnumType;
	const int32 Index = Enum.GetIndexByName(EntryName);
	if (Index == INDEX_NONE || Index >= Private::NumSelectableEntries(Enum))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("SetEnumKeyDefaultValue: enum '%s' of key '%s' has no entry '%s'. Its entries: %s.")
			, *Enum.GetName(), *KeyName.ToString(), *EntryName.ToString(), *Private::JoinEnumEntries(Enum)));
		return;
	}
	if (Private::IsHiddenEntry(Enum, Index))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("SetEnumKeyDefaultValue: entry '%s' of enum '%s' is hidden, so the editor does not offer it. Its entries: %s.")
			, *EntryName.ToString(), *Enum.GetName(), *Private::JoinEnumEntries(Enum)));
		return;
	}
	// an enum set before it was validated, or grown since, can carry an entry the key cannot hold
	const int64 Value = Enum.GetValueByIndex(Index);
	if (Value < 0 || Value > TNumericLimits<UBlackboardKeyType_Enum::FDataType>::Max())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("SetEnumKeyDefaultValue: entry '%s' of enum '%s' has value %s, outside the range an Enum key can hold [0, %d].")
			, *EntryName.ToString(), *Enum.GetName(), *LexToString(Value), int32(TNumericLimits<UBlackboardKeyType_Enum::FDataType>::Max())));
		return;
	}

	Private::FKeyTypeEdit Edit(*Blackboard, *Key, LOCTEXT("SetEnumKeyDefaultValueTransaction", "Set Blackboard Enum Key Default"));
	Key->DefaultValue = static_cast<uint8>(Value);
}

UEnum* UBlackboardEditingSubsystem::GetEnumKeyType(UBlackboardData* Blackboard, FName KeyName)
{
	using namespace UE::BehaviorTreeEditor;

	const UBlackboardKeyType_Enum* Key = Private::ResolveKeyTypeForRead<UBlackboardKeyType_Enum>(TEXT("GetEnumKeyType"), Blackboard, KeyName);
	return Key ? Key->EnumType.Get() : nullptr;
}

FName UBlackboardEditingSubsystem::GetEnumKeyDefaultValue(UBlackboardData* Blackboard, FName KeyName)
{
	using namespace UE::BehaviorTreeEditor;

	const UBlackboardKeyType_Enum* Key =
		Private::ResolveKeyTypeForRead<UBlackboardKeyType_Enum>(TEXT("GetEnumKeyDefaultValue"), Blackboard, KeyName);
	if (!Key || !Key->EnumType)
	{
		return NAME_None;
	}
	const int32 Index = Key->EnumType->GetIndexByValue(Key->DefaultValue);
	return Index != INDEX_NONE && Index < Private::NumSelectableEntries(*Key->EnumType) ? Key->EnumType->GetNameByIndex(Index) : NAME_None;
}

FBlackboardKeyInfo UBlackboardEditingSubsystem::GetKeyInfo(UBlackboardData* Blackboard, FName KeyName)
{
	using namespace UE::BehaviorTreeEditor;

	if (!Blackboard)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("GetKeyInfo: Blackboard is null."));
		return {};
	}
	TValueOrError<TPair<const FBlackboardEntry*, const UBlackboardData*>, FString> Found = Private::FindKeyEntry(*Blackboard, KeyName);
	if (Found.HasError())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("GetKeyInfo: ") + Found.GetError());
		return {};
	}
	return Private::DescribeKey(*Found.GetValue().Key, *Found.GetValue().Value);
}

TArray<FBlackboardKeyInfo> UBlackboardEditingSubsystem::GetKeys(UBlackboardData* Blackboard, bool bIncludeInherited)
{
	using namespace UE::BehaviorTreeEditor;

	TArray<FBlackboardKeyInfo> Keys;
	if (!Blackboard)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("GetKeys: Blackboard is null."));
		return Keys;
	}
	for (const UBlackboardData* It = Blackboard; It; It = bIncludeInherited ? It->Parent.Get() : nullptr)
	{
		Keys.Reserve(Keys.Num() + It->Keys.Num());
		for (const FBlackboardEntry& Entry : It->Keys)
		{
			Keys.Add(Private::DescribeKey(Entry, *It));
		}
	}
	return Keys;
}

UBlackboardKeyType* UBlackboardEditingSubsystem::GetKeyType(UBlackboardData* Blackboard, FName KeyName)
{
	using namespace UE::BehaviorTreeEditor;

	if (!Blackboard)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("GetKeyType: Blackboard is null."));
		return nullptr;
	}
	TValueOrError<TPair<const FBlackboardEntry*, const UBlackboardData*>, FString> Found = Private::FindKeyEntry(*Blackboard, KeyName);
	if (Found.HasError())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("GetKeyType: ") + Found.GetError());
		return nullptr;
	}
	const UBlackboardKeyType* Live = Found.GetValue().Key->KeyType;
	return Live ? Private::MakeDetachedCopy(*Live, KeyName) : nullptr;
}

UBlackboardKeyType* UBlackboardEditingSubsystem::GetLiveKeyTypeUnsafe(const UBlackboardData* Blackboard, FName KeyName)
{
	using namespace UE::BehaviorTreeEditor;

	if (!Blackboard)
	{
		return nullptr;
	}
	TValueOrError<TPair<const FBlackboardEntry*, const UBlackboardData*>, FString> Found = Private::FindKeyEntry(*Blackboard, KeyName);
	return Found.HasValue() ? Found.GetValue().Key->KeyType.Get() : nullptr;
}

bool UBlackboardEditingSubsystem::ApplyKeyType(UBlackboardData* Blackboard, FName KeyName, UBlackboardKeyType* Edited)
{
	using namespace UE::BehaviorTreeEditor;

	FBlackboardEntry* Entry = Private::ResolveOwnKeyForEdit(TEXT("ApplyKeyType"), Blackboard, KeyName);
	if (!Entry)
	{
		return false;
	}
	if (!Edited)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("ApplyKeyType: Edited is null."));
		return false;
	}
	Private::FScriptCopyOrigin Origin = Private::GetScriptCopyOrigins().GetAnnotation(Edited);
	if (Origin.IsDefault())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("ApplyKeyType: '%s' is not a key type copy GetKeyType, AddKey, CopyKey or SetKeyType returned."), *Edited->GetName()));
		return false;
	}
	UBlackboardKeyType* Live = Entry->KeyType;
	if (!Live || Origin.Live.Get() != Live)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("ApplyKeyType: '%s' is not a copy of the type key '%s' of blackboard '%s' holds now; it copies another key, or the key ")
			TEXT("was retyped since. Get a new copy with GetKeyType."), *Edited->GetName(), *KeyName.ToString(), *Blackboard->GetName()));
		return false;
	}

	// every check runs before the first write, so a refusal leaves the key untouched
	TArray<FProperty*> ToWrite;
	for (TFieldIterator<FProperty> It(Live->GetClass()); It; ++It)
	{
		FProperty* Property = *It;
		// derived state such as the copy's own PostEditChangeProperty computed: never written, the key recomputes its own
		if (!Property->HasAnyPropertyFlags(CPF_Edit))
		{
			continue;
		}
		const bool bApplied = Origin.Applied.Contains(Property->GetFName());
		const bool bEdited = !Private::HaveSameValue(*Property, *Edited, *Origin.CopyAtLastApply);
		if ((!bEdited && !bApplied) || Private::HaveSameValue(*Property, *Live, *Edited))
		{
			continue;
		}
		// a key back at its value from before this copy's last apply of the setting is taken as that apply undone, provided that
		// apply changed the key; one its PostEditChangeProperty normalised back to the old value changed nothing to undo
		const bool bLastApplyUndone = bApplied && Private::HaveSameValue(*Property, *Live, *Origin.PreApply)
			&& !Private::HaveSameValue(*Property, *Origin.LiveBase, *Origin.PreApply);
		// a copy pushes only its own edits: a setting unchanged since its last apply is written again only after that apply was
		// undone, and an external change or a PostEditChangeProperty normalisation of it is kept
		if (!bEdited && !bLastApplyUndone)
		{
			continue;
		}
		if (const TOptional<FString> Refusal = Private::FindApplyRefusal(*Property, *Edited))
		{
			UKismetSystemLibrary::RaiseScriptError(TEXT("ApplyKeyType: ") + Refusal.GetValue());
			return false;
		}
		if (!bLastApplyUndone && !Private::HaveSameValue(*Property, *Live, *Origin.LiveBase))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("ApplyKeyType: setting '%s' of key '%s' was changed on the key since '%s' was made or last applied; ")
				TEXT("get a new copy with GetKeyType."), *Property->GetName(), *KeyName.ToString(), *Edited->GetName()));
			return false;
		}
		FText ReferenceRefusal;
		FAssetData RefusedAsset;
		if (!Private::PassesReferenceFilter(*Blackboard, *Property, Edited, ReferenceRefusal, RefusedAsset))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("ApplyKeyType: blackboard '%s' cannot reference '%s': %s")
				, *Blackboard->GetName(), *AssetScriptingUtils::ConvertToVirtualPath(RefusedAsset.PackageName.ToString())
				, *ReferenceRefusal.ToString()));
			return false;
		}
		ToWrite.Add(Property);
	}
	if (ToWrite.IsEmpty())
	{
		return false;
	}

	{
		Private::FKeyTypeEdit Edit(*Blackboard, *Live, LOCTEXT("ApplyKeyTypeTransaction", "Apply Blackboard Key Type Settings"));
		for (FProperty* Property : ToWrite)
		{
			Property->CopyCompleteValue_InContainer(Origin.PreApply.Get(), Live);
			Live->PreEditChange(Property);
			Property->CopyCompleteValue_InContainer(Live, Edited);
			FPropertyChangedEvent Changed(Property, EPropertyChangeType::ValueSet);
			Live->PostEditChangeProperty(Changed);
			Property->CopyCompleteValue_InContainer(Origin.LiveBase.Get(), Live);
			Property->CopyCompleteValue_InContainer(Origin.CopyAtLastApply.Get(), Edited);
			Origin.Applied.Add(Property->GetFName());
		}
	}
	Private::GetScriptCopyOrigins().AddAnnotation(Edited, MoveTemp(Origin));
	return true;
}

UBlackboardKeyType* UBlackboardEditingSubsystem::SetKeyType(UBlackboardData* Blackboard, FName KeyName, TSubclassOf<UBlackboardKeyType> KeyType)
{
	using namespace UE::BehaviorTreeEditor;

	FBlackboardEntry* Entry = Private::ResolveOwnKeyForEdit(TEXT("SetKeyType"), Blackboard, KeyName);
	if (!Entry)
	{
		return nullptr;
	}
	if (const TOptional<FString> Refusal = Private::FindPersistentKeyRefusal(KeyName))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("SetKeyType: ") + Refusal.GetValue());
		return nullptr;
	}
	if (const TOptional<FString> Refusal = Private::FindKeyClassRefusal(KeyType))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("SetKeyType: ") + Refusal.GetValue());
		return nullptr;
	}

	UBlackboardKeyType* NewKeyType = nullptr;
	{
		FBlackboardKeysEdit Edit(*Blackboard, LOCTEXT("SetKeyTypeTransaction", "Change Blackboard Entry Type"));
		Entry->KeyType = NewObject<UBlackboardKeyType>(Blackboard, *KeyType, NAME_None, RF_Transactional);
		NewKeyType = Entry->KeyType;
	}
	return Private::MakeDetachedCopy(*NewKeyType, KeyName);
}

void UBlackboardEditingSubsystem::SetKeyInstanceSynced(UBlackboardData* Blackboard, FName KeyName, bool bInstanceSynced)
{
	using namespace UE::BehaviorTreeEditor;

	FBlackboardEntry* Entry = Private::ResolveOwnKeyForEdit(TEXT("SetKeyInstanceSynced"), Blackboard, KeyName);
	if (!Entry)
	{
		return;
	}
	// every controller writes its own pawn into the persistent key; synced, all instances would share one
	if (const TOptional<FString> Refusal = Private::FindPersistentKeyRefusal(KeyName))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("SetKeyInstanceSynced: ") + Refusal.GetValue());
		return;
	}
	if (Entry->bInstanceSynced == bInstanceSynced)
	{
		return;
	}

	FBlackboardKeysEdit Edit(*Blackboard, LOCTEXT("SetKeyInstanceSyncedTransaction", "Set Blackboard Entry Instance Synced"));
	Entry->bInstanceSynced = bInstanceSynced;
}

void UBlackboardEditingSubsystem::SetKeyDescription(UBlackboardData* Blackboard, FName KeyName, const FString& Description)
{
	using namespace UE::BehaviorTreeEditor;

	FBlackboardEntry* Entry = Private::ResolveOwnKeyForEdit(TEXT("SetKeyDescription"), Blackboard, KeyName);
	if (!Entry || Entry->EntryDescription.Equals(Description, ESearchCase::CaseSensitive))
	{
		return;
	}

	FBlackboardKeysEdit Edit(*Blackboard, LOCTEXT("SetKeyDescriptionTransaction", "Set Blackboard Entry Description"));
	Entry->EntryDescription = Description;
}

void UBlackboardEditingSubsystem::SetKeyCategory(UBlackboardData* Blackboard, FName KeyName, FName Category)
{
	using namespace UE::BehaviorTreeEditor;

	FBlackboardEntry* Entry = Private::ResolveOwnKeyForEdit(TEXT("SetKeyCategory"), Blackboard, KeyName);
	if (!Entry || Entry->EntryCategory.IsEqual(Category, ENameCase::CaseSensitive))
	{
		return;
	}

	FBlackboardKeysEdit Edit(*Blackboard, LOCTEXT("SetKeyCategoryTransaction", "Set Blackboard Entry Category"));
	Entry->EntryCategory = Category;
}

void UBlackboardEditingSubsystem::SetBoolKeyDefaultValue(UBlackboardData* Blackboard, FName KeyName, bool Default)
{
	UE::BehaviorTreeEditor::Private::EditOwnKeyType<UBlackboardKeyType_Bool>(TEXT("SetBoolKeyDefaultValue"), Blackboard, KeyName
		, LOCTEXT("SetBoolKeyDefaultValueTransaction", "Set Blackboard Bool Key Default"), [Default](UBlackboardKeyType_Bool& Key)
		{
			Key.bDefaultValue = Default;
		});
}

void UBlackboardEditingSubsystem::SetIntKeyDefaultValue(UBlackboardData* Blackboard, FName KeyName, int32 Default)
{
	UE::BehaviorTreeEditor::Private::EditOwnKeyType<UBlackboardKeyType_Int>(TEXT("SetIntKeyDefaultValue"), Blackboard, KeyName
		, LOCTEXT("SetIntKeyDefaultValueTransaction", "Set Blackboard Int Key Default"), [Default](UBlackboardKeyType_Int& Key)
		{
			Key.DefaultValue = Default;
		});
}

void UBlackboardEditingSubsystem::SetFloatKeyDefaultValue(UBlackboardData* Blackboard, FName KeyName, float Default)
{
	UE::BehaviorTreeEditor::Private::EditOwnKeyType<UBlackboardKeyType_Float>(TEXT("SetFloatKeyDefaultValue"), Blackboard, KeyName
		, LOCTEXT("SetFloatKeyDefaultValueTransaction", "Set Blackboard Float Key Default"), [Default](UBlackboardKeyType_Float& Key)
		{
			Key.DefaultValue = Default;
		});
}

void UBlackboardEditingSubsystem::SetStringKeyDefaultValue(UBlackboardData* Blackboard, FName KeyName, const FString& Default)
{
	UE::BehaviorTreeEditor::Private::EditOwnKeyType<UBlackboardKeyType_String>(TEXT("SetStringKeyDefaultValue"), Blackboard, KeyName
		, LOCTEXT("SetStringKeyDefaultValueTransaction", "Set Blackboard String Key Default"), [&Default](UBlackboardKeyType_String& Key)
		{
			Key.DefaultValue = Default;
		});
}

void UBlackboardEditingSubsystem::SetNameKeyDefaultValue(UBlackboardData* Blackboard, FName KeyName, FName Default)
{
	UE::BehaviorTreeEditor::Private::EditOwnKeyType<UBlackboardKeyType_Name>(TEXT("SetNameKeyDefaultValue"), Blackboard, KeyName
		, LOCTEXT("SetNameKeyDefaultValueTransaction", "Set Blackboard Name Key Default"), [Default](UBlackboardKeyType_Name& Key)
		{
			Key.DefaultValue = Default;
		});
}

void UBlackboardEditingSubsystem::SetVectorKeyDefaultValue(
	UBlackboardData* Blackboard
	, FName KeyName
	, const FVector& Default
	, bool bUseDefaultValue)
{
	UE::BehaviorTreeEditor::Private::EditOwnKeyType<UBlackboardKeyType_Vector>(TEXT("SetVectorKeyDefaultValue"), Blackboard, KeyName
		, LOCTEXT("SetVectorKeyDefaultValueTransaction", "Set Blackboard Vector Key Default")
		, [&Default, bUseDefaultValue](UBlackboardKeyType_Vector& Key)
		{
			Key.DefaultValue = Default;
			Key.bUseDefaultValue = bUseDefaultValue;
		});
}

void UBlackboardEditingSubsystem::SetRotatorKeyDefaultValue(
	UBlackboardData* Blackboard
	, FName KeyName
	, const FRotator& Default
	, bool bUseDefaultValue)
{
	UE::BehaviorTreeEditor::Private::EditOwnKeyType<UBlackboardKeyType_Rotator>(TEXT("SetRotatorKeyDefaultValue"), Blackboard, KeyName
		, LOCTEXT("SetRotatorKeyDefaultValueTransaction", "Set Blackboard Rotator Key Default")
		, [&Default, bUseDefaultValue](UBlackboardKeyType_Rotator& Key)
		{
			Key.DefaultValue = Default;
			Key.bUseDefaultValue = bUseDefaultValue;
		});
}

UClass* UBlackboardEditingSubsystem::GetObjectKeyBaseClass(UBlackboardData* Blackboard, FName KeyName)
{
	using namespace UE::BehaviorTreeEditor;

	const UBlackboardKeyType_Object* Key =
		Private::ResolveKeyTypeForRead<UBlackboardKeyType_Object>(TEXT("GetObjectKeyBaseClass"), Blackboard, KeyName);
	return Key ? Key->BaseClass.Get() : nullptr;
}

UObject* UBlackboardEditingSubsystem::GetObjectKeyDefaultValue(UBlackboardData* Blackboard, FName KeyName)
{
	using namespace UE::BehaviorTreeEditor;

	const UBlackboardKeyType_Object* Key =
		Private::ResolveKeyTypeForRead<UBlackboardKeyType_Object>(TEXT("GetObjectKeyDefaultValue"), Blackboard, KeyName);
	return Key ? Key->DefaultValue.Get() : nullptr;
}

UClass* UBlackboardEditingSubsystem::GetClassKeyBaseClass(UBlackboardData* Blackboard, FName KeyName)
{
	using namespace UE::BehaviorTreeEditor;

	const UBlackboardKeyType_Class* Key =
		Private::ResolveKeyTypeForRead<UBlackboardKeyType_Class>(TEXT("GetClassKeyBaseClass"), Blackboard, KeyName);
	return Key ? Key->BaseClass.Get() : nullptr;
}

UClass* UBlackboardEditingSubsystem::GetClassKeyDefaultValue(UBlackboardData* Blackboard, FName KeyName)
{
	using namespace UE::BehaviorTreeEditor;

	const UBlackboardKeyType_Class* Key =
		Private::ResolveKeyTypeForRead<UBlackboardKeyType_Class>(TEXT("GetClassKeyDefaultValue"), Blackboard, KeyName);
	return Key ? Key->DefaultValue.Get() : nullptr;
}

void UBlackboardEditingSubsystem::SetObjectKeyBaseClass(UBlackboardData* Blackboard, FName KeyName, UClass* BaseClass)
{
	using namespace UE::BehaviorTreeEditor;

	UBlackboardKeyType_Object* Key = Private::ResolveOwnKeyTypeForEdit<UBlackboardKeyType_Object>(TEXT("SetObjectKeyBaseClass"), Blackboard, KeyName);
	if (!Key)
	{
		return;
	}
	if (const TOptional<FString> Refusal = Private::FindPersistentKeyRefusal(KeyName))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("SetObjectKeyBaseClass: ") + Refusal.GetValue());
		return;
	}
	if (!BaseClass)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("SetObjectKeyBaseClass: a base class is required."));
		return;
	}
	if (const TOptional<FString> Refusal = Private::FindReferenceRefusal(*Blackboard, BaseClass))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("SetObjectKeyBaseClass: ") + Refusal.GetValue());
		return;
	}

	Private::FKeyTypeEdit Edit(*Blackboard, *Key, LOCTEXT("SetObjectKeyBaseClassTransaction", "Set Blackboard Object Key Base Class"));
	Key->BaseClass = BaseClass;
	if (Key->DefaultValue && !Key->DefaultValue->IsA(BaseClass))
	{
		UE_LOGF(LogBehaviorTreeEditor, Display, "SetObjectKeyBaseClass: default '%ls' of key '%ls' is not a '%ls'; cleared."
			, *Key->DefaultValue->GetName(), *KeyName.ToString(), *BaseClass->GetName());
		Key->DefaultValue = nullptr;
	}
}

void UBlackboardEditingSubsystem::SetObjectKeyDefaultValue(UBlackboardData* Blackboard, FName KeyName, UObject* Default)
{
	using namespace UE::BehaviorTreeEditor;

	UBlackboardKeyType_Object* Key =
		Private::ResolveOwnKeyTypeForEdit<UBlackboardKeyType_Object>(TEXT("SetObjectKeyDefaultValue"), Blackboard, KeyName);
	if (!Key)
	{
		return;
	}
	if (Default && Key->BaseClass && !Default->IsA(Key->BaseClass))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("SetObjectKeyDefaultValue: '%s' is a '%s', not a '%s' as key '%s' requires.")
			, *Default->GetName(), *Default->GetClass()->GetName(), *Key->BaseClass->GetName(), *KeyName.ToString()));
		return;
	}
	if (const TOptional<FString> Refusal = Default ? Private::FindObjectDefaultRefusal(*Default) : TOptional<FString>())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("SetObjectKeyDefaultValue: ") + Refusal.GetValue());
		return;
	}
	if (const TOptional<FString> Refusal = Private::FindReferenceRefusal(*Blackboard, Default))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("SetObjectKeyDefaultValue: ") + Refusal.GetValue());
		return;
	}

	Private::FKeyTypeEdit Edit(*Blackboard, *Key, LOCTEXT("SetObjectKeyDefaultValueTransaction", "Set Blackboard Object Key Default"));
	Key->DefaultValue = Default;
}

void UBlackboardEditingSubsystem::SetClassKeyBaseClass(UBlackboardData* Blackboard, FName KeyName, UClass* BaseClass)
{
	using namespace UE::BehaviorTreeEditor;

	UBlackboardKeyType_Class* Key = Private::ResolveOwnKeyTypeForEdit<UBlackboardKeyType_Class>(TEXT("SetClassKeyBaseClass"), Blackboard, KeyName);
	if (!Key)
	{
		return;
	}
	if (!BaseClass)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("SetClassKeyBaseClass: a base class is required."));
		return;
	}
	if (const TOptional<FString> Refusal = Private::FindReferenceRefusal(*Blackboard, BaseClass))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("SetClassKeyBaseClass: ") + Refusal.GetValue());
		return;
	}

	Private::FKeyTypeEdit Edit(*Blackboard, *Key, LOCTEXT("SetClassKeyBaseClassTransaction", "Set Blackboard Class Key Base Class"));
	Key->BaseClass = BaseClass;
	if (Key->DefaultValue && !Key->DefaultValue->IsChildOf(BaseClass))
	{
		UE_LOGF(LogBehaviorTreeEditor, Display, "SetClassKeyBaseClass: default '%ls' of key '%ls' does not derive from '%ls'; cleared."
			, *Key->DefaultValue->GetName(), *KeyName.ToString(), *BaseClass->GetName());
		Key->DefaultValue = nullptr;
	}
}

void UBlackboardEditingSubsystem::SetClassKeyDefaultValue(UBlackboardData* Blackboard, FName KeyName, UClass* Default)
{
	using namespace UE::BehaviorTreeEditor;

	UBlackboardKeyType_Class* Key = Private::ResolveOwnKeyTypeForEdit<UBlackboardKeyType_Class>(TEXT("SetClassKeyDefaultValue"), Blackboard, KeyName);
	if (!Key)
	{
		return;
	}
	if (Default && Key->BaseClass && !Default->IsChildOf(Key->BaseClass))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("SetClassKeyDefaultValue: '%s' does not derive from '%s' as key '%s' requires.")
			, *Default->GetName(), *Key->BaseClass->GetName(), *KeyName.ToString()));
		return;
	}
	if (const TOptional<FString> Refusal = Default ? Private::FindClassDefaultRefusal(*Default) : TOptional<FString>())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("SetClassKeyDefaultValue: ") + Refusal.GetValue());
		return;
	}
	if (const TOptional<FString> Refusal = Private::FindReferenceRefusal(*Blackboard, Default))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("SetClassKeyDefaultValue: ") + Refusal.GetValue());
		return;
	}

	Private::FKeyTypeEdit Edit(*Blackboard, *Key, LOCTEXT("SetClassKeyDefaultValueTransaction", "Set Blackboard Class Key Default"));
	Key->DefaultValue = Default;
}

UScriptStruct* UBlackboardEditingSubsystem::GetStructKeyType(UBlackboardData* Blackboard, FName KeyName)
{
	using namespace UE::BehaviorTreeEditor;

	const UBlackboardKeyType_Struct* Key = Private::ResolveKeyTypeForRead<UBlackboardKeyType_Struct>(TEXT("GetStructKeyType"), Blackboard, KeyName);
	// FInstancedStruct only hands out a const struct type; script takes the type object non-const
	return Key ? const_cast<UScriptStruct*>(Key->DefaultValue.GetScriptStruct()) : nullptr;
}

FInstancedStruct UBlackboardEditingSubsystem::GetStructKeyDefaultValue(UBlackboardData* Blackboard, FName KeyName)
{
	using namespace UE::BehaviorTreeEditor;

	const UBlackboardKeyType_Struct* Key =
		Private::ResolveKeyTypeForRead<UBlackboardKeyType_Struct>(TEXT("GetStructKeyDefaultValue"), Blackboard, KeyName);
	return Key ? Key->DefaultValue : FInstancedStruct();
}

void UBlackboardEditingSubsystem::SetStructKeyType(UBlackboardData* Blackboard, FName KeyName, UScriptStruct* Struct)
{
	using namespace UE::BehaviorTreeEditor;

	UBlackboardKeyType_Struct* Key = Private::ResolveOwnKeyTypeForEdit<UBlackboardKeyType_Struct>(TEXT("SetStructKeyType"), Blackboard, KeyName);
	if (!Key)
	{
		return;
	}
	if (!Struct)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("SetStructKeyType: a struct is required."));
		return;
	}
	if (Key->DefaultValue.GetScriptStruct() == Struct)
	{
		return;
	}
	if (const TOptional<FString> Refusal = Private::FindReferenceRefusal(*Blackboard, Struct))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("SetStructKeyType: ") + Refusal.GetValue());
		return;
	}

	Private::SetStructKeyDefault(*Blackboard, *Key, FInstancedStruct(Struct));
}

void UBlackboardEditingSubsystem::SetStructKeyDefaultValue(UBlackboardData* Blackboard, FName KeyName, const FInstancedStruct& Default)
{
	using namespace UE::BehaviorTreeEditor;

	UBlackboardKeyType_Struct* Key =
		Private::ResolveOwnKeyTypeForEdit<UBlackboardKeyType_Struct>(TEXT("SetStructKeyDefaultValue"), Blackboard, KeyName);
	if (!Key)
	{
		return;
	}
	const UScriptStruct* KeyStruct = Key->DefaultValue.GetScriptStruct();
	if (!KeyStruct)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("SetStructKeyDefaultValue: key '%s' of blackboard '%s' holds no struct; set one with SetStructKeyType first.")
			, *KeyName.ToString(), *Blackboard->GetName()));
		return;
	}
	if (Default.GetScriptStruct() != KeyStruct)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("SetStructKeyDefaultValue: the default is %s, not a '%s' as key '%s' requires.")
			, Default.GetScriptStruct() ? *FString::Printf(TEXT("a '%s'"), *Default.GetScriptStruct()->GetName()) : TEXT("empty")
			, *KeyStruct->GetName(), *KeyName.ToString()));
		return;
	}
	FText ReferenceRefusal;
	FAssetData RefusedAsset;
	if (!Private::PassesStructReferenceFilter(*Blackboard, *KeyStruct, Default.GetMemory(), ReferenceRefusal, RefusedAsset))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("SetStructKeyDefaultValue: blackboard '%s' cannot reference '%s': %s")
			, *Blackboard->GetName(), *AssetScriptingUtils::ConvertToVirtualPath(RefusedAsset.PackageName.ToString())
			, *ReferenceRefusal.ToString()));
		return;
	}

	Private::SetStructKeyDefault(*Blackboard, *Key, FInstancedStruct(Default));
}

TArray<FName> UBlackboardEditingSubsystem::GetKeyNames(UBlackboardData* Blackboard, bool bIncludeInherited)
{
	using namespace UE::BehaviorTreeEditor;

	TArray<FName> Names;
	if (!Blackboard)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("GetKeyNames: Blackboard is null."));
		return Names;
	}

	Private::AppendKeyNames(*Blackboard, Names);
	if (bIncludeInherited)
	{
		for (const UBlackboardData* Parent = Blackboard->Parent; Parent; Parent = Parent->Parent)
		{
			Private::AppendKeyNames(*Parent, Names);
		}
	}
	return Names;
}

UBlackboardData* UBlackboardEditingSubsystem::GetKeyOwner(UBlackboardData* Blackboard, FName KeyName)
{
	using namespace UE::BehaviorTreeEditor;

	if (!Blackboard)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("GetKeyOwner: Blackboard is null."));
		return nullptr;
	}

	// the owner is a blackboard in Blackboard's mutable chain; script passes it on to the setters
	UBlackboardData* Owner = const_cast<UBlackboardData*>(Blackboard->FindKeyOwner(KeyName));
	if (!Owner)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("GetKeyOwner: key '%s' not found in blackboard '%s' or its parent chain. Its keys: %s.")
			, *KeyName.ToString(), *Blackboard->GetName(), *Private::JoinChainKeyNames(*Blackboard)));
		return nullptr;
	}
	return Owner;
}

bool UBlackboardEditingSubsystem::IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const
{
	return Provider->IsRestricted();
}

#undef LOCTEXT_NAMESPACE
