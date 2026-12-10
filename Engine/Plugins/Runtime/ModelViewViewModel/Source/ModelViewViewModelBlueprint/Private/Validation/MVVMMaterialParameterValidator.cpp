// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Validation/MVVMMaterialParameterValidator.h"

#include "Animation/WidgetMaterialTrackUtilities.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Widget.h"
#include "EdGraph/EdGraphPin.h"
#include "Engine/Texture.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstance.h"
#include "Materials/MaterialInterface.h"
#include "MVVMDeveloperProjectSettings.h"
#include "MVVMPropertyPath.h"
#include "UObject/Class.h"
#include "UObject/UnrealType.h"

namespace UE::MVVM::MaterialParameterValidator
{

namespace Private
{
	enum class EParameterFlavor : uint8
	{
		Unknown,
		Scalar,
		Vector,
		Texture,
	};

	// Infer the parameter flavor from the UFUNCTION's Value argument type.
	// Scalar => float; Vector => FLinearColor or FColor; Texture => UTexture*.
	EParameterFlavor InferFlavor(const UFunction* Function)
	{
		if (!Function)
		{
			return EParameterFlavor::Unknown;
		}

		static const FName NAME_ArgValue(TEXT("Value"));

		for (TFieldIterator<FProperty> It(Function); It; ++It)
		{
			const FProperty* Prop = *It;
			if (!Prop || Prop->GetFName() != NAME_ArgValue)
			{
				continue;
			}

			if (Prop->IsA<FFloatProperty>() || Prop->IsA<FDoubleProperty>())
			{
				return EParameterFlavor::Scalar;
			}

			if (const FStructProperty* StructProp = CastField<const FStructProperty>(Prop))
			{
				if (StructProp->Struct == TBaseStructure<FLinearColor>::Get()
				 || StructProp->Struct == TBaseStructure<FColor>::Get())
				{
					return EParameterFlavor::Vector;
				}
			}

			if (const FObjectPropertyBase* ObjProp = CastField<const FObjectPropertyBase>(Prop))
			{
				if (ObjProp->PropertyClass && ObjProp->PropertyClass->IsChildOf(UTexture::StaticClass()))
				{
					return EParameterFlavor::Texture;
				}
			}

			return EParameterFlavor::Unknown;
		}

		return EParameterFlavor::Unknown;
	}

	// Structural _MID detector: presence of a 'Material' UFUNCTION argument
	// of type UMaterialInterface*. Independent of any function-name convention.
	bool HasMaterialArgument(const UFunction* Function)
	{
		if (!Function)
		{
			return false;
		}

		static const FName NAME_ArgMaterial(TEXT("Material"));
		for (TFieldIterator<FProperty> It(Function); It; ++It)
		{
			const FProperty* Prop = *It;
			if (!Prop || Prop->GetFName() != NAME_ArgMaterial)
			{
				continue;
			}

			const FObjectProperty* ObjProp = CastField<FObjectProperty>(Prop);
			if (ObjProp && ObjProp->PropertyClass
				&& ObjProp->PropertyClass->IsChildOf(UMaterialInterface::StaticClass()))
			{
				return true;
			}
		}
		return false;
	}

	// Returns true if a path has no segments and no source. Used to detect
	// "completely unbound" destination arguments.
	bool IsPathEmpty(const FMVVMBlueprintPropertyPath& Path)
	{
		return !Path.HasPaths()
			&& Path.GetWidgetName().IsNone()
			&& !Path.GetViewModelId().IsValid();
	}
}

bool IsInScopeConversionFunction(const UFunction* Function)
{
	if (!Function)
	{
		return false;
	}

	// In-scope iff the function carries a non-empty MVVMBindToDestination meta
	// value (matches UE::MVVM::FConversionHelper::GetBindToDestinationStringFromConversionFunction).
	static const FName NAME_MVVMBindToDestination(TEXT("MVVMBindToDestination"));
	const FString Dest = Function->GetMetaData(NAME_MVVMBindToDestination);
	return !Dest.IsEmpty();
}

bool IsMidVariant(const UFunction* Function)
{
	if (!Function)
	{
		return false;
	}
	return Private::HasMaterialArgument(Function);
}

void EnumerateParameters(
	const UMaterialInterface* Material,
	const UFunction*          Function,
	TArray<FName>&            OutParameterNames)
{
	OutParameterNames.Reset();

	if (!Material || !Function)
	{
		return;
	}

	const Private::EParameterFlavor Flavor = Private::InferFlavor(Function);

	TArray<FMaterialParameterInfo> Info;
	TArray<FGuid>                  Guids;

	switch (Flavor)
	{
		case Private::EParameterFlavor::Scalar:
			Material->GetAllScalarParameterInfo(Info, Guids);
			break;
		case Private::EParameterFlavor::Vector:
			Material->GetAllVectorParameterInfo(Info, Guids);
			break;
		case Private::EParameterFlavor::Texture:
			Material->GetAllTextureParameterInfo(Info, Guids);
			break;
		default:
			return;
	}

	// Bare names only; layered-material display formatting is the picker UI's concern.
	OutParameterNames.Reserve(Info.Num());
	for (const FMaterialParameterInfo& Entry : Info)
	{
		OutParameterNames.AddUnique(Entry.Name);
	}
}

UWidget* ResolvePathToWidget(
	const FMVVMBlueprintPropertyPath& Path,
	const UWidgetTree*                WidgetTree,
	const UClass*                     SelfContext,
	const UBlueprint*                 Blueprint,
	TArray<FName>&                    OutFieldNames)
{
	OutFieldNames.Reset();

	if (!WidgetTree)
	{
		return nullptr;
	}

	// Only Widget-sourced paths reach the WidgetTree walk. Other source paths
	// return nullptr; ResolveMaterialForBinding maps ViewModel-sourced paths to
	// Scenario_ViewModelSourced and other early-out paths to NullResourceObject
	// or ChainedEmptyPath. Null Blueprint tolerated -- see header.
	if (Path.GetSource(Blueprint) != EMVVMBlueprintFieldPathSource::Widget)
	{
		return nullptr;
	}

	const FName WidgetName = Path.GetWidgetName();
	if (WidgetName.IsNone())
	{
		return nullptr;
	}

	UWidget* BoundWidget = WidgetTree->FindWidget(WidgetName);
	if (!BoundWidget)
	{
		return nullptr;
	}

	// Pass SelfContext so redirectors and deprecated-name remaps resolve.
	OutFieldNames = Path.GetFieldNames(SelfContext);
	return BoundWidget;
}

namespace Private
{
	// Returns the literal default material on an unbound Material-argument pin,
	// or nullptr if the pin is connected or the default is not a UMaterialInterface.
	const UMaterialInterface* GetMaterialFromLiteralPin(const UEdGraphPin* MaterialArgPin)
	{
		if (!MaterialArgPin || MaterialArgPin->LinkedTo.Num() != 0)
		{
			return nullptr;
		}

		if (UObject* Default = MaterialArgPin->DefaultObject)
		{
			return Cast<UMaterialInterface>(Default);
		}

		return nullptr;
	}

	const UMaterialInterface* MaterialFromHandle(const FWidgetMaterialHandle& Handle)
	{
		if (!Handle.IsValid())
		{
			return nullptr;
		}
		return Handle.GetMaterial();
	}
}

void ResolveMaterialForBinding(
	const UFunction*                  Function,
	const FMVVMBlueprintPropertyPath& DestPath,
	const UEdGraphPin*                MaterialArgPin,
	const UWidgetTree*                WidgetTree,
	const UClass*                     SelfContext,
	const UBlueprint*                 Blueprint,
	const UMaterialInterface*&        OutMaterial,
	EEdgeCaseScenario&                OutScenario)
{
	OutMaterial = nullptr;
	OutScenario = EEdgeCaseScenario::Scenario_TypoOnResolvedMaterial;

	if (!Function)
	{
		// Defensive; callers should be IsInScopeConversionFunction-gated.
		OutScenario = EEdgeCaseScenario::Scenario_NonMaterialResource;
		return;
	}

	const bool bIsMid = IsMidVariant(Function);

	// _MID variants: read the Material argument's literal default if present;
	// otherwise fall through to the destination resource.
	if (bIsMid && MaterialArgPin)
	{
		if (const UMaterialInterface* FromLiteral = Private::GetMaterialFromLiteralPin(MaterialArgPin))
		{
			OutMaterial = FromLiteral;
			OutScenario = EEdgeCaseScenario::Scenario_TypoOnResolvedMaterial;
			return;
		}
		// Unbound Material on _MID: fall through to the destination resource.
	}

	TArray<FName> FieldNames;
	UWidget* BoundWidget = ResolvePathToWidget(DestPath, WidgetTree, SelfContext, Blueprint, FieldNames);

	if (!BoundWidget)
	{
		// ViewModel-sourced => silent skip; empty path => null-resource;
		// non-empty path with no resolvable widget => chained-empty.
		const EMVVMBlueprintFieldPathSource Source = DestPath.GetSource(Blueprint);
		if (Source == EMVVMBlueprintFieldPathSource::ViewModel)
		{
			OutScenario = EEdgeCaseScenario::Scenario_ViewModelSourced;
		}
		else if (Private::IsPathEmpty(DestPath))
		{
			OutScenario = EEdgeCaseScenario::Scenario_NullResourceObject;
		}
		else
		{
			OutScenario = EEdgeCaseScenario::Scenario_ChainedEmptyPath;
		}
		return;
	}

	if (FieldNames.Num() == 0)
	{
		// Widget exists but path has no fields; no way to address a material.
		OutScenario = EEdgeCaseScenario::Scenario_NullResourceObject;
		return;
	}

	// GetMaterialHandle handles both FSlateBrush::ResourceObject and
	// FSlateFontInfo::FontMaterial; invalid handle on null / non-material / unreachable.
	const FWidgetMaterialHandle Handle =
		::WidgetMaterialTrackUtilities::GetMaterialHandle(BoundWidget, FieldNames);

	const UMaterialInterface* Resolved = Private::MaterialFromHandle(Handle);

	if (Resolved)
	{
		OutMaterial = Resolved;
		OutScenario = EEdgeCaseScenario::Scenario_TypoOnResolvedMaterial;
		return;
	}

	// Conservative classification: cannot distinguish null property / non-material
	// resource / asset load failure from here without re-walking the FProperty chain.
	OutScenario = EEdgeCaseScenario::Scenario_NullResourceObject;
}

EEdgeCaseScenario ClassifyResolution(
	const UFunction*                   Function,
	const FMVVMBlueprintPropertyPath&  DestPath,
	const UEdGraphPin*                 MaterialArgPin,
	const UWidgetTree*                 WidgetTree,
	const UClass*                      SelfContext,
	const UBlueprint*                  Blueprint)
{
	const UMaterialInterface* Resolved = nullptr;
	EEdgeCaseScenario         Scenario = EEdgeCaseScenario::Scenario_NullResourceObject;
	ResolveMaterialForBinding(Function, DestPath, MaterialArgPin, WidgetTree, SelfContext, Blueprint, Resolved, Scenario);
	return Scenario;
}

FValidationOutcome ComputeOutcome(EEdgeCaseScenario Scenario, EMVVMMaterialParameterValidationMode GlobalMode)
{
	FValidationOutcome Outcome;
	Outcome.Scenario = Scenario;

	// GlobalMode=Off is short-circuited by the binding loop; defensive here.
	if (GlobalMode == EMVVMMaterialParameterValidationMode::Off)
	{
		Outcome.Severity = EMessageSeverity::Info;
		Outcome.bEmit    = false;
		return Outcome;
	}

	// Default severity per scenario.
	EMessageSeverity::Type DefaultSeverity = EMessageSeverity::Info;
	bool                   bDefaultEmit    = false;
	switch (Scenario)
	{
		case EEdgeCaseScenario::Scenario_TypoOnResolvedMaterial:
			DefaultSeverity = EMessageSeverity::Error;
			bDefaultEmit    = true;
			break;
		case EEdgeCaseScenario::Scenario_NullResourceObject:
			DefaultSeverity = EMessageSeverity::Warning;
			bDefaultEmit    = true;
			break;
		case EEdgeCaseScenario::Scenario_ChainedEmptyPath:
			DefaultSeverity = EMessageSeverity::Warning;
			bDefaultEmit    = true;
			break;
		case EEdgeCaseScenario::Scenario_ViewModelSourced:
			// Silent skip by design; no UWidget to walk.
			DefaultSeverity = EMessageSeverity::Info;
			bDefaultEmit    = false;
			break;
		case EEdgeCaseScenario::Scenario_NonMaterialResource:
			DefaultSeverity = EMessageSeverity::Error;
			bDefaultEmit    = true;
			break;
		case EEdgeCaseScenario::Scenario_CrossModeSwap:
			DefaultSeverity = EMessageSeverity::Error;
			bDefaultEmit    = true;
			break;
		case EEdgeCaseScenario::Scenario_AssetLoadFailed:
			DefaultSeverity = EMessageSeverity::Warning;
			bDefaultEmit    = true;
			break;
		case EEdgeCaseScenario::Scenario_MidVariant:
			// Other scenarios apply post-resolution. A direct MidVariant scenario
			// means resolution was not attempted; skip silently.
			DefaultSeverity = EMessageSeverity::Info;
			bDefaultEmit    = false;
			break;
	}

	// GlobalMode=Warn demotes Error to Warning; no other promotions or demotions.
	if (bDefaultEmit
	 && DefaultSeverity == EMessageSeverity::Error
	 && GlobalMode == EMVVMMaterialParameterValidationMode::Warn)
	{
		DefaultSeverity = EMessageSeverity::Warning;
	}

	Outcome.Severity = DefaultSeverity;
	Outcome.bEmit    = bDefaultEmit;
	return Outcome;
}

} // namespace UE::MVVM::MaterialParameterValidator
