// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_EDITOR
#include "ShallowWaterRiverDetails.h"
#include "PropertyHandle.h"
#include "DetailLayoutBuilder.h"
#include "DetailCategoryBuilder.h"
#include "DetailWidgetRow.h"
#include "PropertyCustomizationHelpers.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Layout/SBox.h"
#include "Styling/AppStyle.h"
#include "PropertyEditorModule.h"
#include "Modules/ModuleManager.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SUniformGridPanel.h"
#include "GameDelegates.h"
#include "IAssetTools.h"
#include "IDetailChildrenBuilder.h"
#include "IDetailPropertyRow.h"
#include "ShallowWaterRiverActor.h"
#include "EditorModeManager.h"
#include "Engine/World.h"
#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "ShallowWaterRiverDetails"

TSharedRef<IDetailCustomization> FShallowWaterRiverDetails::MakeInstance()
{
	return MakeShareable(new FShallowWaterRiverDetails);
}

FShallowWaterRiverDetails::~FShallowWaterRiverDetails()
{
	/*
	if (GEngine)
	{
		GEngine->OnWorldDestroyed().RemoveAll(this);
	}

	FGameDelegates::Get().GetEndPlayMapDelegate().RemoveAll(this);
	*/
}

void FShallowWaterRiverDetails::OnPiEEnd()
{
	UE_LOGF(LogTemp, Log, "onPieEnd");
	if (Component.IsValid())
	{
		if (Component->GetOutermost()->HasAnyPackageFlags(PKG_PlayInEditor))
		{
			UE_LOGF(LogTemp, Log, "onPieEnd - has package flags");
			UWorld* TheWorld = UWorld::FindWorldInPackage(Component->GetOutermost());
			if (TheWorld)
			{
				OnWorldDestroyed(TheWorld);
			}
		}
	}
}

void FShallowWaterRiverDetails::OnWorldDestroyed(class UWorld* InWorld)
{
	// We have to clear out any temp data interfaces that were bound to the component's package when the world goes away or otherwise
	// we'll report GC leaks..
	if (Component.IsValid())
	{
		if (Component->GetWorld() == InWorld)
		{
			UE_LOGF(LogTemp, Log, "OnWorldDestroyed - matched up");
			Builder = nullptr;
		}
	}
}

void FShallowWaterRiverDetails::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
	FPropertyEditorModule& PropertyModule = FModuleManager::GetModuleChecked<FPropertyEditorModule>("PropertyEditor");

	Builder = &DetailBuilder;

	// Cache the component being customized so the button/property enable-states can query paint mode.
	{
		TArray<TWeakObjectPtr<UObject>> Customized;
		DetailBuilder.GetObjectsBeingCustomized(Customized);
		for (const TWeakObjectPtr<UObject>& Obj : Customized)
		{
			if (UShallowWaterRiverComponent* Comp = Cast<UShallowWaterRiverComponent>(Obj.Get()))
			{
				Component = Comp;
				break;
			}
		}
	}

	// Grey out Render State while painting (switching it tears down the live preview swap).
	{
		TSharedRef<IPropertyHandle> RenderStateHandle = DetailBuilder.GetProperty(
			GET_MEMBER_NAME_CHECKED(UShallowWaterRiverComponent, RenderState));
		// EditDefaultProperty can return null if the row isn't in the default layout (hidden/customized away).
		if (IDetailPropertyRow* RenderStateRow = DetailBuilder.EditDefaultProperty(RenderStateHandle))
		{
			RenderStateRow->IsEnabled(TAttribute<bool>::CreateSP(this, &FShallowWaterRiverDetails::IsNotPainting));
		}
	}

	static const FName ParamUtilitiesName = TEXT("ShallowWaterRiverComponent_Utilities");
	IDetailCategoryBuilder& CustomCategory = DetailBuilder.EditCategory(ParamUtilitiesName, LOCTEXT("ParamUtilsCategoryName", "Utilities"), ECategoryPriority::Important);

	CustomCategory.AddCustomRow(FText::GetEmpty())
		.WholeRowContent()
		.HAlign(HAlign_Left)
		[
			SNew(SBox)
			.MaxDesiredWidth(420.f)
			[
				SNew(SUniformGridPanel)
				.SlotPadding(2.0f)
				.MinDesiredSlotWidth(120.f)
				+ SUniformGridPanel::Slot(0, 0)
				[
					SNew(SButton)
					.OnClicked(this, &FShallowWaterRiverDetails::OnResetSelectedSystem)
					.ToolTipText(LOCTEXT("ResetSystemButtonTooltip", "Resets the river system."))
					.HAlign(HAlign_Center)
					[
						SNew(STextBlock)
						.Text(LOCTEXT("ResetSystemButton", "Reset"))
					]
				]
				+ SUniformGridPanel::Slot(1, 0)
				[
					SNew(SButton)
					.OnClicked(this, &FShallowWaterRiverDetails::OnBakeSelectedSystem)
					.IsEnabled(this, &FShallowWaterRiverDetails::IsNotPainting)
					.ToolTipText(LOCTEXT("BakeSystemButtonTooltip", "Bakes the river system. Disabled while painting inputs."))
					.HAlign(HAlign_Center)
					[
						SNew(STextBlock)
						.Text(LOCTEXT("BakeSystemButton", "Bake"))
					]
				]
				+ SUniformGridPanel::Slot(2, 0)
				[
					SNew(SButton)
					.OnClicked(this, &FShallowWaterRiverDetails::OnPaintInputs)
					.ToolTipText(LOCTEXT("PaintInputsButtonTooltip", "Toggle the Water Input Paint mode to paint sim/material input textures on the water bodies."))
					.HAlign(HAlign_Center)
					[
						SNew(STextBlock)
						.Text(this, &FShallowWaterRiverDetails::GetPaintButtonText)
					]
				]
			]
		];
}

FReply FShallowWaterRiverDetails::OnPaintInputs()
{
	// Toggle the editor mode by ID (defined in WaterAdvancedEditor's UWaterInputPaintEdMode).
	// Decoupled by name so this runtime-module customization needn't depend on the editor module.
	// The mode's tool reads the current actor selection to find the ShallowWaterRiver component.
	// Deactivating runs the tool's Shutdown, which restores the water materials and bakes the canvases.
	static const FEditorModeID WaterInputPaintModeId = TEXT("EM_WaterInputPaint");
	if (GLevelEditorModeTools().IsModeActive(WaterInputPaintModeId))
	{
		GLevelEditorModeTools().DeactivateMode(WaterInputPaintModeId);
	}
	else
	{
		GLevelEditorModeTools().ActivateMode(WaterInputPaintModeId);
	}
	return FReply::Handled();
}

FText FShallowWaterRiverDetails::GetPaintButtonText() const
{
	return IsNotPainting()
		? LOCTEXT("PaintInputsButton", "Paint Inputs")
		: LOCTEXT("StopPaintingButton", "Stop Painting");
}

bool FShallowWaterRiverDetails::IsNotPainting() const
{
	// Use the editor mode's active state - the same authoritative signal OnPaintInputs() toggles - rather
	// than the per-component bInputPaintPreviewActive flag. With multiple rivers selected, the tool targets
	// the first selected river (which may differ from this customized Component), so the per-component flag
	// could report the wrong river and make the button label / Bake enable-state lie. The mode being active
	// is the true "are we painting" signal regardless of which river the tool latched onto.
	static const FEditorModeID WaterInputPaintModeId = TEXT("EM_WaterInputPaint");
	return !GLevelEditorModeTools().IsModeActive(WaterInputPaintModeId);
}

FReply FShallowWaterRiverDetails::OnResetSelectedSystem()
{
	if (!Builder)
		return FReply::Handled();

	// If we're painting, leave paint mode first. Deactivating the EdMode runs the tool's Shutdown,
	// which restores the water materials and bakes the painted canvases - then the reset below runs the sim.
	static const FEditorModeID WaterInputPaintModeId = TEXT("EM_WaterInputPaint");
	if (GLevelEditorModeTools().IsModeActive(WaterInputPaintModeId))
	{
		GLevelEditorModeTools().DeactivateMode(WaterInputPaintModeId);
	}

	const TArray< TWeakObjectPtr<UObject> >& SelectedObjects = Builder->GetSelectedObjects();

	for (int32 Idx = 0; Idx < SelectedObjects.Num(); ++Idx)
	{
		if (SelectedObjects[Idx].IsValid())
		{
			if (AActor* Actor = Cast<AActor>(SelectedObjects[Idx].Get()))
			{
				for (UActorComponent* AC : Actor->GetComponents())
				{
					if (AC)
					{
						if (UShallowWaterRiverComponent* ShallowWaterComponent = Cast<UShallowWaterRiverComponent>(AC))
						{
							ShallowWaterComponent->RenderState = EShallowWaterRenderState::LiveSim;
							ShallowWaterComponent->Rebuild();
							ShallowWaterComponent->UpdateRenderState();	
							ShallowWaterComponent->ReregisterComponent();
						}
					}
				}
			}
			else if (UShallowWaterRiverComponent* ShallowWaterComponent = Cast<UShallowWaterRiverComponent>(SelectedObjects[Idx].Get()))
			{
				ShallowWaterComponent->RenderState = EShallowWaterRenderState::LiveSim;
				ShallowWaterComponent->UpdateRenderState();
				ShallowWaterComponent->Rebuild();
				ShallowWaterComponent->ReregisterComponent();
			}
			
		}
	}

	return FReply::Handled();
}

FReply FShallowWaterRiverDetails::OnBakeSelectedSystem()
{
	if (!Builder)
		return FReply::Handled();

	const TArray< TWeakObjectPtr<UObject> >& SelectedObjects = Builder->GetSelectedObjects();

	for (int32 Idx = 0; Idx < SelectedObjects.Num(); ++Idx)
	{
		if (SelectedObjects[Idx].IsValid())
		{
			if (AActor* Actor = Cast<AActor>(SelectedObjects[Idx].Get()))
			{
				for (UActorComponent* AC : Actor->GetComponents())
				{
					if (AC)
					{
						if (UShallowWaterRiverComponent* ShallowWaterComponent = Cast<UShallowWaterRiverComponent>(AC))
						{
							ShallowWaterComponent->Bake();
							break;
						}
					}
				}
			}
			else if (UShallowWaterRiverComponent* ShallowWaterComponent = Cast<UShallowWaterRiverComponent>(SelectedObjects[Idx].Get()))
			{
				ShallowWaterComponent->Bake();
			}

		}
	}

	return FReply::Handled();
}

#undef LOCTEXT_NAMESPACE
#endif