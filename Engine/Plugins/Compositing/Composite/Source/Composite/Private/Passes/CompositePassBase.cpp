// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Passes/CompositePassBase.h"

#include "CompositeActor.h"
#include "UObject/UnrealType.h"

UE::CompositeCore::ResourceId FCompositeTraversalContext::FindOrCreateExternalTexture(TWeakObjectPtr<UTexture> InTexture, UE::CompositeCore::FResourceMetadata InMetadata)
{
	int32 TextureIndex = ExternalTextures.IndexOfByPredicate([&InTexture, &InMetadata](const UE::CompositeCore::FExternalTexture& InExternalTexture)
		{
			return (InExternalTexture.Texture.Get() == InTexture.Get()) && (InExternalTexture.Metadata == InMetadata);
		}
	);

	if (TextureIndex == INDEX_NONE)
	{
		ExternalTextures.Add(UE::CompositeCore::FExternalTexture{ MoveTemp(InTexture), MoveTemp(InMetadata) });

		TextureIndex = ExternalTextures.Num() - 1;
	}

	return UE::CompositeCore::MakeExternalResourceId(TextureIndex);
}

const TArray<UE::CompositeCore::FExternalTexture>& FCompositeTraversalContext::GetExternalTextures() const
{
	return ExternalTextures;
}

UCompositePassBase::UCompositePassBase(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// Ensure instances are always transactional
	if (!HasAnyFlags(RF_ClassDefaultObject))
	{
		SetFlags(RF_Transactional);
	}

#if WITH_EDITOR
	DisplayName = GetClass()->GetDisplayNameText().ToString();
#endif
}

UCompositePassBase::~UCompositePassBase() = default;

bool UCompositePassBase::GetIsEnabled() const
{
	return bIsEnabled;
}

void UCompositePassBase::SetIsEnabled(bool bInEnabled)
{
	bIsEnabled = bInEnabled;
}

#if WITH_EDITOR
void UCompositePassBase::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	if (PropertyChangedEvent.GetMemberPropertyName() == GET_MEMBER_NAME_CHECKED(ThisClass, bIsEnabled))
	{
		SetIsEnabled(bIsEnabled);
	}
}

bool UCompositePassBase::CanEditChange(const FProperty* InProperty) const
{
	return Super::CanEditChange(InProperty);
}
#endif //WITH_EDITOR
