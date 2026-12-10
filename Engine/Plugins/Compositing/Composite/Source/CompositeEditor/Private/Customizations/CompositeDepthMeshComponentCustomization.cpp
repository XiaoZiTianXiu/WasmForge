// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CompositeDepthMeshComponentCustomization.h"

#include "CompositeCustomizationHelpers.h"
#include "Components/CompositeDepthMeshComponent.h"
#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "Engine/Texture.h"
#include "Framework/Notifications/NotificationManager.h"
#include "IDetailPropertyRow.h"
#include "IDetailGroup.h"
#include "IPropertyUtilities.h"
#include "Layout/Visibility.h"
#include "Misc/Attribute.h"
#include "PropertyHandle.h"
#include "ScopedTransaction.h"
#include "SMediaProfileSourceTexturePicker.h"
#include "Styling/AppStyle.h"
#include "SWarningOrErrorBox.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/Text/STextBlock.h"
#include "UI/CompositeDepthPassListOwner.h"
#include "UI/SCompositePassTreePanel.h"

#define LOCTEXT_NAMESPACE "FCompositeDepthMeshComponentCustomization"

namespace UE::Composite::Private
{
	/**
	 * Re-add a property as a custom row, appended after the category's existing custom rows. Custom rows
	 * always precede default ones, so a property has to be customized for anything else to appear after it.
	 * Returns null when the property is absent from the layout.
	 */
	static IDetailPropertyRow* AddDepthMeshProperty(IDetailLayoutBuilder& DetailBuilder, IDetailCategoryBuilder& Category, FName PropertyName)
	{
		const TSharedRef<IPropertyHandle> Handle = DetailBuilder.GetProperty(PropertyName, UCompositeDepthMeshComponent::StaticClass());
		if (!Handle->IsValidHandle())
		{
			return nullptr;
		}

		DetailBuilder.HideProperty(Handle);

		return &Category.AddProperty(Handle);
	}

	/**
	 * Should the generate button act on this component? Shared by the row's visibility and its click handler so
	 * that a multi-selection cannot regenerate a component the warning was not raised for.
	 */
	static bool NeedsGridMesh(const TWeakObjectPtr<UCompositeDepthMeshComponent>& WeakComponent)
	{
		const UCompositeDepthMeshComponent* Component = WeakComponent.Get();

		return Component != nullptr && !Component->IsGridMeshUpToDate();
	}

	/**
	 * Report a failed generation. The warning row is driven by the mesh still not matching, so on failure it stays
	 * exactly as it was, which reads as the button having done nothing at all. The reasons only reach the log, so
	 * this points there rather than restating them.
	 */
	static void NotifyGridMeshGenerationFailed()
	{
		FNotificationInfo Info(LOCTEXT("GenerateGridMeshFailedNotification", "Failed to generate the depth grid mesh. See the Output Log for details."));
		Info.ExpireDuration = 5.0f;
		Info.Image = FAppStyle::GetBrush(TEXT("Icons.WarningWithColor"));

		FSlateNotificationManager::Get().AddNotification(Info);
	}

	/** Depth mesh components behind the objects being customized. */
	static TArray<TWeakObjectPtr<UCompositeDepthMeshComponent>> GetCustomizedDepthMeshComponents(IDetailLayoutBuilder& DetailBuilder)
	{
		TArray<TWeakObjectPtr<UObject>> CustomizedObjects;
		DetailBuilder.GetObjectsBeingCustomized(CustomizedObjects);

		TArray<TWeakObjectPtr<UCompositeDepthMeshComponent>> Components;

		for (const TWeakObjectPtr<UObject>& WeakObject : CustomizedObjects)
		{
			UCompositeDepthMeshComponent* Component = Cast<UCompositeDepthMeshComponent>(WeakObject.Get());

			// Archetypes are excluded like CallInEditor buttons exclude them: generation assigns a mesh to a
			// concrete instance, and a Blueprint defaults panel has none.
			if (Component && !Component->HasAnyFlags(RF_ArchetypeObject))
			{
				Components.Add(Component);
			}
		}

		return Components;
	}
}

TSharedRef<IDetailCustomization> FCompositeDepthMeshComponentCustomization::MakeInstance()
{
	return MakeShared<FCompositeDepthMeshComponentCustomization>();
}

void FCompositeDepthMeshComponentCustomization::CustomizeDetails(const TSharedPtr<IDetailLayoutBuilder>& DetailBuilder)
{
	CachedDetailBuilder = DetailBuilder;
	IDetailCustomization::CustomizeDetails(DetailBuilder);
}

void FCompositeDepthMeshComponentCustomization::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
	using namespace UE::Composite::Private;

	// Promote "Composite" category
	IDetailCategoryBuilder& CompositeCategory = DetailBuilder.EditCategory("Composite", FText::GetEmpty(), ECategoryPriority::Important);

	// Re-added in the order the panel has always shown them, not declaration order. Any property left as a
	// default row would fall below the generate button.
	if (IDetailPropertyRow* DepthTextureRow = AddDepthMeshProperty(DetailBuilder, CompositeCategory, GET_MEMBER_NAME_CHECKED(UCompositeDepthMeshComponent, DepthTexture)))
	{
		const TSharedRef<IPropertyHandle> DepthTextureHandle = DepthTextureRow->GetPropertyHandle().ToSharedRef();

		DepthTextureRow->CustomWidget()
		.NameContent()
		[
			DepthTextureHandle->CreatePropertyNameWidget()
		]
		.ValueContent()
		[
			SNew(SMediaProfileSourceTexturePicker)
			.TexturePropertyHandle(DepthTextureHandle)
			.ThumbnailPool(CachedDetailBuilder.IsValid() ? CachedDetailBuilder.Pin()->GetThumbnailPool() : nullptr)
			.AllowedClass(UTexture::StaticClass())
			.OnShouldFilterAsset_Lambda([Handle = DepthTextureHandle](const FAssetData& AssetData)
			{
				return CompositeCustomizationHelpers::ShouldFilterAssetByAllowedClasses(AssetData, Handle);
			})
		];
	}

	AddDepthMeshProperty(DetailBuilder, CompositeCategory, GET_MEMBER_NAME_CHECKED(UCompositeDepthMeshComponent, GridResolution));

	AddGenerateGridMeshRow(CompositeCategory, GetCustomizedDepthMeshComponents(DetailBuilder));

	AddDepthMeshProperty(DetailBuilder, CompositeCategory, GET_MEMBER_NAME_CHECKED(UCompositeDepthMeshComponent, ScaleFactor));

	AddDepthMeshProperty(DetailBuilder, CompositeCategory, GET_MEMBER_NAME_CHECKED(UCompositeDepthMeshComponent, DepthTextureFilter));
	AddDepthMeshProperty(DetailBuilder, CompositeCategory, GET_MEMBER_NAME_CHECKED(UCompositeDepthMeshComponent, DepthPrecision));

	DetailBuilder.HideProperty(GET_MEMBER_NAME_CHECKED(UCompositeDepthMeshComponent, DepthPasses), UCompositeDepthMeshComponent::StaticClass());
	const TArray<TWeakObjectPtr<UCompositeDepthMeshComponent>> Components = DetailBuilder.GetObjectsOfTypeBeingCustomized<UCompositeDepthMeshComponent>();
	if (Components.Num() == 1)
	{
		const TWeakObjectPtr<UCompositeDepthMeshComponent> WeakComponent = Components[0];
		CompositeCategory.AddCustomRow(LOCTEXT("DepthProcessingStatus", "Depth Processing Status"))
		.Visibility(TAttribute<EVisibility>::CreateLambda([WeakComponent]
		{
			return WeakComponent.IsValid() && !WeakComponent->GetDepthProcessingWarning().IsEmpty()
				? EVisibility::Visible : EVisibility::Collapsed;
		}))
		.WholeRowContent()
		[
			SNew(SWarningOrErrorBox)
			.MessageStyle(EMessageStyle::Warning)
			.Message_Lambda([WeakComponent]
			{
				return WeakComponent.IsValid() ? WeakComponent->GetDepthProcessingWarning() : FText::GetEmpty();
			})
		];

		IDetailGroup& Group = CompositeCategory.AddGroup("DepthProcessing", LOCTEXT("DepthProcessing", "Depth Processing"), false, true);
		Group.AddWidgetRow().WholeRowContent()
		[
			SNew(SCompositePassTreePanel, MakeShared<FCompositeDepthPassListOwner>(WeakComponent))
			.OnLayoutSizeChanged(FSimpleDelegate::CreateLambda([Utilities = TWeakPtr<IPropertyUtilities>(DetailBuilder.GetPropertyUtilities())]
			{
				if (TSharedPtr<IPropertyUtilities> PinnedUtilities = Utilities.Pin())
				{
					PinnedUtilities->RequestRefresh();
				}
			}))
		];
	}
	else
	{
		CompositeCategory.AddCustomRow(LOCTEXT("DepthProcessing", "Depth Processing")).WholeRowContent()
		[
			SNew(STextBlock)
			.Text(LOCTEXT("SelectOneDepthMesh", "Select one depth mesh to edit its processing stack."))
			.Font(IDetailLayoutBuilder::GetDetailFont())
		];
	}
}

void FCompositeDepthMeshComponentCustomization::AddGenerateGridMeshRow(IDetailCategoryBuilder& Category, const TArray<TWeakObjectPtr<UCompositeDepthMeshComponent>>& Components)
{
	using namespace UE::Composite::Private;

	if (Components.IsEmpty())
	{
		return;
	}

	const FText ButtonLabel = LOCTEXT("GenerateGridMeshLabel", "Generate Grid Mesh");

	Category.AddCustomRow(ButtonLabel)
	.RowTag(TEXT("GenerateGridMesh"))
	// Bound rather than resolved once, so the row disappears as soon as the mesh is regenerated.
	.Visibility(TAttribute<EVisibility>::CreateLambda([Components]()
	{
		return Components.ContainsByPredicate(&NeedsGridMesh) ? EVisibility::Visible : EVisibility::Collapsed;
	}))
	.WholeRowContent()
	[
		SNew(SWarningOrErrorBox)
		.MessageStyle(EMessageStyle::Warning)
		.Message(LOCTEXT("GridMeshOutOfDateMessage", "The assigned mesh was not built for this grid resolution."))
		[
			SNew(SButton)
			.Text(ButtonLabel)
			.ToolTipText(LOCTEXT("GenerateGridMeshToolTip", "Rebuild the depth mesh for the grid resolution above."))
			.OnClicked_Lambda([WeakComponents = Components]()
			{
				FScopedTransaction Transaction(LOCTEXT("GenerateGridMeshTransaction", "Generate Grid Mesh"));

				bool bAnyFailed = false;

				for (const TWeakObjectPtr<UCompositeDepthMeshComponent>& WeakComponent : WeakComponents)
				{
					if (NeedsGridMesh(WeakComponent))
					{
						// Not short-circuited: every selected component is still worth attempting.
						bAnyFailed |= !WeakComponent->GenerateGridMesh();
					}
				}

				if (bAnyFailed)
				{
					NotifyGridMeshGenerationFailed();
				}

				return FReply::Handled();
			})
		]
	];
}

#undef LOCTEXT_NAMESPACE
