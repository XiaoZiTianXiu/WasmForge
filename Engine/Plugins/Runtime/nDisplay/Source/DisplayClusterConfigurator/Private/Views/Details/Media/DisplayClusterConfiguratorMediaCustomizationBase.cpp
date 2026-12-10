// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Views/Details/Media/DisplayClusterConfiguratorMediaCustomizationBase.h"
#include "Views/Details/Media/DisplayClusterConfiguratorMediaCustomizationCVars.h"
#include "Views/Details/Media/DisplayClusterConfiguratorMediaTileUtils.h"
#include "Views/Details/Media/DisplayClusterConfiguratorMediaUtils.h"

#include "Components/DisplayClusterICVFXCameraComponent.h"

#include "DisplayClusterConfigurationTypes.h"
#include "DisplayClusterConfigurationTypes_Bloom.h"
#include "DisplayClusterConfigurationTypes_Media.h"
#include "DisplayClusterConfiguratorBlueprintEditor.h"
#include "DisplayClusterConfiguratorUtils.h"
#include "DisplayClusterRootActor.h"

#include "IDetailChildrenBuilder.h"
#include "IPropertyUtilities.h"
#include "PropertyHandle.h"
#include "ScopedTransaction.h"
#include "UObject/UnrealType.h"


#define LOCTEXT_NAMESPACE "FDisplayClusterConfiguratorMediaFullFrameCustomizationBase"


FDisplayClusterConfiguratorMediaFullFrameCustomizationBase::FDisplayClusterConfiguratorMediaFullFrameCustomizationBase()
{
	// Subscribe for auto-configure event
	FDisplayClusterConfiguratorMediaUtils::Get().OnMediaResetToDefaults().AddRaw(this, &FDisplayClusterConfiguratorMediaFullFrameCustomizationBase::OnAutoConfigureRequested);
}

FDisplayClusterConfiguratorMediaFullFrameCustomizationBase::~FDisplayClusterConfiguratorMediaFullFrameCustomizationBase()
{
	// Unsubscribe from auto-configure event
	FDisplayClusterConfiguratorMediaUtils::Get().OnMediaResetToDefaults().RemoveAll(this);
}

void FDisplayClusterConfiguratorMediaFullFrameCustomizationBase::CustomizeChildren(TSharedRef<IPropertyHandle> InPropertyHandle, IDetailChildrenBuilder& InChildBuilder, IPropertyTypeCustomizationUtils& InCustomizationUtils)
{
	bBloomCameraMapMedia = false;
	for (TSharedPtr<IPropertyHandle> ParentHandle = InPropertyHandle->GetParentHandle(); ParentHandle.IsValid(); ParentHandle = ParentHandle->GetParentHandle())
	{
		const FStructProperty* StructProperty = CastField<FStructProperty>(ParentHandle->GetProperty());
		if (StructProperty && StructProperty->Struct == FDisplayClusterConfiguration_BloomCameraMap::StaticStruct())
		{
			bBloomCameraMapMedia = true;
			break;
		}
	}

	if (CVarMediaAutoInitializationEnabled.GetValueOnGameThread())
	{
		// Subscribe for change callbacks
		if (MediaObjectHandle->IsValidHandle())
		{
			MediaObjectHandle->SetOnPropertyValueChanged(FSimpleDelegate::CreateSP(this, &FDisplayClusterConfiguratorMediaFullFrameCustomizationBase::OnMediaObjectChanged));
		}
	}

	FDisplayClusterConfiguratorBaseTypeCustomization::CustomizeChildren(InPropertyHandle, InChildBuilder, InCustomizationUtils);
}

void FDisplayClusterConfiguratorMediaFullFrameCustomizationBase::ModifyMediaObjectParameters()
{
	// Nothing to do if disabled by a CVar
	if (!CVarMediaAutoInitializationEnabled.GetValueOnGameThread())
	{
		return;
	}

	// Validate object being edited
	if (!EditingObject.IsValid())
	{
		return;
	}

	UObject* Owner = EditingObject.Get();
	if (!MediaObjectHandle->IsValidHandle() || !Owner)
	{
		return;
	}

	// Get media object
	UObject* NewMediaObject = nullptr;
	if (MediaObjectHandle->GetValue(NewMediaObject) != FPropertyAccess::Success)
	{
		return;
	}

	if (!NewMediaObject)
	{
		return;
	}

	// Find a suitable initializer, and let it process new media data
	if (IDisplayClusterModularFeatureMediaInitializer* Initializer = UE::DisplayClusterConfigurator::MediaTiles::FindMediaInitializer(NewMediaObject))
	{
		FScopedTransaction Transaction(LOCTEXT("ResetMediaSettings", "Reset Media Settings"));

		NewMediaObject->Modify();

		PerformMediaInitialization(Owner, NewMediaObject, Initializer);
	}
}

bool FDisplayClusterConfiguratorMediaFullFrameCustomizationBase::PerformMediaInitialization(UObject* Owner, UObject* MediaObject, IDisplayClusterModularFeatureMediaInitializer* Initializer)
{
	FMediaObjectOwnerInfo OwnerInfo;
	const bool bGotOwnerData = GetOwnerData(Owner, OwnerInfo);

	if (bGotOwnerData && Initializer)
	{
		return UE::DisplayClusterConfigurator::MediaTiles::InitializeMediaObject(MediaObject, OwnerInfo, nullptr, Initializer);
	}

	return false;
}

bool FDisplayClusterConfiguratorMediaFullFrameCustomizationBase::GetOwnerData(const UObject* Owner, FMediaObjectOwnerInfo& OutOwnerInfo) const
{
	if (Owner && Owner->IsA<UDisplayClusterICVFXCameraComponent>())
	{
		// Cameras are numbered among the cameras of the actor that owns them
		const TArray<FString> ICVFXCameraNames = UE::DisplayClusterConfigurator::MediaTiles::GetICVFXCameraNames(GetOwningActor());
		if (!UE::DisplayClusterConfigurator::MediaTiles::GetOwnerInfo(Owner, ICVFXCameraNames, OutOwnerInfo))
		{
			return false;
		}

		if (bBloomCameraMapMedia)
		{
			OutOwnerInfo = FDisplayClusterConfiguratorMediaUtils::GetBloomMapOwnerInfo(OutOwnerInfo.OwnerName, OutOwnerInfo.OwnerUniqueIdx);
		}

		return true;
	}
	else if (Owner && (Owner->IsA<UDisplayClusterConfigurationViewport>() || Owner->IsA<UDisplayClusterConfigurationClusterNode>()))
	{
		return UE::DisplayClusterConfigurator::MediaTiles::GetOwnerInfo(Owner, {}, OutOwnerInfo);
	}
	else if (const ADisplayClusterRootActor* RootActor = Cast<ADisplayClusterRootActor>(Owner))
	{
		return GetOwnerData(RootActor, OutOwnerInfo);
	}
	else
	{
		checkNoEntry();
	}

	return false;
}

bool FDisplayClusterConfiguratorMediaFullFrameCustomizationBase::GetOwnerData(const ADisplayClusterRootActor* RootActor, FMediaObjectOwnerInfo& OutOwnerInfo) const
{
	OutOwnerInfo = FDisplayClusterConfiguratorMediaUtils::GetBloomMapOwnerInfo();
	return RootActor != nullptr;
}

AActor* FDisplayClusterConfiguratorMediaFullFrameCustomizationBase::GetOwningActor() const
{
	if (UDisplayClusterICVFXCameraComponent* ICVFXCameraComponent = Cast<UDisplayClusterICVFXCameraComponent>(EditingObject))
	{
		// For instances
		if (AActor* Actor = ICVFXCameraComponent->GetOwner())
		{
			return Actor;
		}
		// For DCRA configurator
		else if (FDisplayClusterConfiguratorBlueprintEditor* BlueprintEditor = FDisplayClusterConfiguratorUtils::GetBlueprintEditorForObject(ICVFXCameraComponent))
		{
			return BlueprintEditor->GetPreviewActor();
		}
	}

	return nullptr;
}

void FDisplayClusterConfiguratorMediaFullFrameCustomizationBase::OnMediaObjectChanged()
{
	ModifyMediaObjectParameters();
}

void FDisplayClusterConfiguratorMediaFullFrameCustomizationBase::OnAutoConfigureRequested(UObject* InEditingObject)
{
	ModifyMediaObjectParameters();
}


//
// Common customization
//

void FDisplayClusterConfiguratorMediaTileCustomizationBase::CustomizeChildren(TSharedRef<IPropertyHandle> InPropertyHandle, IDetailChildrenBuilder& InChildBuilder, IPropertyTypeCustomizationUtils& InCustomizationUtils)
{
	if (CVarMediaAutoInitializationEnabled.GetValueOnGameThread())
	{
		// Subscribe for change callbacks
		if (TilePosHandle->IsValidHandle())
		{
			TilePosHandle->SetOnPropertyValueChanged(FSimpleDelegate::CreateSP(this, &FDisplayClusterConfiguratorMediaTileCustomizationBase::OnTilePositionChanged));
			TilePosHandle->SetOnChildPropertyValueChanged(FSimpleDelegate::CreateSP(this, &FDisplayClusterConfiguratorMediaTileCustomizationBase::OnTilePositionChanged));
		}
	}

	FDisplayClusterConfiguratorMediaFullFrameCustomizationBase::CustomizeChildren(InPropertyHandle, InChildBuilder, InCustomizationUtils);
}

bool FDisplayClusterConfiguratorMediaTileCustomizationBase::PerformMediaInitialization(UObject* Owner, UObject* MediaObject, IDisplayClusterModularFeatureMediaInitializer* Initializer)
{
	FMediaObjectOwnerInfo OwnerInfo;
	const bool bGotOwnerData = GetOwnerData(Owner, OwnerInfo);

	if (bGotOwnerData)
	{
		// Get input tile position
		const FIntPoint TilePos = GetEditedTilePos();
		if (TilePos.X != FIntPoint::NoneValue.X && TilePos.Y != FIntPoint::NoneValue.Y)
		{
			if (Initializer)
			{
				return UE::DisplayClusterConfigurator::MediaTiles::InitializeMediaObject(MediaObject, OwnerInfo, &TilePos, Initializer);
			}
		}
	}

	return false;
}

FIntPoint FDisplayClusterConfiguratorMediaTileCustomizationBase::GetEditedTilePos() const
{
	FIntPoint TilePos = FIntPoint::NoneValue;

	// Children 0 and 1 correspond to X and Y subproperties of FIntPoint
	TilePosHandle->GetChildHandle(0)->GetValue(TilePos.X);
	TilePosHandle->GetChildHandle(1)->GetValue(TilePos.Y);

	return TilePos;
}

void FDisplayClusterConfiguratorMediaTileCustomizationBase::OnTilePositionChanged()
{
	ModifyMediaObjectParameters();
}

#undef LOCTEXT_NAMESPACE
