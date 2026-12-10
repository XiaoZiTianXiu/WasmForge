// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NiagaraSpriteRendererDetails.h"
#include "DetailLayoutBuilder.h"
#include "DetailCategoryBuilder.h"
#include "IDetailChildrenBuilder.h"
#include "IDetailPropertyRow.h"
#include "DetailWidgetRow.h"
#include "PropertyCustomizationHelpers.h"
#include "PropertyHandle.h"
#include "Widgets/Layout/SExpandableArea.h"

#include "NiagaraEditorSettings.h"
#include "NiagaraSpriteRendererProperties.h"
#include "SNiagaraSpriteCutoutEditor.h"

#define LOCTEXT_NAMESPACE "NiagaraSpriteRendererDetails"

TSharedRef<IDetailCustomization> FNiagaraSpriteRendererDetails::MakeInstance()
{
	return MakeShared<FNiagaraSpriteRendererDetails>();
}

void FNiagaraSpriteRendererDetails::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
	static const FName OrderedCategories[] =
	{
		FName("Sprite Rendering"),
		FName("Sorting"),
		FName("Visibility"),
	};

	static const FName CollapsedCategories[] =
	{
		FName("SubUV"),
		FName("Cutout"),
		FName("Bindings"),
		FName("Rendering"),
		FName("Scalability"),
	};
	SetupCategories(DetailBuilder, MakeArrayView(OrderedCategories), MakeArrayView(CollapsedCategories));

#if WITH_EDITORONLY_DATA
	const TArray<TWeakObjectPtr<UObject>>& Selected = DetailBuilder.GetSelectedObjects();
	if (Selected.Num() == 1)
	{
		if (UNiagaraSpriteRendererProperties* Props = Cast<UNiagaraSpriteRendererProperties>(Selected[0].Get()))
		{
			TWeakObjectPtr<UNiagaraSpriteRendererProperties> WeakProps(Props);
			TSharedRef<IPropertyHandle> CutoutVertsHandle = DetailBuilder.GetProperty(
				GET_MEMBER_NAME_CHECKED(UNiagaraSpriteRendererProperties, CutoutCustomVertices),
				UNiagaraSpriteRendererProperties::StaticClass());

			IDetailCategoryBuilder& CutoutCategory = DetailBuilder.EditCategory(FName("Cutout"));

			TArray<TSharedRef<IPropertyHandle>> CutoutProperties;
			CutoutCategory.GetDefaultProperties(CutoutProperties);

			for (const TSharedRef<IPropertyHandle>& Handle : CutoutProperties)
			{
				DetailBuilder.HideProperty(Handle);
				if (Handle->GetProperty() != CutoutVertsHandle->GetProperty())
				{
					CutoutCategory.AddProperty(Handle);
				}
			}

			TAttribute<EVisibility> EditorVisibility = TAttribute<EVisibility>::CreateLambda(
				[CutoutVertsHandle]()
				{
					return CutoutVertsHandle->IsEditable() ? EVisibility::Visible : EVisibility::Collapsed;
				}
			);

			CutoutCategory.AddCustomRow(LOCTEXT("CutoutEditorFilterText", "Cutout Editor"))
				.Visibility(EditorVisibility)
				.WholeRowContent()
				[
					SNew(SNiagaraSpriteCutoutEditor)
					.Properties(WeakProps)
					.CutoutVerticesHandle(CutoutVertsHandle)
				];
		}
	}
#endif
}

#undef LOCTEXT_NAMESPACE
