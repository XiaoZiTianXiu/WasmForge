// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GameplayCamerasEditorSubsystem.h"

#include "Misc/EngineVersionComparison.h"

// Matches the header: script access needs ToolsetCore and AssetScriptingUtils, which are new in 6.0.
#if UE_VERSION_NEWER_THAN_OR_EQUAL(6,0,0)

#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Build/CameraBuildStatus.h"
#include "Core/BaseCameraObject.h"
#include "Core/BaseCameraObjectReference.h"
#include "Core/CameraAsset.h"
#include "Core/CameraAssetReference.h"
#include "Core/CameraDirector.h"
#include "Core/CameraObjectInterface.h"
#include "Core/CameraRigAsset.h"
#include "Core/CameraVariableAssets.h"
#include "Core/CameraVariableCollection.h"
#include "GameplayCamerasEditorSubsystemScripting.h"
#include "IGameplayCamerasModule.h"
#include "Misc/Optional.h"
#include "Misc/StringOutputDevice.h"
#include "ObjectTools.h"
#include "ScopedTransaction.h"
#include "Sequencer/GameplayCameraParameterTracks.h"
#include "StructUtils/OverridablePropertyBag.h"
#include "StructUtils/PropertyBag.h"
#include "UObject/ObjectRedirector.h"
#include "UObject/Package.h"
#include "UObject/ReferencerFinder.h"
#include "UObject/UObjectHash.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "GameplayCamerasEditorSubsystemParameters"

namespace UE::Cameras::Private
{
	UCameraObjectInterfaceParameterBase* FindInterfaceParameter(const UBaseCameraObject& CameraObject, const FString& Name)
	{
		for (UCameraObjectInterfaceBlendableParameter* Parameter : CameraObject.Interface.BlendableParameters)
		{
			if (Parameter && Parameter->InterfaceParameterName == Name)
			{
				return Parameter;
			}
		}
		for (UCameraObjectInterfaceDataParameter* Parameter : CameraObject.Interface.DataParameters)
		{
			if (Parameter && Parameter->InterfaceParameterName == Name)
			{
				return Parameter;
			}
		}
		return nullptr;
	}
}

namespace UE::Cameras::Private::Parameters
{
	/** The camera rig or camera shake whose interface Asset is, or null after raising; camera assets are refused with RefusalForCameraAsset. */
	UBaseCameraObject* GetCameraObject(UObject* Asset, bool bForWriting, const TCHAR* RefusalForCameraAsset)
	{
		if (!Asset)
		{
			RaiseScriptingError(TEXT("Pass a camera rig or camera shake; got None"));
			return nullptr;
		}
		if (Asset->IsA<UCameraAsset>())
		{
			RaiseScriptingError(RefusalForCameraAsset);
			return nullptr;
		}
		UBaseCameraObject* CameraObject = Cast<UBaseCameraObject>(Asset);
		if (!CameraObject)
		{
			RaiseScriptingError(FString::Printf(TEXT("'%s' is not a camera rig or camera shake"), *Asset->GetName()));
			return nullptr;
		}
		return CheckScriptAccess(*CameraObject, bForWriting) ? CameraObject : nullptr;
	}

	/** Raises unless Asset is a camera rig, camera shake or camera asset scripts may access. */
	bool CheckParameterOwner(UObject* Asset, bool bForWriting)
	{
		if (!Asset)
		{
			RaiseScriptingError(TEXT("Pass a camera asset, camera rig or camera shake; got None"));
			return false;
		}
		if (!Asset->IsA<UCameraAsset>() && !Asset->IsA<UBaseCameraObject>())
		{
			RaiseScriptingError(FString::Printf(TEXT("'%s' is not a camera asset, camera rig or camera shake"), *Asset->GetName()));
			return false;
		}
		return CheckScriptAccess(*Asset, bForWriting);
	}

	void DirtyBuildStatus(UObject& Asset)
	{
		if (IHasCameraBuildStatus* Buildable = Cast<IHasCameraBuildStatus>(&Asset))
		{
			Buildable->DirtyBuildStatus();
		}
	}

	UCameraObjectInterfaceParameterBase* FindParameter(const UBaseCameraObject& CameraObject, const FString& Name)
	{
		return FindInterfaceParameter(CameraObject, Name);
	}

	UCameraAssetInterfaceParameter* FindParameter(const UCameraAsset& CameraAsset, const FString& Name)
	{
		const TObjectPtr<UCameraAssetInterfaceParameter>* Parameter = CameraAsset.Interface.Parameters.FindByPredicate(
			[&Name](const UCameraAssetInterfaceParameter* Candidate) { return Candidate && Candidate->InterfaceParameterName == Name; });
		return Parameter ? Parameter->Get() : nullptr;
	}

	/** The parameter of a camera rig, camera shake or camera asset, or null after raising. */
	UObject* FindParameterOrRaise(UObject& Asset, const FString& Name)
	{
		UObject* Parameter = nullptr;
		if (const UCameraAsset* CameraAsset = Cast<UCameraAsset>(&Asset))
		{
			Parameter = FindParameter(*CameraAsset, Name);
		}
		else if (const UBaseCameraObject* CameraObject = Cast<UBaseCameraObject>(&Asset))
		{
			Parameter = FindParameter(*CameraObject, Name);
		}
		if (!Parameter)
		{
			RaiseScriptingError(FString::Printf(TEXT("'%s' has no interface parameter '%s'; see GetCameraParameters"), *Asset.GetName(), *Name));
		}
		return Parameter;
	}

	/** Raises when the name is empty or another parameter already has it: scripts, references and getters find parameters by name. */
	bool CheckNewParameterName(const UObject& Asset, const FString& Name, bool bNameTaken)
	{
		if (Name.IsEmpty())
		{
			RaiseScriptingError(TEXT("Pass a parameter name"));
			return false;
		}
		// Built parameter definitions and camera asset parameter sources hold the name as an FName, where "None" means no name.
		if (FName(Name).IsNone())
		{
			RaiseScriptingError(TEXT("'None' cannot be a parameter name"));
			return false;
		}
		if (bNameTaken)
		{
			RaiseScriptingError(FString::Printf(TEXT("'%s' already has an interface parameter '%s'"), *Asset.GetName(), *Name));
			return false;
		}
		return true;
	}

	FString GetVariableTypeName(ECameraVariableType VariableType)
	{
		return StaticEnum<ECameraVariableType>()->GetNameStringByValue(static_cast<int64>(VariableType));
	}

	FString GetDataTypeName(ECameraContextDataType DataType)
	{
		return StaticEnum<ECameraContextDataType>()->GetNameStringByValue(static_cast<int64>(DataType));
	}

	void FillParameterType(FGameplayCameraParameterInfo& Info, const FCameraObjectInterfaceParameterDefinition& Definition)
	{
		if (Definition.ParameterType == ECameraObjectInterfaceParameterType::Blendable)
		{
			Info.Type = GetVariableTypeName(Definition.VariableType);
			Info.TypeObject = Definition.BlendableStructType;
		}
		else
		{
			Info.Type = GetDataTypeName(Definition.DataType);
			Info.TypeObject = Definition.DataTypeObject;
			Info.bIsArray = Definition.DataContainerType == ECameraContextDataContainerType::Array;
		}
	}

	/** The structs the blendable types hold, which the Parameters panel does not offer as data parameter types. */
	bool IsBlendableValueStruct(const UObject* TypeObject)
	{
		return TypeObject == TVariantStructure<FVector2f>::Get() || TypeObject == TBaseStructure<FVector2D>::Get()
			|| TypeObject == TVariantStructure<FVector3f>::Get() || TypeObject == TBaseStructure<FVector>::Get()
			|| TypeObject == TVariantStructure<FVector4f>::Get() || TypeObject == TBaseStructure<FVector4>::Get()
			|| TypeObject == TVariantStructure<FRotator3f>::Get() || TypeObject == TBaseStructure<FRotator>::Get()
			|| TypeObject == TVariantStructure<FTransform3f>::Get() || TypeObject == TBaseStructure<FTransform>::Get();
	}

	/** A parameter type as scripts name it, or unset after raising. Only the fields for its kind are meaningful. */
	TOptional<FCameraObjectInterfaceParameterDefinition> ParseParameterType(const FString& Type, UObject* TypeObject, bool bIsArray)
	{
		FCameraObjectInterfaceParameterDefinition Definition;

		const int64 VariableType = StaticEnum<ECameraVariableType>()->GetValueByNameString(Type);
		if (VariableType != INDEX_NONE && VariableType <= static_cast<int64>(ECameraVariableType::BlendableStruct))
		{
			Definition.ParameterType = ECameraObjectInterfaceParameterType::Blendable;
			Definition.VariableType = static_cast<ECameraVariableType>(VariableType);
			if (bIsArray)
			{
				RaiseScriptingError(TEXT("Blendable parameters cannot be arrays"));
				return {};
			}
			if (Definition.VariableType == ECameraVariableType::BlendableStruct)
			{
				const UScriptStruct* StructType = Cast<UScriptStruct>(TypeObject);
				const bool bIsBlendable = StructType && IGameplayCamerasModule::Get().GetBlendableStructs().ContainsByPredicate(
					[StructType](const UE::Cameras::FBlendableStructInfo& Info) { return Info.StructType == StructType; });
				if (!bIsBlendable)
				{
					RaiseScriptingError(FString::Printf(TEXT("'%s' is not a blendable struct type"), *GetNameSafe(TypeObject)));
					return {};
				}
				Definition.BlendableStructType = StructType;
			}
			else if (TypeObject)
			{
				RaiseScriptingError(FString::Printf(TEXT("%s parameters take no type object"), *Type));
				return {};
			}
			return Definition;
		}

		const int64 DataType = StaticEnum<ECameraContextDataType>()->GetValueByNameString(Type);
		if (DataType != INDEX_NONE && DataType < static_cast<int64>(ECameraContextDataType::Count))
		{
			Definition.ParameterType = ECameraObjectInterfaceParameterType::Data;
			Definition.DataType = static_cast<ECameraContextDataType>(DataType);
			Definition.DataContainerType = bIsArray ? ECameraContextDataContainerType::Array : ECameraContextDataContainerType::None;
			bool bTypeObjectMatches = true;
			switch (Definition.DataType)
			{
				case ECameraContextDataType::Name:
				case ECameraContextDataType::String:
					bTypeObjectMatches = TypeObject == nullptr;
					break;
				case ECameraContextDataType::Enum:
					bTypeObjectMatches = Cast<UEnum>(TypeObject) != nullptr;
					break;
				case ECameraContextDataType::Struct:
					bTypeObjectMatches = Cast<UScriptStruct>(TypeObject) != nullptr;
					if (bTypeObjectMatches && IsBlendableValueStruct(TypeObject))
					{
						RaiseScriptingError(FString::Printf(TEXT("'%s' values are blendable; add a parameter of the blendable type instead"), *TypeObject->GetName()));
						return {};
					}
					break;
				case ECameraContextDataType::Object:
				case ECameraContextDataType::Class:
					bTypeObjectMatches = Cast<UClass>(TypeObject) != nullptr;
					break;
				default:
					break;
			}
			if (!bTypeObjectMatches)
			{
				RaiseScriptingError(FString::Printf(TEXT("%s parameters need %s; got %s"), *Type,
					Definition.DataType == ECameraContextDataType::Enum ? TEXT("an enum")
					: Definition.DataType == ECameraContextDataType::Struct ? TEXT("a struct")
					: (Definition.DataType == ECameraContextDataType::Object || Definition.DataType == ECameraContextDataType::Class) ? TEXT("a class")
					: TEXT("no type object"),
					*GetNameSafe(TypeObject)));
				return {};
			}
			Definition.DataTypeObject = TypeObject;
			return Definition;
		}

		RaiseScriptingError(FString::Printf(TEXT("Unknown parameter type '%s'; use Boolean, Integer32, Float, Double, Vector2f, Vector2d, Vector3f, Vector3d, ")
			TEXT("Vector4f, Vector4d, Rotator3f, Rotator3d, Transform3f, Transform3d, BlendableStruct, Name, String, Enum, Struct, Object or Class"), *Type));
		return {};
	}

	/**
	 * The property a value text addresses and its memory: a camera parameter struct's Value, as its details panel row edits it,
	 * otherwise the property itself.
	 */
	const FProperty* GetValueProperty(const FProperty& Property, void* PropertyMemory, void*& OutValueMemory)
	{
		if (UE::Cameras::Internal::IsCameraParameterStruct(&Property))
		{
			if (const FProperty* ValueProperty = CastFieldChecked<const FStructProperty>(&Property)->Struct->FindPropertyByName(TEXT("Value")))
			{
				OutValueMemory = ValueProperty->ContainerPtrToValuePtr<void>(PropertyMemory);
				return ValueProperty;
			}
		}
		OutValueMemory = PropertyMemory;
		return &Property;
	}

	FString ExportValueText(const FProperty& Property, void* PropertyMemory)
	{
		void* ValueMemory = nullptr;
		const FProperty* ValueProperty = GetValueProperty(Property, PropertyMemory, ValueMemory);
		FString Text;
		ValueProperty->ExportTextItem_Direct(Text, ValueMemory, nullptr, nullptr, PPF_None);
		return Text;
	}

	/**
	 * Imports value text into the property, or leaves it unchanged and raises when the text is not a value of its type.
	 * With bApply false, only checks the text.
	 */
	bool ImportValueText(const FProperty& Property, void* PropertyMemory, const FString& Text, UObject* Owner, const FString& ParameterName, bool bApply = true)
	{
		void* ValueMemory = nullptr;
		const FProperty* ValueProperty = GetValueProperty(Property, PropertyMemory, ValueMemory);

		// Import into a copy so that text that fails halfway leaves the value as it was.
		void* Copy = FMemory::Malloc(ValueProperty->GetSize(), ValueProperty->GetMinAlignment());
		ValueProperty->InitializeValue(Copy);
		ValueProperty->CopyCompleteValue(Copy, ValueMemory);
		FStringOutputDevice Errors;
		const TCHAR* End = ValueProperty->ImportText_Direct(*Text, Copy, Owner, PPF_None, &Errors);
		while (End && FChar::IsWhitespace(*End))
		{
			++End;
		}
		bool bImported = End && *End == TEXT('\0') && Errors.IsEmpty();
		// An object path that does not resolve imports as None without an error.
		if (bImported)
		{
			if (const FObjectPropertyBase* ObjectProperty = CastField<const FObjectPropertyBase>(ValueProperty))
			{
				const FString Trimmed = Text.TrimStartAndEnd();
				bImported = ObjectProperty->GetObjectPropertyValue(Copy) != nullptr || Trimmed.IsEmpty() || Trimmed == TEXT("None");
			}
		}
		if (bImported && bApply)
		{
			ValueProperty->CopyCompleteValue(ValueMemory, Copy);
		}
		ValueProperty->DestroyValue(Copy);
		FMemory::Free(Copy);

		if (!bImported)
		{
			RaiseScriptingError(FString::Printf(TEXT("'%s' is not a %s value for '%s'"), *Text, *ValueProperty->GetCPPType(), *ParameterName));
		}
		return bImported;
	}

	/**
	 * The default value slot of a camera rig or camera shake parameter, as the details panel finds it (by the parameter's ID), or
	 * null after raising when the asset was not built since the parameter was added or retyped.
	 */
	const FPropertyBagPropertyDesc* FindDefaultValueDesc(UBaseCameraObject& CameraObject, const FString& Name)
	{
		const UCameraObjectInterfaceParameterBase* Parameter = FindParameter(CameraObject, Name);
		if (!Parameter)
		{
			RaiseScriptingError(FString::Printf(TEXT("'%s' has no interface parameter '%s'; see GetCameraParameters"), *CameraObject.GetName(), *Name));
			return nullptr;
		}
		FCameraObjectInterfaceParameterDefinition Current;
		Parameter->GetParameterDefinition(Current);
		const FCameraObjectInterfaceParameterDefinition* Built = CameraObject.GetParameterDefinitions().FindByPredicate(
			[&Parameter](const FCameraObjectInterfaceParameterDefinition& Candidate) { return Candidate.ParameterGuid == Parameter->GetGuid(); });
		const bool bIsBuilt = Built && Built->ParameterType == Current.ParameterType
			&& (Current.ParameterType == ECameraObjectInterfaceParameterType::Blendable
				? Built->VariableType == Current.VariableType && Built->BlendableStructType == Current.BlendableStructType
				: Built->DataType == Current.DataType && Built->DataContainerType == Current.DataContainerType && Built->DataTypeObject == Current.DataTypeObject);
		const FPropertyBagPropertyDesc* Desc = bIsBuilt ? CameraObject.GetDefaultParameters().FindPropertyDescByID(Parameter->GetGuid()) : nullptr;
		if (!Desc || !Desc->CachedProperty)
		{
			RaiseScriptingError(FString::Printf(TEXT("'%s' has no default value until '%s' is built; see BuildCameraAsset"), *Name, *CameraObject.GetName()));
			return nullptr;
		}
		return Desc;
	}

	/** A camera asset, camera rig or camera shake reference property of an object, through the API both reference kinds share. */
	struct FCameraReference
	{
		FStructProperty* Property = nullptr;
		FCameraAssetReference* CameraAssetReference = nullptr;
		FBaseCameraObjectReference* CameraObjectReference = nullptr;

		FInstancedOverridablePropertyBag& GetParameters() const
		{
			return CameraAssetReference ? CameraAssetReference->GetParameters() : CameraObjectReference->GetParameters();
		}
		void RebuildParametersIfNeeded() const
		{
			CameraAssetReference ? CameraAssetReference->RebuildParametersIfNeeded() : CameraObjectReference->RebuildParametersIfNeeded();
		}
		void RebuildParameters() const
		{
			CameraAssetReference ? CameraAssetReference->RebuildParameters() : CameraObjectReference->RebuildParameters();
		}
		/** The referenced asset's default values, which a parameter that is not overridden takes. */
		const FInstancedPropertyBag* GetReferencedDefaults() const
		{
			if (CameraAssetReference)
			{
				const UCameraAsset* CameraAsset = CameraAssetReference->GetCameraAsset();
				return CameraAsset ? &CameraAsset->GetDefaultParameters() : nullptr;
			}
			const UBaseCameraObject* CameraObject = CameraObjectReference->GetCameraObject();
			return CameraObject ? &CameraObject->GetDefaultParameters() : nullptr;
		}
		const UObject* GetReferencedAsset() const
		{
			return CameraAssetReference ? static_cast<const UObject*>(CameraAssetReference->GetCameraAsset()) : CameraObjectReference->GetCameraObject();
		}
		bool IsParameterOverridden(const FGuid& PropertyID) const
		{
			return CameraAssetReference ? CameraAssetReference->IsParameterOverridden(PropertyID) : CameraObjectReference->IsParameterOverridden(PropertyID);
		}
		void SetParameterOverridden(const FGuid& PropertyID, bool bIsOverridden) const
		{
			CameraAssetReference ? CameraAssetReference->SetParameterOverridden(PropertyID, bIsOverridden) : CameraObjectReference->SetParameterOverridden(PropertyID, bIsOverridden);
		}
	};

	/** The camera reference property of Owner named ReferenceProperty, or its only one when no name is given; unset after raising. */
	TOptional<FCameraReference> FindCameraReference(UObject* Owner, FName ReferenceProperty, bool bForWriting)
	{
		if (!Owner)
		{
			RaiseScriptingError(TEXT("Pass the object that holds the camera reference; got None"));
			return {};
		}
		if (!CheckScriptAccess(*Owner, bForWriting))
		{
			return {};
		}

		TArray<FCameraReference> References;
		for (TFieldIterator<FStructProperty> PropertyIt(Owner->GetClass()); PropertyIt; ++PropertyIt)
		{
			FStructProperty* Property = *PropertyIt;
			const bool bIsCameraAssetReference = Property->Struct->IsChildOf(FCameraAssetReference::StaticStruct());
			if ((!bIsCameraAssetReference && !Property->Struct->IsChildOf(FBaseCameraObjectReference::StaticStruct()))
				|| (!ReferenceProperty.IsNone() && Property->GetFName() != ReferenceProperty))
			{
				continue;
			}
			FCameraReference& Reference = References.AddDefaulted_GetRef();
			Reference.Property = Property;
			void* Memory = Property->ContainerPtrToValuePtr<void>(Owner);
			if (bIsCameraAssetReference)
			{
				Reference.CameraAssetReference = static_cast<FCameraAssetReference*>(Memory);
			}
			else
			{
				Reference.CameraObjectReference = static_cast<FBaseCameraObjectReference*>(Memory);
			}
		}

		if (References.Num() == 1)
		{
			const UObject* ReferencedAsset = References[0].GetReferencedAsset();
			if (ReferencedAsset && !CheckScriptAccess(*ReferencedAsset, false))
			{
				return {};
			}
			return References[0];
		}
		if (References.IsEmpty())
		{
			RaiseScriptingError(ReferenceProperty.IsNone()
				? FString::Printf(TEXT("'%s' has no camera asset, camera rig or camera shake reference"), *Owner->GetName())
				: FString::Printf(TEXT("'%s' has no camera reference property '%s'"), *Owner->GetName(), *ReferenceProperty.ToString()));
			return {};
		}
		TArray<FString> Names;
		for (const FCameraReference& Reference : References)
		{
			Names.Add(Reference.Property->GetName());
		}
		RaiseScriptingError(FString::Printf(TEXT("'%s' has several camera references; pass one of: %s"), *Owner->GetName(), *FString::Join(Names, TEXT(", "))));
		return {};
	}

	const FPropertyBagPropertyDesc* FindOverridableParameter(const FCameraReference& Reference, const FString& Name, const UObject& Owner)
	{
		const FPropertyBagPropertyDesc* Desc = Reference.GetParameters().FindPropertyDescByName(FName(Name));
		// Hidden parameters have no row in the details panel, so they cannot be overridden there either.
		if (!Desc || !Desc->CachedProperty || !Desc->CachedProperty->HasAnyPropertyFlags(CPF_Edit))
		{
			RaiseScriptingError(FString::Printf(TEXT("The camera reference '%s' of '%s' has no parameter '%s'; see GetCameraParameterOverrides"),
				*Reference.Property->GetName(), *Owner.GetName(), *Name));
			return nullptr;
		}
		return Desc;
	}

	/** Brackets an edit of a reference property as the details panel does, so that the owner reacts as to a panel edit. */
	class FScopedReferenceEdit
	{
	public:
		FScopedReferenceEdit(UObject& InOwner, FProperty* InProperty, const FText& InDescription)
			: Transaction(InDescription), Owner(InOwner), Property(InProperty)
		{
			Owner.Modify();
			Owner.PreEditChange(Property);
		}
		~FScopedReferenceEdit()
		{
			FPropertyChangedEvent ChangedEvent(Property, EPropertyChangeType::ValueSet);
			Owner.PostEditChangeProperty(ChangedEvent);
			// A reference inside a camera asset or camera rig, such as a prefab node's, changes what that asset builds.
			for (UObject* Outer = Owner.GetOuter(); Outer; Outer = Outer->GetOuter())
			{
				if (IHasCameraBuildStatus* Buildable = Cast<IHasCameraBuildStatus>(Outer))
				{
					Buildable->DirtyBuildStatus();
					break;
				}
			}
		}
	private:
		FScopedTransaction Transaction;
		UObject& Owner;
		FProperty* Property;
	};
}

UCameraDirector* UGameplayCamerasEditorSubsystem::SetCameraDirectorClass(UCameraAsset* CameraAsset, TSubclassOf<UCameraDirector> DirectorClass)
{
	using namespace UE::Cameras::Private;
	using namespace UE::Cameras::Private::Parameters;

	if (!CameraAsset)
	{
		RaiseScriptingError(TEXT("Pass a camera asset; got None"));
		return nullptr;
	}
	if (!CheckScriptAccess(*CameraAsset, true))
	{
		return nullptr;
	}
	// The classes the editor's camera director picker offers.
	if (!DirectorClass || DirectorClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated))
	{
		RaiseScriptingError(FString::Printf(TEXT("Pass a camera director class that can be created; got %s"), *GetNameSafe(DirectorClass.Get())));
		return nullptr;
	}
	if (const UCameraDirector* CurrentDirector = CameraAsset->GetCameraDirector(); CurrentDirector && CurrentDirector->GetClass() == DirectorClass)
	{
		RaiseScriptingError(FString::Printf(TEXT("'%s' already has a %s camera director"), *CameraAsset->GetName(), *DirectorClass->GetName()));
		return nullptr;
	}

	const FScopedTransaction Transaction(LOCTEXT("ChangeCameraDirector", "Change Camera Director"));
	// The editor's command does not call this, so its undo cannot restore the previous director; here undo does.
	CameraAsset->Modify();
	UCameraDirector* NewDirector = NewObject<UCameraDirector>(CameraAsset, DirectorClass, NAME_None, RF_Transactional);
	CameraAsset->SetCameraDirector(NewDirector);
	DirtyBuildStatus(*CameraAsset);
	return NewDirector;
}

UCameraVariableAsset* UGameplayCamerasEditorSubsystem::AddCameraVariable(UCameraVariableCollection* Collection, TSubclassOf<UCameraVariableAsset> VariableClass,
	const FString& DisplayName)
{
	using namespace UE::Cameras::Private;

	if (!Collection)
	{
		RaiseScriptingError(TEXT("Pass a camera variable collection; got None"));
		return nullptr;
	}
	if (!CheckScriptAccess(*Collection, true))
	{
		return nullptr;
	}
	// The classes the collection editor's Create menu offers.
	if (!VariableClass || VariableClass->HasAnyClassFlags(CLASS_Abstract))
	{
		RaiseScriptingError(FString::Printf(TEXT("Pass a camera variable class that can be created; got %s"), *GetNameSafe(VariableClass.Get())));
		return nullptr;
	}

	const FScopedTransaction Transaction(LOCTEXT("CreateCameraVariable", "Create Camera Variable"));
	Collection->Modify();
	// Public, as the collection editor creates them, so that other assets can reference the variable.
	UCameraVariableAsset* Variable = NewObject<UCameraVariableAsset>(Collection, VariableClass, NAME_None, RF_Transactional | RF_Public);
#if WITH_EDITORONLY_DATA
	if (!DisplayName.IsEmpty())
	{
		Variable->DisplayName = DisplayName;
	}
#endif
	Collection->Variables.Add(Variable);
	return Variable;
}

FString UGameplayCamerasEditorSubsystem::GetCameraVariableDisplayName(UCameraVariableAsset* Variable)
{
	using namespace UE::Cameras::Private;

	if (!Variable)
	{
		RaiseScriptingError(TEXT("Pass a camera variable; got None"));
		return FString();
	}
	return CheckScriptAccess(*Variable, false) ? Variable->GetDisplayName() : FString();
}

void UGameplayCamerasEditorSubsystem::RenameCameraVariable(UCameraVariableCollection* Collection, UCameraVariableAsset* Variable, const FString& DisplayName)
{
	using namespace UE::Cameras::Private;

	if (!Collection || !Variable)
	{
		RaiseScriptingError(TEXT("Pass a camera variable collection and one of its variables"));
		return;
	}
	if (!CheckScriptAccess(*Collection, true))
	{
		return;
	}
	if (!Collection->Variables.Contains(Variable))
	{
		RaiseScriptingError(FString::Printf(TEXT("'%s' is not in '%s'; see GetCameraVariables"), *Variable->GetName(), *Collection->GetName()));
		return;
	}
	if (DisplayName.IsEmpty())
	{
		RaiseScriptingError(TEXT("Pass a name for the camera variable"));
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("RenameCameraVariable", "Rename Camera Variable"));
	Variable->Modify();
#if WITH_EDITORONLY_DATA
	Variable->DisplayName = DisplayName;
#endif
}

TArray<UObject*> UGameplayCamerasEditorSubsystem::RemoveCameraVariable(UCameraVariableCollection* Collection, UCameraVariableAsset* Variable)
{
	using namespace UE::Cameras::Private;

	TArray<UObject*> ChangedAssets;
	if (!Collection || !Variable)
	{
		RaiseScriptingError(TEXT("Pass a camera variable collection and one of its variables"));
		return ChangedAssets;
	}
	if (!CheckScriptAccess(*Collection, true))
	{
		return ChangedAssets;
	}
	if (!Collection->Variables.Contains(Variable))
	{
		RaiseScriptingError(FString::Printf(TEXT("'%s' is not in '%s'; see GetCameraVariables"), *Variable->GetName(), *Collection->GetName()));
		return ChangedAssets;
	}

	// As the delete dialog does, load the saved assets that reference the collection; then find which loaded assets, saved or
	// not, reference the variable. References are replaced within those assets only, so that the undo buffer keeps its own.
	UPackage* CollectionPackage = Collection->GetOutermost();
	TArray<FName> ReferencingPackageNames;
	IAssetRegistry::GetChecked().GetReferencers(CollectionPackage->GetFName(), ReferencingPackageNames);
	for (const FName ReferencingPackageName : ReferencingPackageNames)
	{
		if (ReferencingPackageName != CollectionPackage->GetFName() && !LoadPackage(nullptr, *ReferencingPackageName.ToString(), LOAD_None))
		{
			RaiseScriptingError(FString::Printf(TEXT("'%s', which may reference '%s', could not be loaded; nothing was removed"),
				*ReferencingPackageName.ToString(), *Variable->GetName()));
			return ChangedAssets;
		}
	}
	TSet<UObject*> ReferencingAssets;
	for (const UObject* Referencer : FReferencerFinder::GetAllReferencers(TArray<UObject*>{ Variable }, nullptr, EReferencerFinderFlags::SkipInnerReferences))
	{
		const UPackage* ReferencerPackage = Referencer->GetOutermost();
		UObject* ReferencingAsset = ReferencerPackage != GetTransientPackage() && ReferencerPackage != CollectionPackage ? ReferencerPackage->FindAssetInPackage() : nullptr;
		if (ReferencingAsset)
		{
			ReferencingAssets.Add(ReferencingAsset);
		}
	}

	for (const UObject* ReferencingAsset : ReferencingAssets)
	{
		if (!CheckScriptAccess(*ReferencingAsset, true))
		{
			return ChangedAssets;
		}
	}

	const FScopedTransaction Transaction(LOCTEXT("DeleteCameraVariable", "Delete Camera Variable"));
	Collection->Modify();
	Variable->Modify();
	Collection->Variables.Remove(Variable);

	if (!ReferencingAssets.IsEmpty())
	{
		TArray<UObject*> ObjectsToReplace{ Variable };
		ObjectTools::ForceReplaceReferences(nullptr, ObjectsToReplace, ReferencingAssets);
		ChangedAssets = ReferencingAssets.Array();
	}

	// As the dialog does after replacing: the variable and any redirector to it may now be collected.
	Variable->ClearFlags(RF_Public | RF_Standalone);
	TArray<UObject*> ObjectsInPackage;
	GetObjectsWithPackage(CollectionPackage, ObjectsInPackage);
	for (UObject* Object : ObjectsInPackage)
	{
		UObjectRedirector* Redirector = Cast<UObjectRedirector>(Object);
		if (Redirector && Redirector->DestinationObject == Variable)
		{
			Redirector->ClearFlags(RF_Public | RF_Standalone);
			Redirector->DestinationObject = nullptr;
		}
	}
	return ChangedAssets;
}

TArray<FGameplayCameraParameterInfo> UGameplayCamerasEditorSubsystem::GetCameraParameters(UObject* Asset)
{
	using namespace UE::Cameras::Private;
	using namespace UE::Cameras::Private::Parameters;

	TArray<FGameplayCameraParameterInfo> Infos;
	if (!CheckParameterOwner(Asset, false))
	{
		return Infos;
	}
	if (const UCameraAsset* CameraAsset = Cast<UCameraAsset>(Asset))
	{
		for (UCameraAssetInterfaceParameter* Parameter : CameraAsset->Interface.Parameters)
		{
			if (!Parameter)
			{
				continue;
			}
			FGameplayCameraParameterInfo& Info = Infos.AddDefaulted_GetRef();
			Info.Name = Parameter->InterfaceParameterName;
			Info.Parameter = Parameter;
			const FName ParameterName(Parameter->InterfaceParameterName);
			if (const FCameraObjectInterfaceParameterDefinition* Definition = CameraAsset->GetParameterDefinitions().FindByPredicate(
				[ParameterName](const FCameraObjectInterfaceParameterDefinition& Candidate) { return Candidate.ParameterName == ParameterName; }))
			{
				FillParameterType(Info, *Definition);
			}
		}
		return Infos;
	}

	const UBaseCameraObject* CameraObject = CastChecked<UBaseCameraObject>(Asset);
	for (UCameraObjectInterfaceBlendableParameter* Parameter : CameraObject->Interface.BlendableParameters)
	{
		if (Parameter)
		{
			FGameplayCameraParameterInfo& Info = Infos.AddDefaulted_GetRef();
			Info.Name = Parameter->InterfaceParameterName;
			Info.Type = GetVariableTypeName(Parameter->VariableType);
			Info.TypeObject = Parameter->BlendableStructType;
			Info.Parameter = Parameter;
		}
	}
	for (UCameraObjectInterfaceDataParameter* Parameter : CameraObject->Interface.DataParameters)
	{
		if (Parameter)
		{
			FGameplayCameraParameterInfo& Info = Infos.AddDefaulted_GetRef();
			Info.Name = Parameter->InterfaceParameterName;
			Info.Type = GetDataTypeName(Parameter->DataType);
			Info.TypeObject = Parameter->DataTypeObject;
			Info.bIsArray = Parameter->DataContainerType == ECameraContextDataContainerType::Array;
			Info.Parameter = Parameter;
		}
	}
	return Infos;
}

UObject* UGameplayCamerasEditorSubsystem::AddCameraParameter(UObject* Asset, const FString& Name, const FString& Type, UObject* TypeObject, bool bIsArray)
{
	using namespace UE::Cameras::Private;
	using namespace UE::Cameras::Private::Parameters;

	UBaseCameraObject* CameraObject = GetCameraObject(Asset, true, TEXT("Add camera asset parameters with AddCameraAssetParameter"));
	if (!CameraObject || !CheckNewParameterName(*CameraObject, Name, FindParameter(*CameraObject, Name) != nullptr))
	{
		return nullptr;
	}
	const TOptional<FCameraObjectInterfaceParameterDefinition> Definition = ParseParameterType(Type, TypeObject, bIsArray);
	if (!Definition)
	{
		return nullptr;
	}

	const FScopedTransaction Transaction(LOCTEXT("AddInterfaceParameter", "Add Interface Parameter"));
	CameraObject->Modify();
	UCameraObjectInterfaceParameterBase* NewParameter = nullptr;
	if (Definition->ParameterType == ECameraObjectInterfaceParameterType::Blendable)
	{
		UCameraObjectInterfaceBlendableParameter* BlendableParameter = NewObject<UCameraObjectInterfaceBlendableParameter>(CameraObject, NAME_None, RF_Transactional);
		BlendableParameter->VariableType = Definition->VariableType;
		BlendableParameter->BlendableStructType = Definition->BlendableStructType;
		CameraObject->Interface.BlendableParameters.Add(BlendableParameter);
		NewParameter = BlendableParameter;
	}
	else
	{
		UCameraObjectInterfaceDataParameter* DataParameter = NewObject<UCameraObjectInterfaceDataParameter>(CameraObject, NAME_None, RF_Transactional);
		DataParameter->DataType = Definition->DataType;
		DataParameter->DataContainerType = Definition->DataContainerType;
		DataParameter->DataTypeObject = Definition->DataTypeObject;
		CameraObject->Interface.DataParameters.Add(DataParameter);
		NewParameter = DataParameter;
	}
	NewParameter->InterfaceParameterName = Name;
	CameraObject->EventHandlers.Notify(&UE::Cameras::ICameraObjectEventHandler::OnCameraObjectInterfaceChanged);
	DirtyBuildStatus(*CameraObject);
	return NewParameter;
}

UCameraAssetInterfaceParameter* UGameplayCamerasEditorSubsystem::AddCameraAssetParameter(UCameraAsset* CameraAsset, const FString& Name, UCameraRigAsset* SourceCameraRig,
	const FString& SourceParameterName)
{
	using namespace UE::Cameras::Private;
	using namespace UE::Cameras::Private::Parameters;

	if (!CameraAsset)
	{
		RaiseScriptingError(TEXT("Pass a camera asset; got None"));
		return nullptr;
	}
	if (!CheckScriptAccess(*CameraAsset, true) || !CheckNewParameterName(*CameraAsset, Name, FindParameter(*CameraAsset, Name) != nullptr))
	{
		return nullptr;
	}
	if (!SourceCameraRig)
	{
		RaiseScriptingError(TEXT("Pass the camera rig whose parameter the camera asset parameter exposes; got None"));
		return nullptr;
	}
	if (!CheckScriptAccess(*SourceCameraRig, false))
	{
		return nullptr;
	}
	if (!FindParameter(*SourceCameraRig, SourceParameterName))
	{
		RaiseScriptingError(FString::Printf(TEXT("'%s' has no interface parameter '%s'; see GetCameraParameters"), *SourceCameraRig->GetName(), *SourceParameterName));
		return nullptr;
	}
	// A built camera asset parameter takes its ID from its source, so two parameters with one source would share it.
	const FName SourceName(SourceParameterName);
	if (const TObjectPtr<UCameraAssetInterfaceParameter>* Existing = CameraAsset->Interface.Parameters.FindByPredicate(
		[SourceCameraRig, SourceName](const UCameraAssetInterfaceParameter* Candidate)
		{
			return Candidate && Candidate->SourceCameraRig == SourceCameraRig && Candidate->SourceParameterName == SourceName;
		}))
	{
		RaiseScriptingError(FString::Printf(TEXT("'%s' already exposes '%s' of '%s'"), *(*Existing)->InterfaceParameterName, *SourceParameterName, *SourceCameraRig->GetName()));
		return nullptr;
	}

	const FScopedTransaction Transaction(LOCTEXT("AddCameraAssetParameter", "Add Camera Asset Parameter"));
	CameraAsset->Modify();
	UCameraAssetInterfaceParameter* NewParameter = NewObject<UCameraAssetInterfaceParameter>(CameraAsset, NAME_None, RF_Transactional);
	NewParameter->InterfaceParameterName = Name;
	NewParameter->SourceCameraRig = SourceCameraRig;
	NewParameter->SourceParameterName = FName(SourceParameterName);
	CameraAsset->Interface.Parameters.Add(NewParameter);
	CameraAsset->EventHandlers.Notify(&UE::Cameras::ICameraAssetEventHandler::OnCameraAssetInterfaceChanged);
	DirtyBuildStatus(*CameraAsset);
	return NewParameter;
}

void UGameplayCamerasEditorSubsystem::RemoveCameraParameter(UObject* Asset, const FString& Name)
{
	using namespace UE::Cameras::Private;
	using namespace UE::Cameras::Private::Parameters;

	UObject* Parameter = CheckParameterOwner(Asset, true) ? FindParameterOrRaise(*Asset, Name) : nullptr;
	if (!Parameter)
	{
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("DeleteInterfaceParameter", "Delete Interface Parameter"));
	Asset->Modify();
	if (UCameraAsset* CameraAsset = Cast<UCameraAsset>(Asset))
	{
		CameraAsset->Interface.Parameters.Remove(CastChecked<UCameraAssetInterfaceParameter>(Parameter));
		CameraAsset->EventHandlers.Notify(&UE::Cameras::ICameraAssetEventHandler::OnCameraAssetInterfaceChanged);
	}
	else
	{
		UBaseCameraObject* CameraObject = CastChecked<UBaseCameraObject>(Asset);
		if (UCameraObjectInterfaceBlendableParameter* BlendableParameter = Cast<UCameraObjectInterfaceBlendableParameter>(Parameter))
		{
			CameraObject->Interface.BlendableParameters.Remove(BlendableParameter);
		}
		else
		{
			CameraObject->Interface.DataParameters.Remove(CastChecked<UCameraObjectInterfaceDataParameter>(Parameter));
		}
		CameraObject->EventHandlers.Notify(&UE::Cameras::ICameraObjectEventHandler::OnCameraObjectInterfaceChanged);
	}
	DirtyBuildStatus(*Asset);
}

void UGameplayCamerasEditorSubsystem::SetCameraParameterType(UObject* Asset, const FString& Name, const FString& Type, UObject* TypeObject, bool bIsArray)
{
	using namespace UE::Cameras::Private;
	using namespace UE::Cameras::Private::Parameters;

	UBaseCameraObject* CameraObject = GetCameraObject(Asset, true, TEXT("A camera asset parameter has the type of its source camera rig parameter"));
	UObject* Parameter = CameraObject ? FindParameterOrRaise(*CameraObject, Name) : nullptr;
	if (!Parameter)
	{
		return;
	}
	const TOptional<FCameraObjectInterfaceParameterDefinition> Definition = ParseParameterType(Type, TypeObject, bIsArray);
	if (!Definition)
	{
		return;
	}
	UCameraObjectInterfaceBlendableParameter* BlendableParameter = Cast<UCameraObjectInterfaceBlendableParameter>(Parameter);
	UCameraObjectInterfaceDataParameter* DataParameter = Cast<UCameraObjectInterfaceDataParameter>(Parameter);
	const bool bWantsBlendable = Definition->ParameterType == ECameraObjectInterfaceParameterType::Blendable;
	if ((BlendableParameter != nullptr) != bWantsBlendable)
	{
		RaiseScriptingError(FString::Printf(TEXT("'%s' is a %s parameter and %s is a %s type; remove the parameter and add a new one"),
			*Name, BlendableParameter ? TEXT("blendable") : TEXT("data"), *Type, bWantsBlendable ? TEXT("blendable") : TEXT("data")));
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("ChangeInterfaceParameterType", "Change Interface Parameter Type"));
	Parameter->Modify();
	if (BlendableParameter)
	{
		BlendableParameter->VariableType = Definition->VariableType;
		BlendableParameter->BlendableStructType = Definition->BlendableStructType;
	}
	else
	{
		DataParameter->DataType = Definition->DataType;
		DataParameter->DataContainerType = Definition->DataContainerType;
		DataParameter->DataTypeObject = Definition->DataTypeObject;
	}
	DirtyBuildStatus(*CameraObject);
}

FString UGameplayCamerasEditorSubsystem::GetCameraParameterDefault(UObject* Asset, const FString& Name)
{
	using namespace UE::Cameras::Private;
	using namespace UE::Cameras::Private::Parameters;

	if (!CheckParameterOwner(Asset, false))
	{
		return FString();
	}
	if (UBaseCameraObject* CameraObject = Cast<UBaseCameraObject>(Asset))
	{
		const FPropertyBagPropertyDesc* Desc = FindDefaultValueDesc(*CameraObject, Name);
		return Desc ? ExportValueText(*Desc->CachedProperty, Desc->CachedProperty->ContainerPtrToValuePtr<void>(CameraObject->GetDefaultParameters().GetMutableValue().GetMemory())) : FString();
	}

	// A camera asset's defaults are rebuilt from its camera rigs' on every build, under the camera asset parameters' names.
	UCameraAsset* CameraAsset = CastChecked<UCameraAsset>(Asset);
	if (!FindParameterOrRaise(*CameraAsset, Name))
	{
		return FString();
	}
	FInstancedPropertyBag& DefaultParameters = CameraAsset->GetDefaultParameters();
	const FPropertyBagPropertyDesc* Desc = DefaultParameters.FindPropertyDescByName(FName(Name));
	if (!Desc || !Desc->CachedProperty)
	{
		RaiseScriptingError(FString::Printf(TEXT("'%s' has no default value until '%s' is built; see BuildCameraAsset"), *Name, *CameraAsset->GetName()));
		return FString();
	}
	return ExportValueText(*Desc->CachedProperty, Desc->CachedProperty->ContainerPtrToValuePtr<void>(DefaultParameters.GetMutableValue().GetMemory()));
}

void UGameplayCamerasEditorSubsystem::SetCameraParameterDefault(UObject* Asset, const FString& Name, const FString& Value)
{
	using namespace UE::Cameras::Private;
	using namespace UE::Cameras::Private::Parameters;

	UBaseCameraObject* CameraObject = GetCameraObject(Asset, true,
		TEXT("A camera asset parameter's default value is its source camera rig parameter's, copied when the camera asset is built; set it on the camera rig"));
	const FPropertyBagPropertyDesc* Desc = CameraObject ? FindDefaultValueDesc(*CameraObject, Name) : nullptr;
	if (!Desc)
	{
		return;
	}
	void* PropertyMemory = Desc->CachedProperty->ContainerPtrToValuePtr<void>(CameraObject->GetDefaultParameters().GetMutableValue().GetMemory());
	// Check the text first so that a bad value leaves no transaction and the asset unmodified.
	if (!ImportValueText(*Desc->CachedProperty, PropertyMemory, Value, CameraObject, Name, false))
	{
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("SetInterfaceParameterDefault", "Set Interface Parameter Default"));
	CameraObject->Modify();
	ImportValueText(*Desc->CachedProperty, PropertyMemory, Value, CameraObject, Name);
	// Camera assets copy their camera rigs' defaults when built, as after an edit in the details panel.
	DirtyBuildStatus(*CameraObject);
}

TArray<FGameplayCameraParameterOverride> UGameplayCamerasEditorSubsystem::GetCameraParameterOverrides(UObject* Owner, FName ReferenceProperty)
{
	using namespace UE::Cameras::Private::Parameters;

	TArray<FGameplayCameraParameterOverride> Overrides;
	const TOptional<FCameraReference> Reference = FindCameraReference(Owner, ReferenceProperty, false);
	if (!Reference)
	{
		return Overrides;
	}
	// As the details panel does before showing the rows, so that they match the referenced asset's current parameters.
	Reference->RebuildParametersIfNeeded();
	FInstancedOverridablePropertyBag& Parameters = Reference->GetParameters();
	const UPropertyBag* BagStruct = Parameters.GetPropertyBagStruct();
	if (!BagStruct)
	{
		return Overrides;
	}
	for (const FPropertyBagPropertyDesc& Desc : BagStruct->GetPropertyDescs())
	{
		if (Desc.CachedProperty && Desc.CachedProperty->HasAnyPropertyFlags(CPF_Edit))
		{
			FGameplayCameraParameterOverride& Override = Overrides.AddDefaulted_GetRef();
			Override.Name = Desc.Name.ToString();
			Override.bIsOverridden = Reference->IsParameterOverridden(Desc.ID);
			const FInstancedPropertyBag* Defaults = Override.bIsOverridden ? nullptr : Reference->GetReferencedDefaults();
			const FPropertyBagPropertyDesc* DefaultDesc = Defaults ? Defaults->FindPropertyDescByID(Desc.ID) : nullptr;
			if (DefaultDesc && DefaultDesc->CachedProperty && DefaultDesc->CachedProperty->SameType(Desc.CachedProperty))
			{
				Override.Value = ExportValueText(*DefaultDesc->CachedProperty, const_cast<void*>(DefaultDesc->CachedProperty->ContainerPtrToValuePtr<void>(Defaults->GetValue().GetMemory())));
			}
			else
			{
				Override.Value = ExportValueText(*Desc.CachedProperty, Desc.CachedProperty->ContainerPtrToValuePtr<void>(Parameters.GetMutableValue().GetMemory()));
			}
		}
	}
	return Overrides;
}

void UGameplayCamerasEditorSubsystem::SetCameraParameterOverride(UObject* Owner, FName ReferenceProperty, const FString& Name, const FString& Value)
{
	using namespace UE::Cameras::Private::Parameters;

	const TOptional<FCameraReference> Reference = FindCameraReference(Owner, ReferenceProperty, true);
	if (!Reference)
	{
		return;
	}
	Reference->RebuildParametersIfNeeded();
	const FPropertyBagPropertyDesc* Desc = FindOverridableParameter(*Reference, Name, *Owner);
	if (!Desc)
	{
		return;
	}

	FInstancedOverridablePropertyBag& Parameters = Reference->GetParameters();
	void* PropertyMemory = Desc->CachedProperty->ContainerPtrToValuePtr<void>(Parameters.GetMutableValue().GetMemory());
	// Check the text first so that a bad value leaves no transaction and no override behind.
	if (!ImportValueText(*Desc->CachedProperty, PropertyMemory, Value, Owner, Name, false))
	{
		return;
	}

	const FGuid PropertyID = Desc->ID;
	const FScopedReferenceEdit Edit(*Owner, Reference->Property, LOCTEXT("OverrideParameter", "Override Parameter"));
	Reference->SetParameterOverridden(PropertyID, true);
	ImportValueText(*Desc->CachedProperty, PropertyMemory, Value, Owner, Name);
}

void UGameplayCamerasEditorSubsystem::ClearCameraParameterOverride(UObject* Owner, FName ReferenceProperty, const FString& Name)
{
	using namespace UE::Cameras::Private;
	using namespace UE::Cameras::Private::Parameters;

	const TOptional<FCameraReference> Reference = FindCameraReference(Owner, ReferenceProperty, true);
	if (!Reference)
	{
		return;
	}
	Reference->RebuildParametersIfNeeded();
	const FPropertyBagPropertyDesc* Desc = FindOverridableParameter(*Reference, Name, *Owner);
	if (!Desc)
	{
		return;
	}
	if (!Reference->IsParameterOverridden(Desc->ID))
	{
		RaiseScriptingError(FString::Printf(TEXT("'%s' is not overridden"), *Name));
		return;
	}

	const FGuid PropertyID = Desc->ID;
	const FScopedReferenceEdit Edit(*Owner, Reference->Property, LOCTEXT("ClearParameterOverride", "Clear Parameter Override"));
	Reference->SetParameterOverridden(PropertyID, false);
	// Puts the default value back now; otherwise the stale override value would show until the next rebuild.
	Reference->RebuildParameters();
}

#undef LOCTEXT_NAMESPACE

#endif  // >=6.0.0
