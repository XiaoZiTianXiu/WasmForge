// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MaterialInstanceToolset.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/Texture.h"
#include "Factories/MaterialInstanceConstantFactoryNew.h"
#include "Kismet/KismetSystemLibrary.h"
#include "MaterialEditingLibrary.h"
#include "Materials/MaterialInstanceConstant.h"
#include "ToolsetRegistry/AssetHelpers.h"

namespace
{
	const EMaterialInstanceParameterType GAllParameterTypes[] = {
		EMaterialInstanceParameterType::Scalar,
		EMaterialInstanceParameterType::Vector,
		EMaterialInstanceParameterType::Texture,
		EMaterialInstanceParameterType::StaticSwitch,
	};
}

// -----------------------------------------------------------------------------
// Asset creation
// -----------------------------------------------------------------------------

UMaterialInstanceConstant* UMaterialInstanceToolset::Create(const FString& FolderPath, const FString& AssetName, UMaterialInterface* Parent)
{
	UMaterialInstanceConstantFactoryNew* Factory = NewObject<UMaterialInstanceConstantFactoryNew>();
	UMaterialInstanceConstant* Instance = Cast<UMaterialInstanceConstant>(UE::ToolsetRegistry::CreateAsset(
		FolderPath, AssetName, UMaterialInstanceConstant::StaticClass(), Factory));
	if (!Instance)
	{
		return nullptr;
	}
	UMaterialEditingLibrary::SetMaterialInstanceParent(Instance, Parent);
	return Instance;
}

// -----------------------------------------------------------------------------
// Parameter discovery
// -----------------------------------------------------------------------------

TArray<FMaterialParameter> UMaterialInstanceToolset::ListParameters(UMaterialInterface* Material)
{
	if (!Material)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Material must not be null."));
		return {};
	}
	TArray<FMaterialParameter> Params;
	for (EMaterialInstanceParameterType Type : GAllParameterTypes)
	{
		for (const FName& Name : GetParameterNames(Material, Type))
		{
			FMaterialParameter Param;
			Param.Name = Name.ToString();
			Param.Type = Type;
			Params.Add(Param);
		}
	}
	return Params;
}

// -----------------------------------------------------------------------------
// Parameter access
// -----------------------------------------------------------------------------

float UMaterialInstanceToolset::GetScalarParameter(UMaterialInstanceConstant* Instance, const FString& Name)
{
	if (!RequireParameter(Instance, Name, EMaterialInstanceParameterType::Scalar))
	{
		return 0.0f;
	}
	return UMaterialEditingLibrary::GetMaterialInstanceScalarParameterValue(Instance, FName(*Name));
}

void UMaterialInstanceToolset::SetScalarParameter(UMaterialInstanceConstant* Instance, const FString& Name, float Value)
{
	if (!RequireParameter(Instance, Name, EMaterialInstanceParameterType::Scalar))
	{
		return;
	}
	// UMaterialEditingLibrary's instance mutators do not call Modify(), so record the
	// instance here or the edit cannot be undone.
	Instance->Modify();
	UMaterialEditingLibrary::SetMaterialInstanceScalarParameterValue(Instance, FName(*Name), Value);
	UMaterialEditingLibrary::UpdateMaterialInstance(Instance);
	RefreshEditor(Instance);
}

FLinearColor UMaterialInstanceToolset::GetVectorParameter(UMaterialInstanceConstant* Instance, const FString& Name)
{
	if (!RequireParameter(Instance, Name, EMaterialInstanceParameterType::Vector))
	{
		return FLinearColor();
	}
	return UMaterialEditingLibrary::GetMaterialInstanceVectorParameterValue(Instance, FName(*Name));
}

void UMaterialInstanceToolset::SetVectorParameter(UMaterialInstanceConstant* Instance, const FString& Name, FLinearColor Value)
{
	if (!RequireParameter(Instance, Name, EMaterialInstanceParameterType::Vector))
	{
		return;
	}
	Instance->Modify();
	UMaterialEditingLibrary::SetMaterialInstanceVectorParameterValue(Instance, FName(*Name), Value);
	UMaterialEditingLibrary::UpdateMaterialInstance(Instance);
	RefreshEditor(Instance);
}

UTexture* UMaterialInstanceToolset::GetTextureParameter(UMaterialInstanceConstant* Instance, const FString& Name)
{
	if (!RequireParameter(Instance, Name, EMaterialInstanceParameterType::Texture))
	{
		return nullptr;
	}
	return UMaterialEditingLibrary::GetMaterialInstanceTextureParameterValue(Instance, FName(*Name));
}

void UMaterialInstanceToolset::SetTextureParameter(UMaterialInstanceConstant* Instance, const FString& Name, UTexture* Value)
{
	if (!RequireParameter(Instance, Name, EMaterialInstanceParameterType::Texture))
	{
		return;
	}
	Instance->Modify();
	UMaterialEditingLibrary::SetMaterialInstanceTextureParameterValue(Instance, FName(*Name), Value);
	UMaterialEditingLibrary::UpdateMaterialInstance(Instance);
	RefreshEditor(Instance);
}

bool UMaterialInstanceToolset::GetStaticSwitchParameter(UMaterialInstanceConstant* Instance, const FString& Name)
{
	if (!RequireParameter(Instance, Name, EMaterialInstanceParameterType::StaticSwitch))
	{
		return false;
	}
	return UMaterialEditingLibrary::GetMaterialInstanceStaticSwitchParameterValue(Instance, FName(*Name));
}

void UMaterialInstanceToolset::SetStaticSwitchParameter(UMaterialInstanceConstant* Instance, const FString& Name, bool Value)
{
	if (!RequireParameter(Instance, Name, EMaterialInstanceParameterType::StaticSwitch))
	{
		return;
	}
	Instance->Modify();
	UMaterialEditingLibrary::SetMaterialInstanceStaticSwitchParameterValue(Instance, FName(*Name), Value);
	UMaterialEditingLibrary::UpdateMaterialInstance(Instance);
	// Unlike scalar/vector/texture, a static switch override always triggers a full shader
	// recompile that happens asynchronously; flush it synchronously to avoid a data race during
	// object destruction if the recompile hasn't finished before the instance is garbage collected.
	UMaterialEditingLibrary::RecompileMaterial(Instance->GetBaseMaterial());
	RefreshEditor(Instance);
}

// -----------------------------------------------------------------------------
// Instance management
// -----------------------------------------------------------------------------

void UMaterialInstanceToolset::SetParent(UMaterialInstanceConstant* Instance, UMaterialInterface* Parent)
{
	if (!Instance)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Instance must not be null."));
		return;
	}
	Instance->Modify();
	UMaterialEditingLibrary::SetMaterialInstanceParent(Instance, Parent);
	Instance->MarkPackageDirty();
	RefreshEditor(Instance);
}

void UMaterialInstanceToolset::ClearParameters(UMaterialInstanceConstant* Instance)
{
	if (!Instance)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Instance must not be null."));
		return;
	}
	Instance->Modify();
	UMaterialEditingLibrary::ClearAllMaterialInstanceParameters(Instance);
	UMaterialEditingLibrary::UpdateMaterialInstance(Instance);
	RefreshEditor(Instance);
}

void UMaterialInstanceToolset::SetParameterOverride(UMaterialInstanceConstant* Instance, const FString& Name, bool bOverride)
{
	if (!Instance)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Instance must not be null."));
		return;
	}
	// SetMaterialInstanceParameterOverride internally runs UpdateMaterialInstance +
	// RebuildMaterialInstanceEditor; RefreshEditor on top of that adds the Refresh() (viewport +
	// property window) that the C++ path omits.
	Instance->Modify();
	const bool bSuccess = UMaterialEditingLibrary::SetMaterialInstanceParameterOverride(Instance, FName(*Name), bOverride);
	if (!bSuccess)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Parameter \"%s\" not found in this material instance's hierarchy."), *Name));
		return;
	}
	RefreshEditor(Instance);
}

FString UMaterialInstanceToolset::Diff(const FString& OldAssetPath, const FString& NewAssetPath)
{
	return UE::ToolsetRegistry::DiffAssets<UMaterialInstanceConstant>(
		OldAssetPath, NewAssetPath, [](UMaterialInstanceConstant* Asset) { return Canonicalize(Asset); });
}

// -----------------------------------------------------------------------------
// Private helpers
// -----------------------------------------------------------------------------

TArray<FName> UMaterialInstanceToolset::GetParameterNames(UMaterialInterface* Material, EMaterialInstanceParameterType Type)
{
	TArray<FName> Names;
	switch (Type)
	{
	case EMaterialInstanceParameterType::Scalar:
		UMaterialEditingLibrary::GetScalarParameterNames(Material, Names);
		break;
	case EMaterialInstanceParameterType::Vector:
		UMaterialEditingLibrary::GetVectorParameterNames(Material, Names);
		break;
	case EMaterialInstanceParameterType::Texture:
		UMaterialEditingLibrary::GetTextureParameterNames(Material, Names);
		break;
	case EMaterialInstanceParameterType::StaticSwitch:
		UMaterialEditingLibrary::GetStaticSwitchParameterNames(Material, Names);
		break;
	}
	return Names;
}

FString UMaterialInstanceToolset::ParameterTypeLabel(EMaterialInstanceParameterType Type)
{
	switch (Type)
	{
	case EMaterialInstanceParameterType::Scalar: return TEXT("Scalar");
	case EMaterialInstanceParameterType::Vector: return TEXT("Vector");
	case EMaterialInstanceParameterType::Texture: return TEXT("Texture");
	case EMaterialInstanceParameterType::StaticSwitch: return TEXT("StaticSwitch");
	default: return TEXT("Unknown");
	}
}

bool UMaterialInstanceToolset::RequireParameter(UMaterialInstanceConstant* Instance, const FString& Name, EMaterialInstanceParameterType ExpectedType)
{
	if (!Instance)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Instance must not be null."));
		return false;
	}
	if (!GetParameterNames(Instance, ExpectedType).Contains(FName(*Name)))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Parameter \"%s\" is not a %s parameter on the material."),
			*Name, *ParameterTypeLabel(ExpectedType)));
		return false;
	}
	return true;
}

void UMaterialInstanceToolset::RefreshEditor(UMaterialInstanceConstant* Instance)
{
	UMaterialEditingLibrary::RefreshMaterialInstanceEditor(Instance);
}

TSharedPtr<FJsonValue> UMaterialInstanceToolset::Canonicalize(UMaterialInstanceConstant* Instance)
{
	const TSharedRef<FJsonObject> Parameters = MakeShared<FJsonObject>();
	for (EMaterialInstanceParameterType Type : GAllParameterTypes)
	{
		for (const FName& Name : GetParameterNames(Instance, Type))
		{
			TSharedPtr<FJsonValue> Value;
			switch (Type)
			{
			case EMaterialInstanceParameterType::Scalar:
				Value = MakeShared<FJsonValueNumber>(
					UMaterialEditingLibrary::GetMaterialInstanceScalarParameterValue(Instance, Name));
				break;
			case EMaterialInstanceParameterType::Vector:
			{
				const FLinearColor Color = UMaterialEditingLibrary::GetMaterialInstanceVectorParameterValue(Instance, Name);
				TArray<TSharedPtr<FJsonValue>> Components;
				Components.Add(MakeShared<FJsonValueNumber>(Color.R));
				Components.Add(MakeShared<FJsonValueNumber>(Color.G));
				Components.Add(MakeShared<FJsonValueNumber>(Color.B));
				Components.Add(MakeShared<FJsonValueNumber>(Color.A));
				Value = MakeShared<FJsonValueArray>(Components);
				break;
			}
			case EMaterialInstanceParameterType::Texture:
			{
				UTexture* Texture = UMaterialEditingLibrary::GetMaterialInstanceTextureParameterValue(Instance, Name);
				Value = Texture
					? TSharedPtr<FJsonValue>(MakeShared<FJsonValueString>(Texture->GetPathName()))
					: TSharedPtr<FJsonValue>(MakeShared<FJsonValueNull>());
				break;
			}
			case EMaterialInstanceParameterType::StaticSwitch:
				Value = MakeShared<FJsonValueBoolean>(
					UMaterialEditingLibrary::GetMaterialInstanceStaticSwitchParameterValue(Instance, Name));
				break;
			}
			Parameters->SetField(
				FString::Printf(TEXT("%s.%s"), *ParameterTypeLabel(Type), *Name.ToString()), Value);
		}
	}

	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("parent"), Instance->Parent ? Instance->Parent->GetPathName() : FString());
	Root->SetObjectField(TEXT("parameters"), Parameters);
	return MakeShared<FJsonValueObject>(Root);
}
