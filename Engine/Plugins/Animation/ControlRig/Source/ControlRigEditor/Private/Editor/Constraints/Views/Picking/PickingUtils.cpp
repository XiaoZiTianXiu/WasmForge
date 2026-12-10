// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PickingUtils.h"

#include "ControlRigGizmoActor.h"
#include "LevelEditor.h"
#include "SSocketChooser.h"
#include "Components/SceneComponent.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Modules/ModuleManager.h"
#include "Styling/SlateIconFinder.h"
#include "Widgets/SWidget.h"

#define LOCTEXT_NAMESPACE "PickingUtils"

namespace UE::ControlRigEditor::PickingUtils
{
namespace Private
{
// Returns the scene components of InActor that expose at least one socket. Control rig shape actors are skipped.
static TArray<USceneComponent*> GatherComponentsWithSockets(AActor* InActor)
{
	const TInlineComponentArray<USceneComponent*> Components = InActor->IsA<AControlRigShapeActor>() ?
		TInlineComponentArray<USceneComponent*>() : TInlineComponentArray<USceneComponent*>(InActor);
	return Components.FilterByPredicate([](const USceneComponent* Component)
	{
		return Component->HasAnySockets();
	});
}

// Pushes InContent as a popup menu anchored at InLocation.
static void PushMenu(const TSharedRef<SWidget>& InContent, const FVector2D& InLocation)
{
	const FLevelEditorModule& LevelEditorModule = FModuleManager::GetModuleChecked<FLevelEditorModule>("LevelEditor");
	const TSharedPtr< ILevelEditor > LevelEditor = LevelEditorModule.GetFirstLevelEditor();
	FSlateApplication::Get().PushMenu(
		LevelEditor.ToSharedRef(),
		FWidgetPath(),
		InContent,
		InLocation,
		FPopupTransitionEffect( FPopupTransitionEffect::ContextMenu ) );
}

// Builds a socket chooser popup that refines the target to InComponent and the chosen socket, reporting it through InOnConstrainableChanged.
static TSharedRef<SWidget> MakeSocketChooserWidget(USceneComponent* InComponent, FOnConstrainableChanged InOnConstrainableChanged)
{
	return SNew(SSocketChooserPopup)
	.ProvideNoSocketOption(true)
	.SceneComponent(InComponent)
	.OnSocketChosen_Lambda([InOnConstrainableChanged, InComponent](FName InSocketName)
	{
		// the picked actor owns the component being refined
		FConstrainable NewTarget;
		NewTarget.Actor = InComponent->GetOwner();
		NewTarget.Object = InComponent;
		NewTarget.Socket = InSocketName;
		InOnConstrainableChanged.ExecuteIfBound(NewTarget);
	});
}
}

void OpenSocketChooser(const TArray<USceneComponent*>& InComponentsWithSockets, FOnConstrainableChanged InOnConstrainableChanged)
{
	const FVector2D SummonLocation = FSlateApplication::Get().GetCursorPos();

	// a single component goes straight to its socket chooser
	if (InComponentsWithSockets.Num() == 1)
	{
		Private::PushMenu(Private::MakeSocketChooserWidget(InComponentsWithSockets[0], InOnConstrainableChanged), SummonLocation);
		return;
	}

	// several components: pick the component first, then its socket
	constexpr bool CloseAfterSelection = true;
	FMenuBuilder MenuBuilder(CloseAfterSelection, nullptr);
	MenuBuilder.BeginSection("ChooseComp", LOCTEXT("ChooseComponentSection", "Choose Component"));
	{
		for (USceneComponent* Component : InComponentsWithSockets)
		{
			MenuBuilder.AddMenuEntry(
				FText::FromName(Component->GetFName()),
				FText(),
				FSlateIconFinder::FindIconForClass(Component->GetClass(), TEXT("SCS.Component")),
				FUIAction(FExecuteAction::CreateLambda([Component, InOnConstrainableChanged]()
				{
					Private::PushMenu(
						Private::MakeSocketChooserWidget(Component, InOnConstrainableChanged),
						FSlateApplication::Get().GetCursorPos());
				})),
				NAME_None,
				EUserInterfaceActionType::Button);
		}
	}
	MenuBuilder.EndSection();
	Private::PushMenu(MenuBuilder.MakeWidget(), SummonLocation);
}

bool OpenSocketChooserIfActorHasSockets(AActor* InActor, FOnConstrainableChanged InOnConstrainableChanged)
{
	const TArray<USceneComponent*> ComponentsWithSockets = InActor ? Private::GatherComponentsWithSockets(InActor) : TArray<USceneComponent*>();
	const bool bOpenChooser = !ComponentsWithSockets.IsEmpty();
	if (bOpenChooser)
	{
		OpenSocketChooser(ComponentsWithSockets, InOnConstrainableChanged);
	}
	return bOpenChooser;
}
}

#undef LOCTEXT_NAMESPACE
