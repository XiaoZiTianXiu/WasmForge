// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "STmvMediaTextureViewer.h"

#include "GameFramework/Actor.h"
#include "MediaTexture.h"
#include "STmvMediaMipPyramid.h"
#include "STmvMediaResidencyPane.h"
#include "UObject/UObjectIterator.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "STmvMediaTextureViewer"

const FLazyName STmvMediaTextureViewer::TabId(TEXT("TmvMediaTextureViewer"));

void STmvMediaTextureViewer::Construct(const FArguments& InArgs)
{
	MipPyramid = SNew(STmvMediaMipPyramid);
	ResidencyPane = SNew(STmvMediaResidencyPane);

	ChildSlot
	[
		SNew(SVerticalBox)

		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(4.0f)
		[
			SNew(SHorizontalBox)

			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			[
				SAssignNew(TextureCombo, SComboBox<TWeakObjectPtr<UMediaTexture>>)
				.OptionsSource(&AvailableTextures)
				.OnComboBoxOpening(this, &STmvMediaTextureViewer::RefreshAvailableTextures)
				.OnGenerateWidget(this, &STmvMediaTextureViewer::OnGenerateTextureRow)
				.OnSelectionChanged(this, &STmvMediaTextureViewer::OnTextureSelectionChanged)
				[
					SNew(STextBlock)
					.Text_Lambda([this]() { return GetTextureLabel(MediaTexture.Get()); })
				]
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(8.0f, 0.0f, 0.0f, 0.0f)
			[
				MipPyramid->MakeViewControls()
			]
		]

		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		.Padding(4.0f)
		[
			SNew(SSplitter)
			.Orientation(Orient_Vertical)

			+ SSplitter::Slot()
			.Value(0.7f)
			[
				MipPyramid.ToSharedRef()
			]

			+ SSplitter::Slot()
			.Value(0.3f)
			[
				ResidencyPane.ToSharedRef()
			]
		]
	];

	RegisterActiveTimer(RefreshPeriod, FWidgetActiveTimerDelegate::CreateSP(this, &STmvMediaTextureViewer::OnRefreshTimer));
}

UMediaTexture* STmvMediaTextureViewer::GetMediaTexture() const
{
	return MediaTexture.Get();
}

void STmvMediaTextureViewer::SetMediaTexture(UMediaTexture* InMediaTexture)
{
	if (MediaTexture.Get() != InMediaTexture)
	{
		ResidencyPane->ResetSelection();
	}
	MediaTexture = InMediaTexture;
	MipPyramid->SetMediaTexture(InMediaTexture);
}

FText STmvMediaTextureViewer::GetTextureLabel(const UMediaTexture* InTexture)
{
	if (!InTexture)
	{
		return LOCTEXT("NoTextureSelected", "Select a media texture...");
	}

	// A media plate's texture is easier to recognize by its actor.
	if (const AActor* OwningActor = InTexture->GetTypedOuter<AActor>())
	{
		return FText::Format(LOCTEXT("ActorTextureLabel", "{0}  -  {1}"), FText::FromString(OwningActor->GetActorNameOrLabel()), FText::FromString(InTexture->GetName()));
	}
	if (InTexture->IsAsset())
	{
		return FText::FromString(InTexture->GetName());
	}
	return FText::Format(LOCTEXT("TransientTextureLabel", "{0}  (transient)"), FText::FromString(InTexture->GetName()));
}

void STmvMediaTextureViewer::RefreshAvailableTextures()
{
	AvailableTextures.Reset();
	for (UMediaTexture* Texture : TObjectRange<UMediaTexture>())
	{
		// Skips templates, and textures still at their 2x2 placeholder size because no frame has arrived.
		constexpr int32 MinimumSize = 3;
		if (Texture && !Texture->IsTemplate() && Texture->GetSurfaceWidth() >= MinimumSize && Texture->GetSurfaceHeight() >= MinimumSize)
		{
			AvailableTextures.Add(Texture);
		}
	}
	TextureCombo->RefreshOptions();
}

TSharedRef<SWidget> STmvMediaTextureViewer::OnGenerateTextureRow(TWeakObjectPtr<UMediaTexture> InTexture) const
{
	return SNew(STextBlock).Text(GetTextureLabel(InTexture.Get()));
}

void STmvMediaTextureViewer::OnTextureSelectionChanged(TWeakObjectPtr<UMediaTexture> InTexture, ESelectInfo::Type InSelectInfo)
{
	// Direct changes come from RefreshOptions, not from the user.
	if (InSelectInfo != ESelectInfo::Direct)
	{
		SetMediaTexture(InTexture.Get());
	}
}

EActiveTimerReturnType STmvMediaTextureViewer::OnRefreshTimer(double InCurrentTime, float InDeltaTime)
{
	const UMediaTexture* Texture = MediaTexture.Get();
	MipPyramid->Refresh();
	ResidencyPane->SetTextureWidth(Texture ? static_cast<int32>(Texture->GetWidth()) : 0);
	ResidencyPane->Refresh();
	return EActiveTimerReturnType::Continue;
}

#undef LOCTEXT_NAMESPACE
