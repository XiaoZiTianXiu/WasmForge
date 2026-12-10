// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LevelSequenceEditorSubsystem.h"
#include "MovieSceneCommonHelpers.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "LevelSequenceEditorScriptingAccess.h"
#include "LevelSequenceEditorToolkit.h"
#include "Misc/LevelSequencePlaybackContext.h"
#include "IMovieScenePlaybackClient.h"
#include "Editor.h"
#include "EditorUndoClient.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "ExtensionLibraries/MovieSceneSequenceExtensions.h"
#include "Compilation/MovieSceneCompiledDataManager.h"
#include "Evaluation/MovieSceneEvaluationTemplateInstance.h"
#include "ISequencerSection.h"
#include "MVVM/SectionModelStorageExtension.h"
#include "MVVM/ViewModels/SectionModel.h"
#include "MVVM/ViewModels/SequencerEditorViewModel.h"
#include "MVVM/ViewModels/ViewModelHierarchy.h"
#include "Scripting/SequencerModuleScriptingLayer.h"
#include "SequencerCurveEditorObject.h"
#include "Filters/CurveEditorBakeFilter.h"
#include "Filters/CurveEditorFilterBase.h"
#include "Misc/DefaultValueHelper.h"
#include "Misc/StringOutputDevice.h"
#include "Evaluation/MovieScenePlayback.h"
#include "ILevelSequenceModule.h"
#include "ISequencerModule.h"
#include "LevelSequence.h"
#include "ISceneOutliner.h"
#include "MovieScenePossessable.h"
#include "SequenceBindingTree.h"
#include "MovieScene.h"
#include "MovieSceneSignedObject.h"
#include "MovieSceneFolder.h"
#include "MovieSceneBindingReferences.h"
#include "MovieSceneSpawnable.h"
#include "SequencerUtilities.h"
#include "Selection.h"
#include "Toolkits/AssetEditorToolkit.h"

#include "PropertyEditorModule.h"
#include "Widgets/SWindow.h"
#include "Widgets/Input/SButton.h"
#include "Modules/ModuleManager.h"

#include "Camera/CameraComponent.h"
#include "CineCameraActor.h"
#include "ClassViewerFilter.h"
#include "ClassViewerModule.h"
#include "Components/ActorComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Containers/ArrayBuilder.h"
#include "Decorations/MovieSceneLanguagePreviewDecoration.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Misc/ITransaction.h"
#include "Misc/LevelSequenceEditorSettings.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/ObjectSaveContext.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "CoreGlobals.h"
#include "ScopedTransaction.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/SWidget.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Layout/SBox.h"
#include "MovieSceneToolHelpers.h"
#include "KeyParams.h"
#include "KeyPropertyParams.h"
#include "EntitySystem/BuiltInComponentTypes.h"
#include "EntitySystem/MovieScenePropertyRegistry.h"
#include "EntitySystem/MovieScenePropertyTraits.h"
#include "Sections/MovieScene3DTransformSection.h"
#include "Sections/MovieSceneBindingLifetimeSection.h"
#include "Sections/MovieSceneDoubleSection.h"
#include "Sections/MovieSceneFloatSection.h"
#include "Tracks/IMovieSceneTransformOrigin.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "Tracks/MovieScenePropertyTrack.h"
#include "Tracks/MovieSceneBindingLifetimeTrack.h"
#include "Bindings/MovieSceneSpawnableBindingCustomization.h"
#include "Bindings/MovieSceneSpawnableBinding.h"
#include "Bindings/MovieSceneSpawnableActorBinding.h"
#include "Bindings/MovieSceneSpawnableActorBindingCustomization.h"
#include "Bindings/MovieSceneCustomBinding.h"
#include "DetailWidgetRow.h"
#include "IDetailChildrenBuilder.h"
#include "Widgets/Input/SComboBox.h"
#include "DetailLayoutBuilder.h"
#include "IPropertyTypeCustomization.h"
#include "IPropertyUtilities.h"
#include "MovieSceneDynamicBindingCustomization.h"
#include "Conditions/MovieSceneConditionCustomization.h"
#include "Conditions/MovieSceneDirectorBlueprintConditionCustomization.h"
#include "MVVM/Selection/Selection.h"
#include "UnrealEdGlobals.h"
#include "Misc/FeedbackContext.h"
#include "Variants/MovieSceneTimeWarpVariant.h"
#include "Variants/MovieSceneTimeWarpGetter.h"
#include "UObject/UObjectIterator.h"
#include "ObjectTools.h"
#include "Bindings/MovieSceneSpawnableDirectorBlueprintBinding.h"
#include "Bindings/MovieSceneReplaceableDirectorBlueprintBinding.h"
#include "Bindings/MovieSceneReplaceableActorBinding.h"
#include "AssetToolsModule.h"
#include "BakingAnimationKeySettings.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "MovieSceneSequencePlayer.h"
#include "UObject/ObjectKey.h"
#include "UObject/Stack.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectHash.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "MovieSceneFolder.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(LevelSequenceEditorSubsystem)

using UE::LevelSequenceEditor::Private::GetScriptableMovieScene;
using UE::LevelSequenceEditor::Private::RaiseScriptingError;

DEFINE_LOG_CATEGORY(LogLevelSequenceEditor);

namespace UE::LevelSequenceEditor::Private
{
	class FPreviewLanguageUndoClient : public FEditorUndoClient
	{
	public:
		explicit FPreviewLanguageUndoClient(TFunction<void()> InOnUndoRedo)
			: OnUndoRedo(MoveTemp(InOnUndoRedo))
		{
			GEditor->RegisterForUndo(this);
		}

		virtual void PostUndo(bool bSuccess) override
		{
			OnUndoRedo();
		}

		virtual void PostRedo(bool bSuccess) override
		{
			OnUndoRedo();
		}

	private:
		TFunction<void()> OnUndoRedo;
	};
}

#define LOCTEXT_NAMESPACE "LevelSequenceEditor"

namespace UE::Sequencer
{
	struct FProxyObjectBindingIDPicker : FMovieSceneObjectBindingIDPicker
	{
		using FMovieSceneObjectBindingIDPicker::GetPickerMenu;
		using FMovieSceneObjectBindingIDPicker::GetCurrentItemWidget;

		FProxyObjectBindingIDPicker(TSharedPtr<ISequencer> InSequencer, const FGuid& InObjectBindingID, TFunction<void(FMovieSceneObjectBindingID)> InPreOnPicked = nullptr)
			: FMovieSceneObjectBindingIDPicker(InSequencer->GetFocusedTemplateID(), InSequencer)
			, ObjectBindingID(InObjectBindingID)
			, PreOnPicked(InPreOnPicked)
		{
			Initialize();
			
			InitializeExistingBindingIDs();
		}

		void GatherExistingBindingIDs(UMovieSceneSequence* InSequence, FMovieSceneSequenceID InSequenceID)
		{
			if (UMovieScene* MovieScene = InSequence->GetMovieScene())
			{
				for (int32 Index = 0; Index < MovieScene->GetPossessableCount(); ++Index)
				{
					FMovieScenePossessable& Possessable = MovieScene->GetPossessable(Index);

					if (Possessable.GetSpawnableObjectBindingID().GetGuid() == ObjectBindingID)
					{
						UE::MovieScene::FFixedObjectBindingID BindingID(Possessable.GetGuid(), InSequenceID);
						ExistingBindingIDs.Add(BindingID);
					}
				}
			}
		}

		void InitializeExistingBindingIDs()
		{
			TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
			if (!Sequencer)
			{
				return;
			}

			const FMovieSceneRootEvaluationTemplateInstance& RootInstance = Sequencer->GetEvaluationTemplate();
			const FMovieSceneSequenceHierarchy* Hierarchy = RootInstance.GetCompiledDataManager()->FindHierarchy(RootInstance.GetCompiledDataID());
			if (!Hierarchy)
			{
				return;
			}

			GatherExistingBindingIDs(Sequencer->GetRootMovieSceneSequence(), MovieSceneSequenceID::Root);

			for (const TTuple<FMovieSceneSequenceID, FMovieSceneSubSequenceData>& Pair : Hierarchy->AllSubSequenceData())
			{
				if (UMovieSceneSequence* Sequence = Pair.Value.GetSequence())
				{
					GatherExistingBindingIDs(Sequence, Pair.Key);
				}
			}
		}

		virtual UMovieSceneSequence* GetSequence() const override
		{
			return WeakSequencer.Pin() ? WeakSequencer.Pin()->GetFocusedMovieSceneSequence() : nullptr;
		}
		virtual void SetCurrentValue(const FMovieSceneObjectBindingID& InBindingId) override
		{
			FScopedTransaction Transaction(LOCTEXT("ChangeBindingProxyTransaction", "Change Proxy Binding"));

			if (UMovieSceneSequence* Sequence = GetSequence())
			{
				if (PreOnPicked)
				{
					PreOnPicked(InBindingId);
				}

				FMovieScenePossessable* Possessable = Sequence->GetMovieScene()->FindPossessable(ObjectBindingID);
				if (Possessable)
				{
					Possessable->SetSpawnableObjectBindingID(InBindingId);
				}
			}
		}

		virtual FMovieSceneObjectBindingID GetCurrentValue() const override
		{
			if (UMovieSceneSequence* Sequence = GetSequence())
			{
				FMovieScenePossessable* Possessable = Sequence->GetMovieScene()->FindPossessable(ObjectBindingID);
				if (Possessable)
				{
					return Possessable->GetSpawnableObjectBindingID();
				}
			}
			return FMovieSceneObjectBindingID();
		}

		bool IsNodeAllowed(const TSharedPtr<FSequenceBindingNode>& Node) const override
		{
			// Disallow picking a binding from this current sequence
			const UE::MovieScene::FFixedObjectBindingID &BindingID = Node->BindingID;
			if (BindingID.SequenceID == LocalSequenceID)
			{
				return false;
			}

			// Disallow picking a binding that already is a proxy binding to this node
			if (ExistingBindingIDs.Contains(Node->BindingID))
			{
				return false;
			}

			return FMovieSceneObjectBindingIDPicker::IsNodeAllowed(Node);
		}

	private:
		FGuid ObjectBindingID;
		TFunction<void(FMovieSceneObjectBindingID)> PreOnPicked;
		TArray<UE::MovieScene::FFixedObjectBindingID> ExistingBindingIDs;
	};
}

namespace UE::LevelSequenceEditor::Private
{
	FTransform GetTransformOrigin(TSharedRef<ISequencer> Sequencer)
	{
		FTransform TransformOrigin;

		const IMovieScenePlaybackClient* Client = Sequencer->GetPlaybackClient();
		const UObject* InstanceData = Client ? Client->GetInstanceData() : nullptr;
		const IMovieSceneTransformOrigin* RawInterface = Cast<const IMovieSceneTransformOrigin>(InstanceData);

		const bool bHasInterface = RawInterface || (InstanceData && InstanceData->GetClass()->ImplementsInterface(UMovieSceneTransformOrigin::StaticClass()));
		if (bHasInterface)
		{
			// Retrieve the current origin
			TransformOrigin = RawInterface ? RawInterface->GetTransformOrigin() : IMovieSceneTransformOrigin::Execute_BP_GetTransformOrigin(InstanceData);
		}

		return TransformOrigin;
	}
}

class FMovieSceneBindingPropertyInfoListCustomization : public IDetailCustomization
{
public:

	FMovieSceneBindingPropertyInfoListCustomization(TWeakPtr<ISequencer> InSequencer, UMovieScene* InMovieScene, FGuid InBindingGuid, ULevelSequenceEditorSubsystem* InLevelSequenceEditorSubsystem);

	static TSharedRef<IDetailCustomization> MakeInstance(TWeakPtr<ISequencer> InSequencer, UMovieScene* InMovieScene, FGuid InBindingGuid, ULevelSequenceEditorSubsystem* InLevelSequenceEditorSubsystem);
	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;


private:

	TSharedRef<SWidget> OnGetConvertMenuContent(IDetailLayoutBuilder& DetailBuilder);

	TSharedRef<SWidget> GenerateBindingTypePicker(IDetailLayoutBuilder& DetailBuilder);
	const FSlateBrush* GetBindingTypeIcon() const;
	FText GetBindingTypeValueAsString() const;

	TWeakPtr<ISequencer> SequencerPtr;
	TObjectPtr<UMovieScene> MovieScene = nullptr;
	TObjectPtr<ULevelSequenceEditorSubsystem> LevelSequenceEditorSubsystem;
	FGuid BindingGuid;
	TObjectPtr<UMovieSceneBindingPropertyInfoList> BindingList;

	TArray<TSharedPtr<FText>> BindingTypeNames;
};

FMovieSceneBindingPropertyInfoListCustomization::FMovieSceneBindingPropertyInfoListCustomization(TWeakPtr<ISequencer> InSequencer, UMovieScene* InMovieScene, FGuid InBindingGuid, ULevelSequenceEditorSubsystem* InLevelSequenceEditorSubsystem)
	: SequencerPtr(InSequencer)
	, MovieScene(InMovieScene)
	, LevelSequenceEditorSubsystem(InLevelSequenceEditorSubsystem)
	, BindingGuid(InBindingGuid)
{

}

TSharedRef<IDetailCustomization> FMovieSceneBindingPropertyInfoListCustomization::MakeInstance(TWeakPtr<ISequencer> InSequencer, UMovieScene* InMovieScene, FGuid InBindingGuid, ULevelSequenceEditorSubsystem* InLevelSequenceEditorSubsystem)
{
	return MakeShareable(new FMovieSceneBindingPropertyInfoListCustomization(InSequencer, InMovieScene, InBindingGuid, InLevelSequenceEditorSubsystem));
}

void FMovieSceneBindingPropertyInfoListCustomization::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
	const FText ObjectDisplayName = MovieScene ? MovieScene->GetObjectDisplayName(BindingGuid) : FText();
	const FText CategoryDisplayName = ObjectDisplayName.IsEmpty()
		? LOCTEXT("BindingProperties", "Binding Properties")
		: FText::Format(LOCTEXT("BindingPropertiesSectionName", "Binding Properties: {0}"), ObjectDisplayName);
	IDetailCategoryBuilder& SectionCategory = DetailBuilder.EditCategory(TEXT("Binding Properties"), CategoryDisplayName, ECategoryPriority::Important);

	TArray<TWeakObjectPtr<UObject>> Objects;
	DetailBuilder.GetObjectsBeingCustomized(Objects);
	TSharedPtr<ISequencer> Sequencer = SequencerPtr.Pin();

	if (Objects.Num() > 0)
	{
		BindingList = Cast<UMovieSceneBindingPropertyInfoList>(Objects[0].Get());
		if (BindingList)
		{
			if (Sequencer.IsValid())
			{
				UMovieSceneSequence* Sequence = MovieScene->GetTypedOuter<UMovieSceneSequence>();
				if (BindingList->Bindings.Num() > 0)
				{
					// Grab the first one- we guarantee the binding types are the same.
					bool bShowConvert = true;
					if (FMovieScenePossessable* Possessable = MovieScene->FindPossessable(BindingGuid))
					{
						if (Possessable && Possessable->GetParent().IsValid())
						{
							bShowConvert = false;
						}
					}
					bool bHasBoundObject = false;
					TArray<UObject*> BoundObjects = MovieSceneHelpers::GetBoundObjects(Sequencer->GetFocusedTemplateID(), BindingGuid, Sequencer->GetSharedPlaybackState(), 0);
					for (UObject* BoundObject : BoundObjects)
					{
						if (BoundObject)
						{
							bHasBoundObject = true;
							break;
						}
					}

					FDetailWidgetRow& BindingTypeRow = SectionCategory.AddCustomRow(FText::GetEmpty());
					BindingTypeRow.NameContent()
						[
							SNew(STextBlock)
							.Text(LOCTEXT("BindingPropertyType", "Binding Type"))
						.ToolTipText(LOCTEXT("BindingPropertyType_Tooltip", "The type of binding for this object binding track entry"))
						.Font(IDetailLayoutBuilder::GetDetailFont())
						];
					BindingTypeRow.ValueContent()
						[
							SNew(SComboButton)
							.OnGetMenuContent(FOnGetContent::CreateLambda([this, &DetailBuilder]() { return GenerateBindingTypePicker(DetailBuilder);}))
							.ContentPadding(0.0f)
							.ButtonContent()
							[
								SNew(SHorizontalBox)
								+ SHorizontalBox::Slot()
								.AutoWidth()
								.VAlign(VAlign_Center)
								.Padding(0.0f, 0.0f, 4.0f, 0.0f)
								[
									SNew(SImage)
									.Image(this, &FMovieSceneBindingPropertyInfoListCustomization::GetBindingTypeIcon)
								]
							+ SHorizontalBox::Slot()
								.VAlign(VAlign_Center)
								[
									SNew(STextBlock)
									.Text(this, &FMovieSceneBindingPropertyInfoListCustomization::GetBindingTypeValueAsString)
								]
							]
							.IsEnabled(!bHasBoundObject)
						];

					// Only show certain menus if we have a currently bound object
					if (bShowConvert && bHasBoundObject)
					{
						FDetailWidgetRow& ConvertToRow = SectionCategory.AddCustomRow(LOCTEXT("ConvertBindingTo", "Convert Binding(s) To..."));
						ConvertToRow.WholeRowContent()
							[
								SNew(SComboButton)
								.OnGetMenuContent(FOnGetContent::CreateLambda([this, &DetailBuilder]() { return OnGetConvertMenuContent(DetailBuilder); }))
							.ComboButtonStyle(FAppStyle::Get(), "SimpleComboButton")
							.ButtonContent()
							[
								SNew(STextBlock).Text(LOCTEXT("ConvertBindingTo", "Convert Binding(s) To..."))
							]
							];
					}
				}
			}
		}
	}
}

TSharedRef<SWidget> FMovieSceneBindingPropertyInfoListCustomization::GenerateBindingTypePicker(IDetailLayoutBuilder& DetailBuilder)
{
	FMenuBuilder MenuBuilder(true, nullptr, nullptr, true);
	if (SequencerPtr.IsValid())
	{
		TSharedRef<ISequencer> Sequencer = SequencerPtr.Pin().ToSharedRef();

		TArray<FSequencerChangeBindingInfo> Bindings;
		for (int32 BindingIndex = 0; BindingIndex < BindingList->Bindings.Num(); ++BindingIndex)
		{
			Bindings.Add({ BindingGuid, BindingIndex });
		}
		LevelSequenceEditorSubsystem->AddChangeBindingTypeMenu(MenuBuilder, Sequencer, Bindings, false, [this, &DetailBuilder]()
			{
				if (TSharedPtr<IDetailsView> DetailsView  = DetailBuilder.GetDetailsViewSharedPtr())
				{
					if (TSharedPtr<ISequencer> Sequencer = SequencerPtr.Pin())
					{
						LevelSequenceEditorSubsystem->RefreshBindingDetails(Sequencer.ToSharedRef(), DetailsView.Get(), BindingGuid);
						LevelSequenceEditorSubsystem->OnFinishedChangingLocators(FPropertyChangedEvent(nullptr), Sequencer.ToSharedRef(), DetailsView.ToSharedRef(), BindingGuid);
					}
				}
			});
	}
	return MenuBuilder.MakeWidget();
}

FText FMovieSceneBindingPropertyInfoListCustomization::GetBindingTypeValueAsString() const
{
	TSharedPtr<ISequencer> Sequencer = SequencerPtr.Pin();
	if (BindingList)
	{
		if (Sequencer.IsValid())
		{
			UMovieSceneSequence* Sequence = MovieScene->GetTypedOuter<UMovieSceneSequence>();
			if (BindingList->Bindings.Num() > 0)
			{
				// All bindings will be the same type
				if (!BindingList->Bindings[0].CustomBinding)
				{
					// Possessable
					return LOCTEXT("BindingType_Possessable", "Possessable");
				}
				else
				{
					 return BindingList->Bindings[0].CustomBinding->GetBindingTypePrettyName();
				}
			}
		}
	}
	return FText();
}

const FSlateBrush* FMovieSceneBindingPropertyInfoListCustomization::GetBindingTypeIcon() const
{
	TSharedPtr<ISequencer> Sequencer = SequencerPtr.Pin();
	if (BindingList)
	{
		if (Sequencer.IsValid())
		{
			UMovieSceneSequence* Sequence = MovieScene->GetTypedOuter<UMovieSceneSequence>();
			if (BindingList->Bindings.Num() > 0)
			{
				// All bindings will be the same type
				if (!BindingList->Bindings[0].CustomBinding)
				{
					// Possessable
					return nullptr;
				}
				else
				{
					return BindingList->Bindings[0].CustomBinding->GetBindingTrackCustomIconOverlay().GetIcon();
				}
			}
		}
	}

	return nullptr;
}

TSharedRef<SWidget> FMovieSceneBindingPropertyInfoListCustomization::OnGetConvertMenuContent(IDetailLayoutBuilder& DetailBuilder)
{
	FMenuBuilder MenuBuilder(true, nullptr, nullptr, true);


	if (SequencerPtr.IsValid() && BindingList)
	{
		TSharedRef<ISequencer> Sequencer = SequencerPtr.Pin().ToSharedRef();
		TArray<FSequencerChangeBindingInfo> Bindings;
		for (int32 BindingIndex = 0; BindingIndex < BindingList->Bindings.Num(); ++BindingIndex)
		{
			Bindings.Add({ BindingGuid, BindingIndex });
		}

		LevelSequenceEditorSubsystem->AddChangeBindingTypeMenu(MenuBuilder, Sequencer, Bindings, true, [this, &DetailBuilder]()
			{
				if (TSharedPtr<IDetailsView> DetailsView = DetailBuilder.GetDetailsViewSharedPtr())
				{
					if (TSharedPtr<ISequencer> Sequencer = SequencerPtr.Pin())
					{
						LevelSequenceEditorSubsystem->RefreshBindingDetails(Sequencer.ToSharedRef(), DetailsView.Get(), BindingGuid);
					}
				}
			});
	}
	return MenuBuilder.MakeWidget();
}


class FMovieSceneBindingPropertyInfoDetailCustomization : public IPropertyTypeCustomization
{
public:
	FMovieSceneBindingPropertyInfoDetailCustomization(TWeakPtr<ISequencer> InSequencer, UMovieScene* InMovieScene, FGuid InBindingGuid, ULevelSequenceEditorSubsystem* InLevelSequenceEditorSubsystem);

	// Begin IDetailCustomization interface
	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> PropertyHandle, FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& CustomizationUtils) override;
	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> PropertyHandle, IDetailChildrenBuilder& ChildBuilder, IPropertyTypeCustomizationUtils& CustomizationUtils) override;
	//~ End IDetailCustomization interface

private:

	TSharedRef<SWidget> OnGetChangeClassMenuContent(IDetailChildrenBuilder& StructBuilder, IPropertyTypeCustomizationUtils& CustomizationUtils);

	TWeakPtr<ISequencer> SequencerPtr;
	TObjectPtr<UMovieScene> MovieScene = nullptr;
	TObjectPtr<ULevelSequenceEditorSubsystem> LevelSequenceEditorSubsystem;
	FGuid BindingGuid;
	int32 BindingIndex = 0;

	TSharedPtr<IPropertyHandle> StructPropertyHandle;
	TSharedPtr<UE::Sequencer::FProxyObjectBindingIDPicker> ProxyPicker;
};

FMovieSceneBindingPropertyInfoDetailCustomization::FMovieSceneBindingPropertyInfoDetailCustomization(TWeakPtr<ISequencer> InSequencer, UMovieScene* InMovieScene, FGuid InBindingGuid, ULevelSequenceEditorSubsystem* InLevelSequenceEditorSubsystem)
	: SequencerPtr(InSequencer)
	, MovieScene(InMovieScene)
	, LevelSequenceEditorSubsystem(InLevelSequenceEditorSubsystem)
	, BindingGuid(InBindingGuid)
{

}

void FMovieSceneBindingPropertyInfoDetailCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> InStructPropertyHandle, FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	HeaderRow.ShouldAutoExpand(true);

	HeaderRow.NameContent()
		[
			InStructPropertyHandle->CreatePropertyNameWidget()
		]
		.ValueContent()
		[
			InStructPropertyHandle->CreatePropertyValueWidget()
		];

	StructPropertyHandle = InStructPropertyHandle;
}

void FMovieSceneBindingPropertyInfoDetailCustomization::CustomizeChildren(TSharedRef<IPropertyHandle> InStructPropertyHandle, IDetailChildrenBuilder& StructBuilder, IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	TSharedPtr<ISequencer> Sequencer = SequencerPtr.Pin();
	if (Sequencer.IsValid() && InStructPropertyHandle->IsValidHandle())
	{
		UMovieSceneSequence* Sequence = MovieScene->GetTypedOuter<UMovieSceneSequence>();
		TArray<void*> StructPtrs;
		StructPropertyHandle->AccessRawData(StructPtrs);
		FMovieSceneBindingPropertyInfo* BindingPropertyInfo = (StructPtrs.Num() == 1) ? reinterpret_cast<FMovieSceneBindingPropertyInfo*>(StructPtrs[0]) : nullptr;
		if (BindingPropertyInfo)
		{
			BindingIndex = InStructPropertyHandle->GetArrayIndex();

			// Show Change class and save default state menus for spawnables
			if (MovieSceneHelpers::SupportsObjectTemplate(Sequence, BindingGuid, Sequencer->GetSharedPlaybackState(), BindingIndex))
			{
				FDetailWidgetRow& ChangeClassRow = StructBuilder.AddCustomRow(LOCTEXT("ChangeClass", "Change Class..."));
				ChangeClassRow.WholeRowContent()
					[
						SNew(SComboButton)
						.OnGetMenuContent(FOnGetContent::CreateLambda([this, &StructBuilder, &CustomizationUtils]() { return OnGetChangeClassMenuContent(StructBuilder, CustomizationUtils); }))
					.ComboButtonStyle(FAppStyle::Get(), "SimpleComboButton")
					.ButtonContent()
					[
						SNew(STextBlock).Text(LOCTEXT("ChangeClass", "Change Class..."))
					]
					];

				// Save Default State
				FDetailWidgetRow& SaveDefaultStateRow = StructBuilder.AddCustomRow(LOCTEXT("SaveDefaultState", "Save Default State"));
				SaveDefaultStateRow.WholeRowContent()
					[
						SNew(SButton)
						.Text(LOCTEXT("SaveDefaultState", "Save Default State"))
					.ToolTipText(LOCTEXT("SaveDefaultState_Tooltip", "Save the current state of this spawnable as default properties"))
					.OnClicked_Lambda([this]()
						{
							TSharedPtr<ISequencer> Sequencer = SequencerPtr.Pin();
							if (Sequencer.IsValid())
							{
								Sequencer->GetSpawnRegister().SaveDefaultSpawnableState(BindingGuid, BindingIndex, Sequencer->GetFocusedTemplateID(), Sequencer->GetSharedPlaybackState());
							}
							return FReply::Handled();
						})
					];
			}

			if (!BindingPropertyInfo->CustomBinding)
			{
				FMovieScenePossessable* Possessable = Sequence->GetMovieScene()->FindPossessable(BindingGuid);
				if (Possessable && Possessable->GetSpawnableObjectBindingID().IsValid())
				{
					ProxyPicker = MakeShared<UE::Sequencer::FProxyObjectBindingIDPicker>(Sequencer, this->BindingGuid);

					StructBuilder.AddCustomRow(FText())
					.NameContent()
					[
						SNew(STextBlock)
						.Text(LOCTEXT("ProxyLabel", "Proxy Binding"))
						.Font(IDetailLayoutBuilder::GetDetailFont())
					]
					.ValueContent()
					[
						SNew(SComboButton)
						.OnGetMenuContent(ProxyPicker.ToSharedRef(), &UE::Sequencer::FProxyObjectBindingIDPicker::GetPickerMenu)
						.ContentPadding(FMargin(4.0, 2.0))
						.ButtonContent()
						[
							ProxyPicker->GetCurrentItemWidget(
								SNew(STextBlock)
								.Font(CustomizationUtils.GetRegularFont())
							)
						]
					];
				}
				else
				{
					// Show locator property
					TSharedPtr<IPropertyHandle> LocatorProperty = StructPropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FMovieSceneBindingPropertyInfo, Locator));
					if (LocatorProperty.IsValid())
					{
						StructBuilder.AddProperty(LocatorProperty.ToSharedRef());
					}
				}
			}
			else
			{
				// Show instanced binding type property
				TSharedPtr<IPropertyHandle> CustomBindingProperty = StructPropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FMovieSceneBindingPropertyInfo, CustomBinding));
				if (CustomBindingProperty.IsValid())
				{
					StructBuilder.AddProperty(CustomBindingProperty.ToSharedRef()).CustomWidget(true)
						.NameContent()
						[
							SNew(STextBlock)
							.Text(LOCTEXT("BindingProperties", "Binding Properties"))
							.Font(IDetailLayoutBuilder::GetDetailFont())
						];
				}
			}
		}
	}
}


TSharedRef<SWidget> FMovieSceneBindingPropertyInfoDetailCustomization::OnGetChangeClassMenuContent(IDetailChildrenBuilder& StructBuilder, IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	FMenuBuilder MenuBuilder(true, nullptr, nullptr, true);

	TSharedPtr<ISequencer> Sequencer = SequencerPtr.Pin();
	if (Sequencer.IsValid() && StructPropertyHandle->IsValidHandle())
	{
		TArray<FSequencerChangeBindingInfo> Bindings;
		Bindings.Add(FSequencerChangeBindingInfo(BindingGuid, BindingIndex));

		FSequencerUtilities::AddChangeClassMenu(MenuBuilder, Sequencer.ToSharedRef(), Bindings, [this, &StructBuilder, &CustomizationUtils]()
			{
				if (TSharedPtr<IDetailsView> DetailsView = StructBuilder.GetParentCategory().GetParentLayout().GetDetailsViewSharedPtr())
				{
					if (TSharedPtr<ISequencer> Sequencer = SequencerPtr.Pin())
					{
						LevelSequenceEditorSubsystem->RefreshBindingDetails(Sequencer.ToSharedRef(), DetailsView.Get(), BindingGuid);
					}
				}
			});
	}
	return MenuBuilder.MakeWidget();
}

UObject* ULevelSequenceEditorSubsystem::ResolveToolDispatchTarget() const
{
	return GEditor ? GEditor->GetEditorSubsystem<ULevelSequenceEditorSubsystem>() : nullptr;
}

TArray<FName> ULevelSequenceEditorSubsystem::GetToolsToHide_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const
{
	if (Provider && Provider->IsRestricted())
	{
		// The actor template class is chosen without consulting the host's class filter.
		return {
			GET_FUNCTION_NAME_CHECKED(ULevelSequenceEditorSubsystem, ChangeActorTemplateClass),
			GET_FUNCTION_NAME_CHECKED(ULevelSequenceEditorSubsystem, AddSpawnableFromClass),
			GET_FUNCTION_NAME_CHECKED(ULevelSequenceEditorSubsystem, AddSpawnableFromInstance)
		};
	}
	return {};
}

void ULevelSequenceEditorSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	UE_LOGF(LogLevelSequenceEditor, Log, "LevelSequenceEditor subsystem initialized.");

	ISequencerModule& SequencerModule = FModuleManager::Get().LoadModuleChecked<ISequencerModule>("Sequencer");
	OnSequencerCreatedHandle = SequencerModule.RegisterOnSequencerCreated(FOnSequencerCreated::FDelegate::CreateUObject(this, &ULevelSequenceEditorSubsystem::OnSequencerCreated));

	/* Menu extenders */
	RebindComponentMenuExtender = MakeShareable(new FExtender);
	RebindComponentMenuExtender->AddMenuExtension("Possessable", EExtensionHook::First, nullptr, FMenuExtensionDelegate::CreateLambda([this](FMenuBuilder& MenuBuilder) {
		// Only add menu entries where the focused sequence is a ULevelSequence
		if (!GetActiveSequencer())
		{
			return;
		}

		TArray<FName> ComponentNames;
		GetRebindComponentNames(ComponentNames);
		if (ComponentNames.Num() > 0)
		{
			FFormatNamedArguments Args;
			MenuBuilder.AddSubMenu(
				FText::Format(LOCTEXT("RebindComponent", "Rebind Component"), Args),
				FText::Format(LOCTEXT("RebindComponentTooltip", "Rebind component by moving the tracks from one component to another component."), Args),
				FNewMenuDelegate::CreateLambda([this](FMenuBuilder& SubMenuBuilder) { RebindComponentMenu(SubMenuBuilder); }));
		}
		}));

	SequencerModule.GetObjectBindingContextMenuExtensibilityManager()->AddExtender(RebindComponentMenuExtender);

	SidebarMenuExtender = MakeShared<FExtender>();

	SidebarMenuExtender->AddMenuExtension(TEXT("TrackRowMetadata"), EExtensionHook::First, nullptr,
		FMenuExtensionDelegate::CreateLambda([this](FMenuBuilder& MenuBuilder)
			{
				AddTrackRowMetadataMenu(MenuBuilder);
			}));

	SequencerModule.GetSidebarExtensibilityManager()->AddExtender(SidebarMenuExtender);

	OnObjectPreSaveHandle = FCoreUObjectDelegates::OnObjectPreSave.AddUObject(this, &ULevelSequenceEditorSubsystem::RemovePreviewLanguageBeforeSave);
	OnPackageSavedHandle = UPackage::PackageSavedWithContextEvent.AddUObject(this, &ULevelSequenceEditorSubsystem::RestorePreviewLanguagesAfterSave);
}

void ULevelSequenceEditorSubsystem::Deinitialize()
{
	UE_LOGF(LogLevelSequenceEditor, Log, "LevelSequenceEditor subsystem deinitialized.");

	ISequencerModule* SequencerModulePtr = FModuleManager::Get().GetModulePtr<ISequencerModule>("Sequencer");
	if (SequencerModulePtr)
	{
		SequencerModulePtr->UnregisterOnSequencerCreated(OnSequencerCreatedHandle);
	}
	FCoreUObjectDelegates::OnObjectPreSave.Remove(OnObjectPreSaveHandle);
	UPackage::PackageSavedWithContextEvent.Remove(OnPackageSavedHandle);
	FTSTicker::GetCoreTicker().RemoveTicker(PreviewLanguageRestoreTicker);
	PreviewLanguageRestoreTicker.Reset();
	PreviewLanguageUndoClient.Reset();

	BindingPropertyInfoLists.Empty();
	TrackRowMetadataHelperList.Empty();
	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().OnMenuBeingDestroyed().RemoveAll(this);
	}

}

void ULevelSequenceEditorSubsystem::OnSequencerCreated(TSharedRef<ISequencer> InSequencer)
{
	UE_LOGF(LogLevelSequenceEditor, VeryVerbose, "ULevelSequenceEditorSubsystem::OnSequencerCreated");

	Sequencers.Add(TWeakPtr<ISequencer>(InSequencer));
	InSequencer->OnCloseEvent().AddUObject(this, &ULevelSequenceEditorSubsystem::OnSequencerClosed);

	CreatePlaybackDelegates(InSequencer);
}

void ULevelSequenceEditorSubsystem::OnSequencerClosed(TSharedRef<ISequencer> InSequencer)
{
	BindingPropertyInfoLists.RemoveAll([InSequencer](const TObjectPtr<UMovieSceneBindingPropertyInfoList>& InList)
		{
			return InList->Sequencer == InSequencer;
		});

	if (FSequencerPlaybackDelegateHandles* Handles = SequencerPlaybackDelegateHandles.Find(InSequencer))
	{
		InSequencer->OnGlobalTimeChanged().Remove(Handles->GlobalTimeChanged);
		InSequencer->OnPlayEvent().Remove(Handles->PlayEvent);
		InSequencer->OnStopEvent().Remove(Handles->StopEvent);
		InSequencer->OnRecordEvent().Remove(Handles->RecordEvent);
		InSequencer->OnBeginScrubbingEvent().Remove(Handles->BeginScrubbing);
		InSequencer->OnEndScrubbingEvent().Remove(Handles->EndScrubbing);
		SequencerPlaybackDelegateHandles.Remove(InSequencer);
	}

	TrackRowMetadataHelperList.Empty();
}

void ULevelSequenceEditorSubsystem::CreatePlaybackDelegates(TSharedRef<ISequencer> InSequencer)
{
	FSequencerPlaybackDelegateHandles Handles;
	Handles.GlobalTimeChanged = InSequencer->OnGlobalTimeChanged().AddUObject(this, &ULevelSequenceEditorSubsystem::HandleGlobalTimeChanged);
	Handles.PlayEvent         = InSequencer->OnPlayEvent().AddUObject(this, &ULevelSequenceEditorSubsystem::HandlePlayEvent);
	Handles.StopEvent         = InSequencer->OnStopEvent().AddUObject(this, &ULevelSequenceEditorSubsystem::HandleStopEvent);
	Handles.RecordEvent       = InSequencer->OnRecordEvent().AddUObject(this, &ULevelSequenceEditorSubsystem::HandleRecordEvent);
	Handles.BeginScrubbing    = InSequencer->OnBeginScrubbingEvent().AddUObject(this, &ULevelSequenceEditorSubsystem::HandleBeginScrubbingEvent);
	Handles.EndScrubbing      = InSequencer->OnEndScrubbingEvent().AddUObject(this, &ULevelSequenceEditorSubsystem::HandleEndScrubbingEvent);
	SequencerPlaybackDelegateHandles.Add(InSequencer, Handles);
}

void ULevelSequenceEditorSubsystem::HandleGlobalTimeChanged() 
{
	OnGlobalTimeChanged.Broadcast(); 
}

void ULevelSequenceEditorSubsystem::HandlePlayEvent() 
{
	OnPlayEvent.Broadcast(); 
}

void ULevelSequenceEditorSubsystem::HandleStopEvent()  
{
	OnStopEvent.Broadcast(); 
}
void ULevelSequenceEditorSubsystem::HandleRecordEvent()  
{ 
	OnRecordEvent.Broadcast(); 
}
void ULevelSequenceEditorSubsystem::HandleBeginScrubbingEvent() 
{
	OnBeginScrubbingEvent.Broadcast(); 
}

void ULevelSequenceEditorSubsystem::HandleEndScrubbingEvent()   
{ 
	OnEndScrubbingEvent.Broadcast(); 
}

void ULevelSequenceEditorSubsystem::AddBindingDetailCustomizations(TSharedRef<IDetailsView> DetailsView, TSharedPtr<ISequencer> ActiveSequencer, FGuid BindingGuid)
{
	// TODO: Do we want to create a generalized way for folks to add instanced property layouts for other custom binding types so they can have access to sequencer context?
	if (ActiveSequencer.IsValid())
	{
		UMovieSceneSequence* Sequence = ActiveSequencer->GetFocusedMovieSceneSequence();
		UMovieScene* MovieScene = Sequence ? Sequence->GetMovieScene() : nullptr;
		if (MovieScene)
		{
			FPropertyEditorModule& PropertyEditor = FModuleManager::Get().LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));

			DetailsView->RegisterInstancedCustomPropertyLayout(UMovieSceneBindingPropertyInfoList::StaticClass(), FOnGetDetailCustomizationInstance::CreateStatic(&FMovieSceneBindingPropertyInfoListCustomization::MakeInstance, ActiveSequencer.ToWeakPtr(), MovieScene, BindingGuid, this));
			
			DetailsView->RegisterInstancedCustomPropertyTypeLayout(FMovieSceneBindingPropertyInfo::StaticStruct()->GetFName(), FOnGetPropertyTypeCustomizationInstance::CreateLambda([](TWeakPtr<ISequencer> InSequencer, UMovieScene* InMovieScene, FGuid InBindingGuid, ULevelSequenceEditorSubsystem* LevelSequenceEditorSubsystem)
				{
					return MakeShared<FMovieSceneBindingPropertyInfoDetailCustomization>(InSequencer, InMovieScene, InBindingGuid, LevelSequenceEditorSubsystem);
				}, ActiveSequencer.ToWeakPtr(), MovieScene, BindingGuid, this));

			DetailsView->RegisterInstancedCustomPropertyTypeLayout(FMovieSceneDynamicBinding::StaticStruct()->GetFName(), FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FMovieSceneDynamicBindingCustomization::MakeInstance, MovieScene, BindingGuid, 0));
			
			DetailsView->RegisterInstancedCustomPropertyLayout(UMovieSceneSpawnableActorBinding::StaticClass(), FOnGetDetailCustomizationInstance::CreateStatic(&FMovieSceneSpawnableActorBindingBaseCustomization::MakeInstance, ActiveSequencer.ToWeakPtr(), MovieScene, BindingGuid));
		}
	}
}

void ULevelSequenceEditorSubsystem::AddTrackRowMetadataCustomizations(TSharedRef<IDetailsView> DetailsView, TSharedPtr<ISequencer> ActiveSequencer, UMovieSceneSequence* Sequence)
{
	if (ActiveSequencer.IsValid())
	{
		UMovieScene* MovieScene = Sequence ? Sequence->GetMovieScene() : nullptr;
		if (MovieScene)
		{
			// Although we normally customize this type, we need to do it instanced here to pass in the sequence information, as it won't be part of an outer sequence UObject
			DetailsView->RegisterInstancedCustomPropertyTypeLayout("MovieSceneConditionContainer", FOnGetPropertyTypeCustomizationInstance::CreateLambda([Sequence, WeakSequencer=ActiveSequencer.ToWeakPtr()]() {
				return FMovieSceneConditionCustomization::MakeInstance(Sequence, WeakSequencer); }));

			DetailsView->RegisterInstancedCustomPropertyTypeLayout("MovieSceneDirectorBlueprintConditionData", FOnGetPropertyTypeCustomizationInstance::CreateLambda([=]() {
				return FMovieSceneDirectorBlueprintConditionCustomization::MakeInstance(MovieScene); }));
		}
	}
}

void ULevelSequenceEditorSubsystem::OnTrackRowMetadataMenuBeingDestroyed(const TSharedRef<IMenu>& Menu, TSharedRef<IDetailsView> DetailsView)
{
	TSharedPtr<SWidget> ContentWidget = Menu->GetContent();
	TSharedPtr<SWidget> ParentWidget = DetailsView;
	while (ParentWidget)
	{
		if (ParentWidget == ContentWidget)
		{
			// Track Row Metadata menu has closed, clear the metadata helper list
			TrackRowMetadataHelperList.Empty();
			FSlateApplication::Get().OnMenuBeingDestroyed().RemoveAll(this);
			break;
		}
		ParentWidget = ParentWidget->GetParentWidget();
	}
}

TSharedPtr<ISequencer> ULevelSequenceEditorSubsystem::GetActiveSequencer() const
{
	// Prefer the Level Sequence editor's Sequencer, which the subsystem's async, outliner and curve editor functions already address.
	// The Sequencers array is in creation order and also holds Sequencers that other hosts, such as Motion Design, opened on level
	// sequences, so without this an editor opened earlier would be returned instead of the one in use.
	if (const TSharedPtr<ISequencer> EditorSequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer())
	{
		UMovieSceneSequence* const Sequence = EditorSequencer->GetFocusedMovieSceneSequence();
		if (Sequence && Sequence->IsA<ULevelSequence>())
		{
			return EditorSequencer;
		}
	}

	for (TWeakPtr<ISequencer> Ptr : Sequencers)
	{
		if (Ptr.IsValid())
		{
			UMovieSceneSequence* Sequence = Ptr.Pin()->GetFocusedMovieSceneSequence();
			if (Sequence && Sequence->IsA<ULevelSequence>())
			{
				return Ptr.Pin();
			}
		}
	}

	return nullptr;
}

void ULevelSequenceEditorSubsystem::SetEmulatedNetworkMask(const EMovieSceneServerClientMask NetworkMask)
{
	const TSharedPtr<ISequencer> Sequencer = GetActiveSequencer();
	if (!Sequencer.IsValid())
	{
		RaiseScriptingError(TEXT("No level sequence is open in Sequencer"));
		return;
	}

	const FMovieSceneRootEvaluationTemplateInstance& Template = Sequencer->GetEvaluationTemplate();
	if (!GetScriptableMovieScene(Template.GetRootSequence(), false, TEXT("root level sequence"))
		|| !GetScriptableMovieScene(Sequencer->GetFocusedMovieSceneSequence(), false, TEXT("focused level sequence")))
	{
		return;
	}

	if (NetworkMask == EMovieSceneServerClientMask::None)
	{
		RaiseScriptingError(TEXT("SetEmulatedNetworkMask cannot set the emulation mask to None"));
		return;
	}

	Sequencer->SetEmulatedNetworkMask(NetworkMask);
}

EMovieSceneServerClientMask ULevelSequenceEditorSubsystem::GetEmulatedNetworkMask() const
{
	const TSharedPtr<ISequencer> Sequencer = GetActiveSequencer();
	if (!Sequencer.IsValid())
	{
		RaiseScriptingError(TEXT("No level sequence is open in Sequencer"));
		return EMovieSceneServerClientMask::All;
	}

	const FMovieSceneRootEvaluationTemplateInstance& Template = Sequencer->GetEvaluationTemplate();
	if (!GetScriptableMovieScene(Template.GetRootSequence(), false, TEXT("root level sequence"))
		|| !GetScriptableMovieScene(Sequencer->GetFocusedMovieSceneSequence(), false, TEXT("focused level sequence")))
	{
		return EMovieSceneServerClientMask::All;
	}

	return Sequencer->GetEmulatedNetworkMask();
}

TSharedPtr<FLevelSequencePlaybackContext> ULevelSequenceEditorSubsystem::GetActivePlaybackContext()
{
	const TSharedPtr<ISequencer> Sequencer = GetActiveSequencer();
	TSharedPtr<FLevelSequencePlaybackContext> PlaybackContext;
	if (Sequencer)
	{
		FLevelSequenceEditorToolkit::IterateOpenToolkits([&Sequencer, &PlaybackContext](FLevelSequenceEditorToolkit& Toolkit)
		{
			if (Toolkit.GetSequencer() == Sequencer)
			{
				PlaybackContext = Toolkit.GetPlaybackContext();
				return false;
			}
			return true;
		});
	}

	if (!PlaybackContext)
	{
		RaiseScriptingError(TEXT("No Level Sequence editor is open"));
		return nullptr;
	}
	if (!GetScriptableMovieScene(PlaybackContext->GetLevelSequence(), false, TEXT("open level sequence")))
	{
		return nullptr;
	}
	return PlaybackContext;
}

FLevelSequencePlaybackContextOption ULevelSequenceEditorSubsystem::MakePlaybackContextOption(UWorld* World, IMovieScenePlaybackClient* Client) const
{
	FLevelSequencePlaybackContextOption Option;
	Option.World = World;
	Option.Client = Cast<AActor>(Client);
	Option.Description = FLevelSequencePlaybackContext::GetContextAndClientDescription(World, Client).ToString();
	return Option;
}

TArray<FLevelSequencePlaybackContextOption> ULevelSequenceEditorSubsystem::GetPlaybackContextOptions()
{
	const TSharedPtr<FLevelSequencePlaybackContext> PlaybackContext = GetActivePlaybackContext();
	if (!PlaybackContext)
	{
		return {};
	}

	TArray<FLevelSequencePlaybackContextOption> Options;
	for (const FLevelSequencePlaybackContext::FContextAndClient& ContextAndClient : FLevelSequencePlaybackContext::GetAvailableContextsAndClients(PlaybackContext->GetLevelSequence()))
	{
		Options.Add(MakePlaybackContextOption(ContextAndClient.Key, ContextAndClient.Value));
	}
	return Options;
}

FLevelSequencePlaybackContextOption ULevelSequenceEditorSubsystem::GetPlaybackContext()
{
	const TSharedPtr<FLevelSequencePlaybackContext> PlaybackContext = GetActivePlaybackContext();
	if (!PlaybackContext)
	{
		return FLevelSequencePlaybackContextOption();
	}

	const FLevelSequencePlaybackContext::FContextAndClient ContextAndClient = PlaybackContext->GetPlaybackContextAndClient();
	return MakePlaybackContextOption(ContextAndClient.Key, ContextAndClient.Value);
}

void ULevelSequenceEditorSubsystem::SetPlaybackContext(UWorld* World, AActor* Client)
{
	const TSharedPtr<FLevelSequencePlaybackContext> PlaybackContext = GetActivePlaybackContext();
	if (!PlaybackContext)
	{
		return;
	}
	if (!World)
	{
		RaiseScriptingError(TEXT("A world is required; use ResetPlaybackContext to choose automatically"));
		return;
	}

	// Only the world picker's choices are accepted, so the world is an editor or PIE world and the client can preview this sequence.
	for (const FLevelSequencePlaybackContext::FContextAndClient& ContextAndClient : FLevelSequencePlaybackContext::GetAvailableContextsAndClients(PlaybackContext->GetLevelSequence()))
	{
		if (ContextAndClient.Key == World && Cast<AActor>(ContextAndClient.Value) == Client)
		{
			PlaybackContext->OverrideWith(ContextAndClient.Key, ContextAndClient.Value);
			return;
		}
	}

	RaiseScriptingError(Client
		? FString::Printf(TEXT("'%s' cannot preview the sequence in world '%s'; see GetPlaybackContextOptions"), *Client->GetPathName(), *World->GetPathName())
		: FString::Printf(TEXT("World '%s' is not an option for the sequence; see GetPlaybackContextOptions"), *World->GetPathName()));
}

void ULevelSequenceEditorSubsystem::ResetPlaybackContext()
{
	if (const TSharedPtr<FLevelSequencePlaybackContext> PlaybackContext = GetActivePlaybackContext())
	{
		PlaybackContext->OverrideWith(nullptr, nullptr);
	}
}

USequencerModuleScriptingLayer* ULevelSequenceEditorSubsystem::GetScriptingLayer()
{
	TSharedPtr<ISequencer> Sequencer = GetActiveSequencer();
	if (Sequencer)
	{
		return Cast<USequencerModuleScriptingLayer>(Sequencer->GetViewModel()->GetScriptingLayer());
	}
	return nullptr;
}

USequencerCurveEditorObject* ULevelSequenceEditorSubsystem::GetCurveEditor()
{
	TObjectPtr<USequencerCurveEditorObject> CurveEditorObject;
	TSharedPtr<ISequencer> Sequencer = GetActiveSequencer();
	if (Sequencer)
	{
		TObjectPtr<USequencerCurveEditorObject> *ExistingCurveEditorObject = CurveEditorObjects.Find(Sequencer);
		if (ExistingCurveEditorObject)
		{
			CurveEditorObject = *ExistingCurveEditorObject;
		}
		else
		{
			CurveEditorObject = NewObject<USequencerCurveEditorObject>(this);
			CurveEditorObject->SetSequencer(Sequencer);
			CurveEditorObjects.Add(Sequencer, CurveEditorObject);
			CurveEditorArray.Add(CurveEditorObject);
		}
	}
	return CurveEditorObject;
}

USequencerCurveEditorObject* ULevelSequenceEditorSubsystem::GetActiveCurveEditorOrReport(const TCHAR* Operation, bool bRequireWritable)
{
	const TSharedPtr<ISequencer> Sequencer = GetActiveSequencer();
	USequencerCurveEditorObject* CurveEditor = GetCurveEditor();
	if (!CurveEditor || !Sequencer)
	{
		RaiseScriptingError(FString::Printf(TEXT("%s requires an active Sequencer"), Operation));
		return nullptr;
	}
	if (!GetScriptableMovieScene(Sequencer->GetRootMovieSceneSequence(), false, TEXT("root level sequence"))
		|| !GetScriptableMovieScene(Sequencer->GetFocusedMovieSceneSequence(), bRequireWritable, TEXT("focused level sequence")))
	{
		return nullptr;
	}
	return CurveEditor;
}

void ULevelSequenceEditorSubsystem::OpenCurveEditor()
{
	USequencerCurveEditorObject* CurveEditor = GetActiveCurveEditorOrReport(TEXT("OpenCurveEditor"));
	if (!CurveEditor)
	{
		return;
	}
	CurveEditor->OpenCurveEditor();
}

void ULevelSequenceEditorSubsystem::CloseCurveEditor()
{
	USequencerCurveEditorObject* CurveEditor = GetActiveCurveEditorOrReport(TEXT("CloseCurveEditor"));
	if (!CurveEditor)
	{
		return;
	}
	CurveEditor->CloseCurveEditor();
}

bool ULevelSequenceEditorSubsystem::IsCurveEditorOpen()
{
	USequencerCurveEditorObject* CurveEditor = GetActiveCurveEditorOrReport(TEXT("IsCurveEditorOpen"));
	return CurveEditor && CurveEditor->IsCurveEditorOpen();
}

TArray<FSequencerChannelProxy> ULevelSequenceEditorSubsystem::GetCurveEditorChannelsWithSelectedKeys()
{
	USequencerCurveEditorObject* CurveEditor = GetActiveCurveEditorOrReport(TEXT("GetCurveEditorChannelsWithSelectedKeys"));
	return CurveEditor ? CurveEditor->GetChannelsWithSelectedKeys() : TArray<FSequencerChannelProxy>();
}

TArray<int32> ULevelSequenceEditorSubsystem::GetCurveEditorSelectedKeys(const FSequencerChannelProxy& Channel)
{
	USequencerCurveEditorObject* CurveEditor = GetActiveCurveEditorOrReport(TEXT("GetCurveEditorSelectedKeys"));
	return CurveEditor ? CurveEditor->GetSelectedKeys(Channel) : TArray<int32>();
}

void ULevelSequenceEditorSubsystem::SelectCurveEditorKeys(const FSequencerChannelProxy& Channel, const TArray<int32>& Indices)
{
	USequencerCurveEditorObject* CurveEditor = GetActiveCurveEditorOrReport(TEXT("SelectCurveEditorKeys"));
	if (!CurveEditor)
	{
		return;
	}
	CurveEditor->SelectKeys(Channel, Indices);
}

void ULevelSequenceEditorSubsystem::EmptyCurveEditorSelection()
{
	USequencerCurveEditorObject* CurveEditor = GetActiveCurveEditorOrReport(TEXT("EmptyCurveEditorSelection"));
	if (!CurveEditor)
	{
		return;
	}
	CurveEditor->EmptySelection();
}

void ULevelSequenceEditorSubsystem::ShowCurve(const FSequencerChannelProxy& Channel, bool bShowCurve)
{
	USequencerCurveEditorObject* CurveEditor = GetActiveCurveEditorOrReport(TEXT("ShowCurve"));
	if (!CurveEditor)
	{
		return;
	}
	CurveEditor->ShowCurve(Channel, bShowCurve);
}

bool ULevelSequenceEditorSubsystem::IsCurveShown(const FSequencerChannelProxy& Channel)
{
	USequencerCurveEditorObject* CurveEditor = GetActiveCurveEditorOrReport(TEXT("IsCurveShown"));
	return CurveEditor && CurveEditor->IsCurveShown(Channel);
}

void ULevelSequenceEditorSubsystem::SetCurveEditorViewMode(const ESequencerCurveEditorViewMode ViewMode)
{
	USequencerCurveEditorObject* const CurveEditor = GetActiveCurveEditorOrReport(TEXT("SetCurveEditorViewMode"));
	if (!CurveEditor)
	{
		return;
	}

	CurveEditor->SetViewMode(ViewMode);
}

ESequencerCurveEditorViewMode ULevelSequenceEditorSubsystem::GetCurveEditorViewMode()
{
	USequencerCurveEditorObject* const CurveEditor = GetActiveCurveEditorOrReport(TEXT("GetCurveEditorViewMode"));
	return CurveEditor ? CurveEditor->GetViewMode() : ESequencerCurveEditorViewMode::Absolute;
}

void ULevelSequenceEditorSubsystem::FrameAllCurves()
{
	USequencerCurveEditorObject* const CurveEditor = GetActiveCurveEditorOrReport(TEXT("FrameAllCurves"));
	if (!CurveEditor)
	{
		return;
	}

	CurveEditor->FrameAll();
}

void ULevelSequenceEditorSubsystem::FrameCurveEditorSelection()
{
	USequencerCurveEditorObject* const CurveEditor = GetActiveCurveEditorOrReport(TEXT("FrameCurveEditorSelection"));
	if (!CurveEditor)
	{
		return;
	}

	CurveEditor->FrameSelection();
}

void ULevelSequenceEditorSubsystem::BufferCurves()
{
	USequencerCurveEditorObject* const CurveEditor = GetActiveCurveEditorOrReport(TEXT("BufferCurves"));
	if (!CurveEditor)
	{
		return;
	}

	CurveEditor->BufferCurves();
}

void ULevelSequenceEditorSubsystem::ApplyBufferedCurves()
{
	USequencerCurveEditorObject* const CurveEditor = GetActiveCurveEditorOrReport(TEXT("ApplyBufferedCurves"), /*bRequireWritable*/ true);
	if (!CurveEditor)
	{
		return;
	}

	CurveEditor->ApplyBufferedCurves();
}

void ULevelSequenceEditorSubsystem::SwapBufferedCurves()
{
	USequencerCurveEditorObject* const CurveEditor = GetActiveCurveEditorOrReport(TEXT("SwapBufferedCurves"), /*bRequireWritable*/ true);
	if (!CurveEditor)
	{
		return;
	}

	CurveEditor->SwapBufferedCurves();
}

int32 ULevelSequenceEditorSubsystem::GetNumBufferedCurves()
{
	USequencerCurveEditorObject* const CurveEditor = GetActiveCurveEditorOrReport(TEXT("GetNumBufferedCurves"));
	return CurveEditor ? CurveEditor->GetNumBufferedCurves() : 0;
}

void ULevelSequenceEditorSubsystem::PinCurve(const FSequencerChannelProxy& Channel, bool bPin)
{
	USequencerCurveEditorObject* const CurveEditor = GetActiveCurveEditorOrReport(TEXT("PinCurve"));
	if (!CurveEditor)
	{
		return;
	}

	CurveEditor->PinCurve(Channel, bPin);
}

bool ULevelSequenceEditorSubsystem::IsCurvePinned(const FSequencerChannelProxy& Channel)
{
	USequencerCurveEditorObject* const CurveEditor = GetActiveCurveEditorOrReport(TEXT("IsCurvePinned"));
	return CurveEditor && CurveEditor->IsCurvePinned(Channel);
}

TArray<FSequencerChannelProxy> ULevelSequenceEditorSubsystem::GetCurveEditorPinnedChannels()
{
	USequencerCurveEditorObject* const CurveEditor = GetActiveCurveEditorOrReport(TEXT("GetCurveEditorPinnedChannels"));
	return CurveEditor ? CurveEditor->GetPinnedChannels() : TArray<FSequencerChannelProxy>();
}

void ULevelSequenceEditorSubsystem::ExpandAllCurveEditorNodes()
{
	USequencerCurveEditorObject* const CurveEditor = GetActiveCurveEditorOrReport(TEXT("ExpandAllCurveEditorNodes"));
	if (!CurveEditor)
	{
		return;
	}

	CurveEditor->ExpandAllNodes();
}

void ULevelSequenceEditorSubsystem::CollapseAllCurveEditorNodes()
{
	USequencerCurveEditorObject* const CurveEditor = GetActiveCurveEditorOrReport(TEXT("CollapseAllCurveEditorNodes"));
	if (!CurveEditor)
	{
		return;
	}

	CurveEditor->CollapseAllNodes();
}

void ULevelSequenceEditorSubsystem::SortAllCurveEditorNodes()
{
	USequencerCurveEditorObject* const CurveEditor = GetActiveCurveEditorOrReport(TEXT("SortAllCurveEditorNodes"));
	if (!CurveEditor)
	{
		return;
	}

	CurveEditor->SortAllNodes();
}

void ULevelSequenceEditorSubsystem::SetPreviewLanguage(UMovieSceneSequence* Sequence, const FString& Culture)
{
	// Previewing changes nothing that is saved, so read-only sequences can be auditioned too.
	UMovieScene* MovieScene = GetScriptableMovieScene(Sequence, false, TEXT("level sequence"));
	if (!MovieScene)
	{
		return;
	}
	if (Culture.IsEmpty())
	{
		if (UMovieSceneLanguagePreviewDecoration* Decoration = MovieScene->FindDecoration<UMovieSceneLanguagePreviewDecoration>())
		{
			TrackPreviewLanguage(*MovieScene, *Decoration, true /* bCleared */);
			const TGuardValue<ITransaction*> NoUndo(GUndo, nullptr);
			MovieScene->RemoveDecoration<UMovieSceneLanguagePreviewDecoration>();
		}
		return;
	}
	// GetCulture canonicalizes aliases such as "zh-CN", but can also turn an unrecognized name into an unrelated culture.
	FString Language = Culture.Replace(TEXT("_"), TEXT("-"));
	Language.Split(TEXT("-"), &Language, nullptr);
	const FCulturePtr FoundCulture = FInternationalization::Get().GetCulture(Culture);
	if (!FoundCulture || !FoundCulture->GetTwoLetterISOLanguageName().Equals(Language, ESearchCase::IgnoreCase))
	{
		RaiseScriptingError(FString::Printf(TEXT("SetPreviewLanguage failed: '%s' is not a known culture"), *Culture));
		return;
	}
	TrackPreviewLanguage(*MovieScene, *ApplyPreviewLanguage(*MovieScene, FoundCulture->GetName()), false /* bCleared */);
}

UMovieSceneLanguagePreviewDecoration* ULevelSequenceEditorSubsystem::ApplyPreviewLanguage(UMovieScene& MovieScene, const FString& CultureName)
{
	// A preview is never part of undo, which would otherwise kill the decoration the movie scene still holds.
	const TGuardValue<ITransaction*> NoUndo(GUndo, nullptr);
	// Transient like the audio track's language menu, so the preview never reaches the saved asset.
	UMovieSceneLanguagePreviewDecoration* Decoration = MovieScene.GetOrCreateDecoration<UMovieSceneLanguagePreviewDecoration>();
	Decoration->SetFlags(RF_Transient);
	Decoration->PreviewLanguage = CultureName;
	MovieScene.MarkAsChanged();
	return Decoration;
}

void ULevelSequenceEditorSubsystem::TrackPreviewLanguage(UMovieScene& MovieScene, UMovieSceneLanguagePreviewDecoration& Decoration, bool bCleared)
{
	TrackedPreviewLanguages.Add(&MovieScene, FTrackedPreviewLanguage{ &Decoration, bCleared });
	if (!PreviewLanguageUndoClient)
	{
		PreviewLanguageUndoClient = MakeShared<UE::LevelSequenceEditor::Private::FPreviewLanguageUndoClient>(
			[WeakThis = TWeakObjectPtr<ULevelSequenceEditorSubsystem>(this)]()
			{
				if (ULevelSequenceEditorSubsystem* This = WeakThis.Get())
				{
					This->RestorePreviewLanguages();
				}
			});
	}
}

void ULevelSequenceEditorSubsystem::RemovePreviewLanguageBeforeSave(UObject* Object, FObjectPreSaveContext SaveContext)
{
	// The decoration is transient, but its slot in the movie scene's decoration list would still be saved as an empty entry.
	UMovieScene* MovieScene = Cast<UMovieScene>(Object);
	UMovieSceneLanguagePreviewDecoration* Decoration = MovieScene ? MovieScene->FindDecoration<UMovieSceneLanguagePreviewDecoration>() : nullptr;
	if (Decoration && Decoration->HasAnyFlags(RF_Transient))
	{
		PreviewLanguagesBeingSaved.Add(Decoration);
		{
			// Keep the saved signature what it would be without a preview.
			const UE::MovieScene::FScopedSignedObjectModifySuppress KeepSignature;
			const TGuardValue<ITransaction*> NoUndo(GUndo, nullptr);
			MovieScene->RemoveDecoration<UMovieSceneLanguagePreviewDecoration>();
		}

		// A failed or canceled save never sends the saved event, so also restore once the save has returned.
		if (!PreviewLanguageRestoreTicker.IsValid())
		{
			PreviewLanguageRestoreTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float)
			{
				PreviewLanguageRestoreTicker.Reset();
				RestorePreviewLanguages();
				return false;
			}));
		}
	}
}

void ULevelSequenceEditorSubsystem::RestorePreviewLanguages()
{
	// The movie scene ends up as it was before the save or undo, so it doesn't need to re-evaluate or change its signature.
	const UE::MovieScene::FScopedSignedObjectModifySuppress KeepSignature;
	const TGuardValue<ITransaction*> NoUndo(GUndo, nullptr);

	for (UMovieSceneLanguagePreviewDecoration* Decoration : PreviewLanguagesBeingSaved)
	{
		UMovieScene* MovieScene = Decoration ? Decoration->GetTypedOuter<UMovieScene>() : nullptr;
		if (MovieScene && !MovieScene->FindDecoration<UMovieSceneLanguagePreviewDecoration>())
		{
			MovieScene->AddDecoration(Decoration);
		}
	}
	PreviewLanguagesBeingSaved.Reset();

	for (auto It = TrackedPreviewLanguages.CreateIterator(); It; ++It)
	{
		UMovieScene* MovieScene = It->Key.Get();
		UMovieSceneLanguagePreviewDecoration* Decoration = It->Value.Decoration.Get();
		if (!MovieScene || !Decoration)
		{
			It.RemoveCurrent();
			continue;
		}

		const UMovieSceneLanguagePreviewDecoration* Current = MovieScene->FindDecoration<UMovieSceneLanguagePreviewDecoration>();
		if (!It->Value.bCleared && !Current)
		{
			MovieScene->AddDecoration(Decoration);
		}
		else if (It->Value.bCleared && Current == Decoration)
		{
			MovieScene->RemoveDecoration<UMovieSceneLanguagePreviewDecoration>();
		}
	}
}

void ULevelSequenceEditorSubsystem::RestorePreviewLanguagesAfterSave(const FString& PackageFileName, UPackage* Package, FObjectPostSaveContext SaveContext)
{
	const UE::MovieScene::FScopedSignedObjectModifySuppress KeepSignature;
	const TGuardValue<ITransaction*> NoUndo(GUndo, nullptr);
	for (int32 Index = PreviewLanguagesBeingSaved.Num() - 1; Index >= 0; --Index)
	{
		UMovieSceneLanguagePreviewDecoration* Decoration = PreviewLanguagesBeingSaved[Index];
		UMovieScene* MovieScene = Decoration ? Decoration->GetTypedOuter<UMovieScene>() : nullptr;
		if (!MovieScene || MovieScene->GetPackage() == Package)
		{
			if (MovieScene && !MovieScene->FindDecoration<UMovieSceneLanguagePreviewDecoration>())
			{
				MovieScene->AddDecoration(Decoration);
			}
			PreviewLanguagesBeingSaved.RemoveAtSwap(Index);
		}
	}
}

FString ULevelSequenceEditorSubsystem::GetPreviewLanguage(UMovieSceneSequence* Sequence)
{
	const UMovieScene* MovieScene = GetScriptableMovieScene(Sequence, false, TEXT("level sequence"));
	const UMovieSceneLanguagePreviewDecoration* Decoration = MovieScene ? MovieScene->FindDecoration<UMovieSceneLanguagePreviewDecoration>() : nullptr;
	return Decoration ? Decoration->PreviewLanguage : FString();
}

namespace
{
	/** Whether the Curve Editor's filter panel, which edits the filter's class default object, lets a user change Property. */
	bool IsCurveEditorFilterPanelEditable(const FProperty& Property)
	{
		return Property.HasAnyPropertyFlags(CPF_Edit)
			&& !Property.HasAnyPropertyFlags(CPF_EditConst | CPF_DisableEditOnTemplate)
			&& Property.ArrayDim == 1;
	}

	/**
	 * Parses a base 10 integer with an optional sign and nothing else. FDefaultValueHelper reads a leading 0 as octal
	 * and wraps values outside int64.
	 */
	bool TryParseCurveEditorFilterInteger(const FString& Text, int64& OutValue)
	{
		const FString Trimmed = Text.TrimStartAndEnd();
		const bool bNegative = Trimmed.StartsWith(TEXT("-"));
		int32 Index = (bNegative || Trimmed.StartsWith(TEXT("+"))) ? 1 : 0;
		if (Index >= Trimmed.Len())
		{
			return false;
		}

		uint64 Magnitude = 0;
		for (; Index < Trimmed.Len(); ++Index)
		{
			const TCHAR Character = Trimmed[Index];
			if (Character < TEXT('0') || Character > TEXT('9'))
			{
				return false;
			}
			const uint64 Digit = Character - TEXT('0');
			if (Magnitude > (static_cast<uint64>(MAX_int64) - Digit) / 10)
			{
				return false;
			}
			Magnitude = Magnitude * 10 + Digit;
		}
		OutValue = bNegative ? -static_cast<int64>(Magnitude) : static_cast<int64>(Magnitude);
		return true;
	}

	/**
	 * Sets one filter setting from text, returning an error message, or an empty string when the setting was applied.
	 * Import text ignores unknown struct members, and for numbers accepts empty text and stops at an exponent, so only
	 * leaf properties can be set, with nested struct members named by path (e.g. SmartReduceParams.TolerancePercentage),
	 * and numbers are parsed strictly. Ranges are left to the filters, which guard their own settings.
	 */
	FString ApplyCurveEditorFilterSetting(UCurveEditorFilterBase& Filter, const FString& Path, const FString& Value)
	{
		const FString FilterName = Filter.GetClass()->GetName();
		TArray<FString> Names;
		Path.ParseIntoArray(Names, TEXT("."), /*bCullEmpty*/ false);

		const UStruct* Struct = Filter.GetClass();
		void* Container = &Filter;
		const FProperty* Leaf = nullptr;
		for (int32 Index = 0; Index < Names.Num(); ++Index)
		{
			Leaf = Struct->FindPropertyByName(FName(*Names[Index]));
			if (!Leaf || !IsCurveEditorFilterPanelEditable(*Leaf))
			{
				return FString::Printf(TEXT("%s has no editable setting '%s'"), *FilterName, *Path);
			}

			// Bake's details customization shows either its frame or its seconds settings, and Bake only uses those
			if (const UCurveEditorBakeFilter* const Bake = Cast<UCurveEditorBakeFilter>(&Filter); Bake && Index == 0)
			{
				static const FName FrameSettings[] = {
					GET_MEMBER_NAME_CHECKED(UCurveEditorBakeFilter, BakeInterval),
					GET_MEMBER_NAME_CHECKED(UCurveEditorBakeFilter, CustomRange) };
				static const FName SecondsSettings[] = {
					GET_MEMBER_NAME_CHECKED(UCurveEditorBakeFilter, BakeIntervalInSeconds),
					GET_MEMBER_NAME_CHECKED(UCurveEditorBakeFilter, CustomRangeMinInSeconds),
					GET_MEMBER_NAME_CHECKED(UCurveEditorBakeFilter, CustomRangeMaxInSeconds) };
				const TConstArrayView<FName> HiddenSettings = Bake->bUseSeconds ? MakeArrayView(FrameSettings) : MakeArrayView(SecondsSettings);
				if (HiddenSettings.Contains(Leaf->GetFName()))
				{
					return FString::Printf(TEXT("%s bakes in %s here, so it ignores '%s'; set %s instead"), *FilterName,
						Bake->bUseSeconds ? TEXT("seconds") : TEXT("frames"), *Path,
						Bake->bUseSeconds ? TEXT("BakeIntervalInSeconds and CustomRangeMin/MaxInSeconds") : TEXT("BakeInterval.Value and CustomRange.Min/Max.Value"));
				}
			}

			if (Index + 1 < Names.Num())
			{
				const FStructProperty* const StructProperty = CastField<FStructProperty>(Leaf);
				if (!StructProperty)
				{
					return FString::Printf(TEXT("%s has no editable setting '%s'"), *FilterName, *Path);
				}
				Container = StructProperty->ContainerPtrToValuePtr<void>(Container);
				Struct = StructProperty->Struct;
			}
		}

		if (!Leaf)
		{
			return FString::Printf(TEXT("%s has no editable setting '%s'"), *FilterName, *Path);
		}

		void* const ValuePtr = Leaf->ContainerPtrToValuePtr<void>(Container);
		const FString InvalidValue = FString::Printf(TEXT("'%s' is not a valid value for %s.%s"), *Value, *FilterName, *Path);

		if (const FNumericProperty* const Numeric = CastField<FNumericProperty>(Leaf); Numeric && !Numeric->IsEnum())
		{
			if (Numeric->IsFloatingPoint())
			{
				// FDefaultValueHelper accepts a lone "." or an exponent with nothing before it ("e5") as zero
				bool bMantissaHasDigit = false;
				for (const TCHAR Character : Value)
				{
					if (Character == TEXT('e') || Character == TEXT('E'))
					{
						break;
					}
					bMantissaHasDigit |= Character >= TEXT('0') && Character <= TEXT('9');
				}

				// A finite double can still overflow a float property to infinity
				double Number = 0.0;
				if (!bMantissaHasDigit || !FDefaultValueHelper::ParseDouble(Value, Number) || !FMath::IsFinite(Number)
					|| (Numeric->IsA<FFloatProperty>() && FMath::Abs(Number) > TNumericLimits<float>::Max()))
				{
					return InvalidValue;
				}
				Numeric->SetFloatingPointPropertyValue(ValuePtr, Number);
			}
			else
			{
				int64 Integer = 0;
				if (!TryParseCurveEditorFilterInteger(Value, Integer) || !Numeric->CanHoldValue(Integer))
				{
					return InvalidValue;
				}
				Numeric->SetIntPropertyValue(ValuePtr, Integer);
			}
			return FString();
		}

		if (Leaf->IsA<FStructProperty>())
		{
			return FString::Printf(TEXT("%s.%s is a struct; set its members by path, e.g. %s.<Member>"), *FilterName, *Path, *Path);
		}
		if (!Leaf->IsA<FBoolProperty>() && !Leaf->IsA<FEnumProperty>() && !Leaf->IsA<FByteProperty>()
			&& !Leaf->IsA<FStrProperty>() && !Leaf->IsA<FNameProperty>())
		{
			return FString::Printf(TEXT("%s.%s has a type that can't be set from a script"), *FilterName, *Path);
		}

		// Reject leftover text, which import otherwise ignores
		FStringOutputDevice ImportErrors;
		const TCHAR* ImportEnd = Leaf->ImportText_Direct(*Value, ValuePtr, &Filter, PPF_None, &ImportErrors);
		while (ImportEnd && FChar::IsWhitespace(*ImportEnd))
		{
			++ImportEnd;
		}
		if (!ImportEnd || *ImportEnd != TCHAR('\0'))
		{
			return ImportErrors.IsEmpty() ? InvalidValue : FString::Printf(TEXT("%s: %s"), *InvalidValue, *ImportErrors);
		}
		return FString();
	}
}

void ULevelSequenceEditorSubsystem::ApplyCurveEditorFilter(TSubclassOf<UCurveEditorFilterBase> FilterClass, const TMap<FName, FString>& FilterSettings)
{
	// The base class is concrete but filters nothing; the Curve Editor's filter panel excludes it too.
	if (!FilterClass || FilterClass == UCurveEditorFilterBase::StaticClass()
		|| FilterClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
	{
		RaiseScriptingError(TEXT("ApplyCurveEditorFilter requires a concrete, non-deprecated subclass of CurveEditorFilterBase"));
		return;
	}

	USequencerCurveEditorObject* CurveEditor = GetActiveCurveEditorOrReport(TEXT("ApplyCurveEditorFilter"), /*bRequireWritable*/ true);
	if (!CurveEditor)
	{
		return;
	}

	// USequencerCurveEditorObject::ApplyFilter silently does nothing without a live Curve Editor.
	const TSharedPtr<FCurveEditor> NativeCurveEditor = CurveEditor->GetCurveEditor();
	if (!CurveEditor->IsCurveEditorOpen() || !NativeCurveEditor)
	{
		RaiseScriptingError(TEXT("ApplyCurveEditorFilter requires the Curve Editor to be open; call OpenCurveEditor first"));
		return;
	}

	// The filter panel edits and initializes the class default object, and Bake's initialization only resets its
	// settings when the Sequencer's rates differ from those it cached. A new instance has no cache, so its own
	// initialization would discard the panel's settings: initialize the defaults as the panel does, initialize the
	// instance for any state it needs, then restore the defaults' settings before applying the overrides.
	UCurveEditorFilterBase* const FilterDefaults = FilterClass->GetDefaultObject<UCurveEditorFilterBase>();
	FilterDefaults->InitializeFilter(NativeCurveEditor.ToSharedRef());

	UCurveEditorFilterBase* const Filter = NewObject<UCurveEditorFilterBase>(GetTransientPackage(), FilterClass);
	Filter->InitializeFilter(NativeCurveEditor.ToSharedRef());
	for (TFieldIterator<FProperty> It(FilterClass); It; ++It)
	{
		It->CopyCompleteValue_InContainer(Filter, FilterDefaults);
	}

	for (const TPair<FName, FString>& Setting : FilterSettings)
	{
		const FString Error = ApplyCurveEditorFilterSetting(*Filter, Setting.Key.ToString(), Setting.Value);
		if (!Error.IsEmpty())
		{
			RaiseScriptingError(FString::Printf(TEXT("ApplyCurveEditorFilter: %s"), *Error));
			return;
		}
	}

	// The filter panel disables Apply in these cases; applying would record an empty transaction.
	if (!Filter->CanApplyFilter(NativeCurveEditor.ToSharedRef()))
	{
		RaiseScriptingError(FString::Printf(TEXT("ApplyCurveEditorFilter: %s can't be applied; select keys or show curves it supports, and check its settings"),
			*FilterClass->GetName()));
		return;
	}

	// ApplyFilter would initialize again and could reset the overrides
	CurveEditor->ApplyInitializedFilter(Filter);
}

/** InSequencer when scripting may read its sequences and its host supports limiting viewport selection, or null after raising */
static TSharedPtr<ISequencer> RequireViewportSelectability(const TSharedPtr<ISequencer>& InSequencer)
{
	if (!InSequencer.IsValid())
	{
		RaiseScriptingError(TEXT("No level sequence is open in Sequencer"));
		return nullptr;
	}

	if (!GetScriptableMovieScene(InSequencer->GetRootMovieSceneSequence(), false, TEXT("root level sequence"))
		|| !GetScriptableMovieScene(InSequencer->GetFocusedMovieSceneSequence(), false, TEXT("focused level sequence")))
	{
		return nullptr;
	}

	if (!InSequencer->GetHostCapabilities().bSupportsViewportSelectability)
	{
		RaiseScriptingError(TEXT("The active Sequencer's host does not support limiting viewport selection"));
		return nullptr;
	}

	return InSequencer;
}

bool ULevelSequenceEditorSubsystem::IsViewportSelectionLimited() const
{
	const TSharedPtr<ISequencer> Sequencer = RequireViewportSelectability(GetActiveSequencer());
	return Sequencer.IsValid() && Sequencer->IsViewportSelectionLimited();
}

void ULevelSequenceEditorSubsystem::SetViewportSelectionLimited(const bool bLimited)
{
	if (const TSharedPtr<ISequencer> Sequencer = RequireViewportSelectability(GetActiveSequencer()))
	{
		Sequencer->SetViewportSelectionLimited(bLimited);
	}
}

void ULevelSequenceEditorSubsystem::AddDefaultTracksForActor(TSharedRef<ISequencer> InSequencer, AActor& Actor, const FGuid Binding)
{
	static bool bReentrantUpdate = false;
	if (bReentrantUpdate)
	{
		return;
	}

	TGuardValue<bool> ReentrancyGuard(bReentrantUpdate, true);

	// get focused movie scene
	UMovieSceneSequence* Sequence = InSequencer->GetFocusedMovieSceneSequence();

	if (Sequence == nullptr)
	{
		return;
	}

	UMovieScene* MovieScene = Sequence->GetMovieScene();

	if (MovieScene == nullptr)
	{
		return;
	}


	// Create a default section for a new track.
	//
	// @param InNewTrack the track to create a default section for
	// @param InComponent for MovieScene3DTransformTrack, optional scene component to initialize the relative transform
	auto CreateDefaultTrackSection = [&InSequencer, &Actor](UMovieSceneTrack* InNewTrack, UObject* InComponent)
	{
		// Track class permissions can deny track creation. (UMovieScene::IsTrackClassAllowed)
		if (!InNewTrack)
		{
			return;
		}

#if WITH_EDITORONLY_DATA
		if (!InNewTrack->SupportsDefaultSections())
		{
			return;
		}
#endif

		UMovieSceneSection* NewSection;
		if (InNewTrack->GetAllSections().Num() > 0)
		{
			NewSection = InNewTrack->GetAllSections()[0];
		}
		else
		{
			NewSection = InNewTrack->CreateNewSection();
			InNewTrack->AddSection(*NewSection);
		}

		// @todo sequencer: hack: setting defaults for transform tracks
		if (InNewTrack->IsA(UMovieScene3DTransformTrack::StaticClass()) && InSequencer->GetAutoSetTrackDefaults())
		{
			auto TransformSection = Cast<UMovieScene3DTransformSection>(NewSection);

			FTransform Transform = Actor.GetTransform();

			if (USceneComponent* SceneComponent = Cast<USceneComponent>(InComponent))
			{
				Transform = SceneComponent->GetRelativeTransform();

				if (!SceneComponent->GetAttachParent())
				{
					Transform *= UE::LevelSequenceEditor::Private::GetTransformOrigin(InSequencer).Inverse();
				}
			}

			FVector Location = Transform.GetTranslation();
			FRotator Rotation = Transform.GetRotation().Rotator();
			FVector Scale = Transform.GetScale3D();

			TArrayView<FMovieSceneDoubleChannel*> DoubleChannels = TransformSection->GetChannelProxy().GetChannels<FMovieSceneDoubleChannel>();
			DoubleChannels[0]->SetDefault(Location.X);
			DoubleChannels[1]->SetDefault(Location.Y);
			DoubleChannels[2]->SetDefault(Location.Z);

			DoubleChannels[3]->SetDefault(Rotation.Euler().X);
			DoubleChannels[4]->SetDefault(Rotation.Euler().Y);
			DoubleChannels[5]->SetDefault(Rotation.Euler().Z);

			DoubleChannels[6]->SetDefault(Scale.X);
			DoubleChannels[7]->SetDefault(Scale.Y);
			DoubleChannels[8]->SetDefault(Scale.Z);
		}

		if (InSequencer->GetInfiniteKeyAreas())
		{
			NewSection->SetRange(TRange<FFrameNumber>::All());
		}
	};

	TMap<FObjectKey, FGuid> CachedPropertyOwnerBindings;
	TSet<FObjectKey> KnownMissingPropertyOwnerBindings;

	auto GetCachedComponentBinding = [&InSequencer, &CachedPropertyOwnerBindings, &KnownMissingPropertyOwnerBindings]
		(UObject* const InPropertyOwner, const bool bInCreateHandleIfMissing) -> FGuid
	{
		const FObjectKey OwnerKey(InPropertyOwner);
		if (const FGuid* const CachedBinding = CachedPropertyOwnerBindings.Find(OwnerKey))
		{
			return *CachedBinding;
		}

		if (!bInCreateHandleIfMissing && KnownMissingPropertyOwnerBindings.Contains(OwnerKey))
		{
			return FGuid();
		}

		const FGuid ComponentBinding = InSequencer->GetHandleToObject(InPropertyOwner, bInCreateHandleIfMissing);
		if (ComponentBinding.IsValid())
		{
			CachedPropertyOwnerBindings.Add(OwnerKey, ComponentBinding);
			KnownMissingPropertyOwnerBindings.Remove(OwnerKey);
		}
		else if (!bInCreateHandleIfMissing)
		{
			KnownMissingPropertyOwnerBindings.Add(OwnerKey);
		}

		return ComponentBinding;
	};

	auto FindExistingChildComponentBinding = [&InSequencer, MovieScene](const FGuid& InParentBinding, UObject* const InPropertyOwner) -> FGuid
	{
		if (!InParentBinding.IsValid() || !InPropertyOwner)
		{
			return FGuid();
		}

		for (int32 PossessableIndex = 0; PossessableIndex < MovieScene->GetPossessableCount(); ++PossessableIndex)
		{
			const FMovieScenePossessable& Possessable = MovieScene->GetPossessable(PossessableIndex);
			if (Possessable.GetParent() != InParentBinding)
			{
				continue;
			}

			const FGuid CandidateGuid = Possessable.GetGuid();
			for (const TWeakObjectPtr<>& WeakBoundObject : InSequencer->FindObjectsInCurrentSequence(CandidateGuid))
			{
				if (WeakBoundObject.Get() == InPropertyOwner)
				{
					return CandidateGuid;
				}
			}
		}

		return FGuid();
	};

	auto FindPropertyTrackByPath = [MovieScene](const FGuid& InBinding, const FString& InPropertyPath) -> UMovieScenePropertyTrack*
	{
		if (!InBinding.IsValid())
		{
			return nullptr;
		}

		const TArray<UMovieSceneTrack*> PropertyTracks = MovieScene->FindTracks(UMovieScenePropertyTrack::StaticClass(), InBinding, NAME_None);
		for (UMovieSceneTrack* const Track : PropertyTracks)
		{
			UMovieScenePropertyTrack* const PropertyTrack = Cast<UMovieScenePropertyTrack>(Track);
			if (PropertyTrack && PropertyTrack->GetPropertyPath() == InPropertyPath)
			{
				return PropertyTrack;
			}
		}

		return nullptr;
	};

	auto ResolvePropertyTrackClass = [](const FProperty* const InLeafProperty
		, const UE::MovieScene::FPropertyDefinition* const InPropertyDefinition) -> TSubclassOf<UMovieSceneTrack>
	{
		if (!InLeafProperty)
		{
			return nullptr;
		}

		const FString& MetaSequencerTrackClass = InLeafProperty->GetMetaData(TEXT("SequencerTrackClass"));
		if (!MetaSequencerTrackClass.IsEmpty())
		{
			UClass* MetaClass = UClass::TryFindTypeSlow<UClass>(MetaSequencerTrackClass);
			if (!MetaClass)
			{
				MetaClass = LoadObject<UClass>(nullptr, *MetaSequencerTrackClass);
			}
			if (MetaClass)
			{
				return MetaClass;
			}
		}

		if (InPropertyDefinition && InPropertyDefinition->TraitsInstance)
		{
			if (const TSubclassOf<UMovieSceneTrack> TrackType = InPropertyDefinition->TraitsInstance->GetTrackClass(InLeafProperty))
			{
				return TrackType;
			}
		}

		return InPropertyDefinition ? InPropertyDefinition->DefaultTrackType : nullptr;
	};

	auto FindMatchingPropertyDefinition = [](const FProperty* InProperty) -> const UE::MovieScene::FPropertyDefinition*
	{
		if (!InProperty)
		{
			return nullptr;
		}

		const UE::MovieScene::FPropertyRegistry& PropertyRegistry = UE::MovieScene::FBuiltInComponentTypes::Get()->PropertyRegistry;
		for (const UE::MovieScene::FPropertyDefinition& PropertyDefinition : PropertyRegistry.GetProperties())
		{
			if (PropertyDefinition.DefaultTrackType && PropertyDefinition.Handler->SupportsProperty(PropertyDefinition, *InProperty))
			{
				return &PropertyDefinition;
			}
		}

		return nullptr;
	};

	auto TryDirectKeyNumericProperty = [&InSequencer, &CreateDefaultTrackSection](UMovieScenePropertyTrack* const InPropertyTrack
		, UObject* const InPropertyOwner, const TSharedRef<FPropertyPath>& InPropertyPath) -> bool
	{
		if (!InPropertyTrack || !InPropertyOwner || !InPropertyPath->IsValid() || InPropertyPath->GetNumProperties() <= 0)
		{
			return false;
		}

		const void* PropertyContainer = InPropertyOwner;
		for (int32 PropertyIndex = 0; PropertyIndex < InPropertyPath->GetNumProperties() - 1; ++PropertyIndex)
		{
			const FPropertyInfo& PropertyInfo = InPropertyPath->GetPropertyInfo(PropertyIndex);
			const FProperty* const CurrentProperty = PropertyInfo.Property.Get();
			if (!CurrentProperty || PropertyInfo.ArrayIndex != INDEX_NONE)
			{
				return false;
			}

			if (const FStructProperty* const StructProperty = CastField<FStructProperty>(CurrentProperty))
			{
				PropertyContainer = StructProperty->ContainerPtrToValuePtr<void>(PropertyContainer);
			}
			else if (const FObjectProperty* const ObjectProperty = CastField<FObjectProperty>(CurrentProperty))
			{
				const void* const ObjectValuePtr = ObjectProperty->ContainerPtrToValuePtr<void>(PropertyContainer);
				UObject* const ObjectValue = ObjectProperty->GetObjectPropertyValue(ObjectValuePtr);
				if (!ObjectValue)
				{
					return false;
				}
				PropertyContainer = ObjectValue;
			}
			else
			{
				return false;
			}
		}

		const FPropertyInfo& LeafPropertyInfo = InPropertyPath->GetLeafMostProperty();
		const FProperty* const LeafProperty = LeafPropertyInfo.Property.Get();
		if (!LeafProperty)
		{
			return false;
		}
		if (LeafPropertyInfo.ArrayIndex != INDEX_NONE)
		{
			return false;
		}

		const FFrameNumber KeyTime = InSequencer->GetLocalTime().Time.FrameNumber;
		UMovieSceneSection* SectionToKey = InPropertyTrack->GetSectionToKey();

		if (!SectionToKey)
		{
			float Weight = 1.f;
			SectionToKey = InPropertyTrack->FindOrExtendSection(KeyTime, Weight);
		}
		if (!SectionToKey && InPropertyTrack->GetAllSections().IsEmpty())
		{
			CreateDefaultTrackSection(InPropertyTrack, InPropertyOwner);
			SectionToKey = InPropertyTrack->GetAllSections().Num() > 0 ? InPropertyTrack->GetAllSections()[0] : nullptr;
		}

		if (!SectionToKey)
		{
			return false;
		}

		SectionToKey->Modify();

		const void* const LeafValuePtr = LeafProperty->ContainerPtrToValuePtr<void>(PropertyContainer);
		if (!LeafValuePtr)
		{
			return false;
		}

		if (const FFloatProperty* const FloatProperty = CastField<FFloatProperty>(LeafProperty))
		{
			const float Value = FloatProperty->GetPropertyValue(LeafValuePtr);
			if (UMovieSceneFloatSection* const FloatSection = Cast<UMovieSceneFloatSection>(SectionToKey))
			{
				FloatSection->GetChannel().GetData().UpdateOrAddKey(KeyTime, FMovieSceneFloatValue(Value));
				return true;
			}
			if (UMovieSceneDoubleSection* const DoubleSection = Cast<UMovieSceneDoubleSection>(SectionToKey))
			{
				DoubleSection->GetChannel().GetData().UpdateOrAddKey(KeyTime, FMovieSceneDoubleValue(Value));
				return true;
			}
		}
		else if (const FDoubleProperty* const DoubleProperty = CastField<FDoubleProperty>(LeafProperty))
		{
			const double Value = DoubleProperty->GetPropertyValue(LeafValuePtr);
			if (UMovieSceneDoubleSection* const DoubleSection = Cast<UMovieSceneDoubleSection>(SectionToKey))
			{
				DoubleSection->GetChannel().GetData().UpdateOrAddKey(KeyTime, FMovieSceneDoubleValue(Value));
				return true;
			}
		}

		return false;
	};

	// add default tracks
	for (const FLevelSequenceTrackSettings& TrackSettings : GetDefault<ULevelSequenceEditorSettings>()->TrackSettings)
	{
		UClass* MatchingActorClass = TrackSettings.MatchingActorClass.ResolveClass();

		if ((MatchingActorClass == nullptr) || !Actor.IsA(MatchingActorClass))
		{
			continue;
		}

		// add tracks by type
		for (const FSoftClassPath& DefaultTrack : TrackSettings.DefaultTracks)
		{
			UClass* TrackClass = DefaultTrack.ResolveClass();

			// exclude any tracks explicitly marked for exclusion
			for (const FLevelSequenceTrackSettings& ExcludeTrackSettings : GetDefault<ULevelSequenceEditorSettings>()->TrackSettings)
			{
				UClass* ExcludeMatchingActorClass = ExcludeTrackSettings.MatchingActorClass.ResolveClass();

				if ((ExcludeMatchingActorClass == nullptr) || !Actor.IsA(ExcludeMatchingActorClass))
				{
					continue;
				}

				for (const FSoftClassPath& ExcludeDefaultTrack : ExcludeTrackSettings.ExcludeDefaultTracks)
				{
					if (ExcludeDefaultTrack == DefaultTrack)
					{
						TrackClass = nullptr;
						break;
					}
				}
			}

			if (TrackClass != nullptr)
			{
				UMovieSceneTrack* NewTrack = MovieScene->FindTrack(TrackClass, Binding);
				if (!NewTrack)
				{
					NewTrack = MovieScene->AddTrack(TrackClass, Binding);
					CreateDefaultTrackSection(NewTrack, Actor.GetRootComponent());
				}
			}
		}

		// construct a map of the properties that should be excluded per component
		TMap<UObject*, TArray<FString> > ExcludePropertyTracksMap;
		for (const FLevelSequenceTrackSettings& ExcludeTrackSettings : GetDefault<ULevelSequenceEditorSettings>()->TrackSettings)
		{
			UClass* ExcludeMatchingActorClass = ExcludeTrackSettings.MatchingActorClass.ResolveClass();

			if ((ExcludeMatchingActorClass == nullptr) || !Actor.IsA(ExcludeMatchingActorClass))
			{
				continue;
			}

			for (const FLevelSequencePropertyTrackSettings& PropertyTrackSettings : ExcludeTrackSettings.ExcludeDefaultPropertyTracks)
			{
				UObject* PropertyOwner = &Actor;

				// determine object hierarchy
				TArray<FString> ComponentNames;
				PropertyTrackSettings.ComponentPath.ParseIntoArray(ComponentNames, TEXT("."));

				for (const FString& ComponentName : ComponentNames)
				{
					PropertyOwner = FindObjectFast<UObject>(PropertyOwner, *ComponentName);

					if (PropertyOwner == nullptr)
					{
						continue;
					}
				}

				if (PropertyOwner)
				{
					TArray<FString> PropertyNames;
					PropertyTrackSettings.PropertyPath.ParseIntoArray(PropertyNames, TEXT("."));
					ExcludePropertyTracksMap.FindOrAdd(PropertyOwner).Append(PropertyNames);
				}
			}
		}

		// add tracks by property
		for (const FLevelSequencePropertyTrackSettings& PropertyTrackSettings : TrackSettings.DefaultPropertyTracks)
		{
			TSharedRef<FPropertyPath> PropertyPath = FPropertyPath::CreateEmpty();
			UObject* PropertyOwner = &Actor;

			// determine object hierarchy
			TArray<FString> ComponentNames;
			PropertyTrackSettings.ComponentPath.ParseIntoArray(ComponentNames, TEXT("."));

			for (const FString& ComponentName : ComponentNames)
			{
				PropertyOwner = FindObjectFast<UObject>(PropertyOwner, *ComponentName);

				if (PropertyOwner == nullptr)
				{
					return;
				}
			}

			UStruct* PropertyOwnerClass = PropertyOwner->GetClass();

			// determine property path
			TArray<FString> PropertyNames;
			PropertyTrackSettings.PropertyPath.ParseIntoArray(PropertyNames, TEXT("."));

			bool bReplaceWithTransformTrack = false;
			for (const FString& PropertyName : PropertyNames)
			{
				// skip past excluded properties
				if (ExcludePropertyTracksMap.Contains(PropertyOwner) && ExcludePropertyTracksMap[PropertyOwner].Contains(PropertyName))
				{
					PropertyPath = FPropertyPath::CreateEmpty();
					break;
				}

				FProperty* Property = PropertyOwnerClass->FindPropertyByName(*PropertyName);

				if (Property != nullptr)
				{
					PropertyPath->AddProperty(FPropertyInfo(Property));

					// Transform tracks are a special case and must be handled separately.
					if (PropertyOwner->IsA(USceneComponent::StaticClass()) &&
						(PropertyName == TEXT("RelativeLocation") || PropertyName == TEXT("RelativeRotation") || PropertyName == TEXT("RelativeScale3D")))
					{
						bReplaceWithTransformTrack = true;
						break;
					}
				}

				FStructProperty* StructProperty = CastField<FStructProperty>(Property);

				if (StructProperty != nullptr)
				{
					PropertyOwnerClass = StructProperty->Struct;
					continue;
				}

				FObjectProperty* ObjectProperty = CastField<FObjectProperty>(Property);

				if (ObjectProperty != nullptr)
				{
					PropertyOwnerClass = ObjectProperty->PropertyClass;
					continue;
				}

				break;
			}
			// Excluded properties clear the path above; skip all further work for them.
			if (!bReplaceWithTransformTrack && !PropertyPath->IsValid())
			{
				continue;
			}

			FGuid ComponentBinding;

			const FObjectKey PropertyOwnerKey(PropertyOwner);
			if (PropertyOwner == &Actor && Binding.IsValid())
			{
				ComponentBinding = Binding;
				CachedPropertyOwnerBindings.Add(PropertyOwnerKey, ComponentBinding);
			}
			else if (const FGuid* CachedBinding = CachedPropertyOwnerBindings.Find(PropertyOwnerKey))
			{
				ComponentBinding = *CachedBinding;
			}
			else if (KnownMissingPropertyOwnerBindings.Contains(PropertyOwnerKey))
			{
				ComponentBinding.Invalidate();
			}
			else if (PropertyOwner->IsA<UActorComponent>())
			{
				// Avoid the expensive initial lookup for unbound components; we will create on demand below.
				KnownMissingPropertyOwnerBindings.Add(PropertyOwnerKey);
				ComponentBinding.Invalidate();
			}
			else
			{
				ComponentBinding = GetCachedComponentBinding(PropertyOwner, /*bInCreateHandleIfMissing=*/false);
			}

			auto EnsurePropertyOwnerBinding = [&ComponentBinding, &Binding, &Actor, PropertyOwner, MovieScene
				, &FindExistingChildComponentBinding, &CachedPropertyOwnerBindings
				, &KnownMissingPropertyOwnerBindings, &InSequencer]() -> bool
			{
				if (ComponentBinding.IsValid())
				{
					return true;
				}

				UE::Sequencer::FCreateBindingParams CreateBindingParams;
				CreateBindingParams.bSetupDefaults = false;

				if (Binding.IsValid())
				{
					if (const UActorComponent* const PropertyOwnerComponent = Cast<UActorComponent>(PropertyOwner))
					{
						if (PropertyOwnerComponent->GetOwner() == &Actor)
						{
							ComponentBinding = FindExistingChildComponentBinding(Binding, PropertyOwner);
							if (ComponentBinding.IsValid())
							{
								CachedPropertyOwnerBindings.Add(FObjectKey(PropertyOwner), ComponentBinding);
								KnownMissingPropertyOwnerBindings.Remove(FObjectKey(PropertyOwner));
							}
							else
							{
								CreateBindingParams.ParentBindingGuid = Binding;
							}
						}
					}
				}

				if (!ComponentBinding.IsValid())
				{
					ComponentBinding = InSequencer->CreateBinding(*PropertyOwner, CreateBindingParams);
				}

				if (ComponentBinding.IsValid())
				{
					CachedPropertyOwnerBindings.Add(FObjectKey(PropertyOwner), ComponentBinding);
					KnownMissingPropertyOwnerBindings.Remove(FObjectKey(PropertyOwner));
				}

				return ComponentBinding.IsValid();
			};

			if (bReplaceWithTransformTrack)
			{
				if (!EnsurePropertyOwnerBinding())
				{
					continue;
				}

				UClass* TrackClass = UMovieScene3DTransformTrack::StaticClass();
				UMovieSceneTrack* NewTrack = MovieScene->FindTrack(TrackClass, ComponentBinding);
				if (!NewTrack)
				{
					NewTrack = MovieScene->AddTrack(TrackClass, ComponentBinding);
					CreateDefaultTrackSection(NewTrack, PropertyOwner);
				}
				continue;
			}

			const bool bCanKeyProperty = InSequencer->CanKeyProperty(FCanKeyPropertyParams(PropertyOwner->GetClass(), *PropertyPath));
			if (!bCanKeyProperty)
			{
				continue;
			}

			UMovieScenePropertyTrack* ExistingPropertyTrack = FindPropertyTrackByPath(ComponentBinding, PropertyTrackSettings.PropertyPath);

			if (ExistingPropertyTrack)
			{
				TryDirectKeyNumericProperty(ExistingPropertyTrack, PropertyOwner, PropertyPath);
				continue;
			}

			if (!ComponentBinding.IsValid())
			{
				if (!EnsurePropertyOwnerBinding())
				{
					continue;
				}

				ExistingPropertyTrack = FindPropertyTrackByPath(ComponentBinding, PropertyTrackSettings.PropertyPath);
			}

			if (ExistingPropertyTrack)
			{
				TryDirectKeyNumericProperty(ExistingPropertyTrack, PropertyOwner, PropertyPath);
				continue;
			}

			if (!ComponentBinding.IsValid())
			{
				continue;
			}

			const FProperty* const LeafProperty = PropertyPath->IsValid() ? PropertyPath->GetLeafMostProperty().Property.Get() : nullptr;
			const UE::MovieScene::FPropertyDefinition* const PropertyDefinition = FindMatchingPropertyDefinition(LeafProperty);
			if (!ExistingPropertyTrack)
			{
				TSubclassOf<UMovieSceneTrack> PropertyTrackClass = ResolvePropertyTrackClass(LeafProperty, PropertyDefinition);
				if (PropertyTrackClass && PropertyTrackClass->IsChildOf(UMovieScenePropertyTrack::StaticClass()))
				{
					UMovieSceneTrack* const AddedTrack = MovieScene->AddTrack(PropertyTrackClass, ComponentBinding);
					if (UMovieScenePropertyTrack* const NewPropertyTrack = Cast<UMovieScenePropertyTrack>(AddedTrack))
					{
						if (LeafProperty)
						{
							NewPropertyTrack->SetPropertyNameAndPath(LeafProperty->GetFName(), PropertyTrackSettings.PropertyPath);
							if (!PropertyDefinition || !PropertyDefinition->TraitsInstance || !PropertyDefinition->TraitsInstance->InitializeTrackFromProperty(NewPropertyTrack, LeafProperty))
							{
								NewPropertyTrack->InitializeFromProperty(LeafProperty, PropertyDefinition);
							}
						}
						CreateDefaultTrackSection(NewPropertyTrack, PropertyOwner);
					}
				}
			}

			UMovieScenePropertyTrack* PropertyTrackToKey = ExistingPropertyTrack;
			if (!PropertyTrackToKey)
			{
				PropertyTrackToKey = FindPropertyTrackByPath(ComponentBinding, PropertyTrackSettings.PropertyPath);
			}

			const bool bKeyedDirectly = TryDirectKeyNumericProperty(PropertyTrackToKey, PropertyOwner, PropertyPath);
			if (bKeyedDirectly)
			{
				continue;
			}

			// key property
			FKeyPropertyParams KeyPropertyParams(TArrayBuilder<UObject*>().Add(PropertyOwner), *PropertyPath, ESequencerKeyMode::ManualKey);
			InSequencer->KeyProperty(KeyPropertyParams);
		}
	}

	// callback to set up default tracks via code
	ILevelSequenceModule& LevelSequenceModule = FModuleManager::LoadModuleChecked<ILevelSequenceModule>("LevelSequence");
	LevelSequenceModule.OnNewActorTrackAdded().Broadcast(Actor, Binding, InSequencer);
}

TArray<FMovieSceneBindingProxy> ULevelSequenceEditorSubsystem::AddActors(const TArray<AActor*>& InActors)
{
	TArray<FMovieSceneBindingProxy> BindingProxies;
	if (InActors.IsEmpty())
	{
		RaiseScriptingError(TEXT("Actor list is empty"));
		return BindingProxies;
	}

	TSharedPtr<ISequencer> Sequencer = GetActiveSequencer();
	if (Sequencer == nullptr)
	{
		return BindingProxies;
	}

	UMovieSceneSequence* Sequence = Sequencer->GetFocusedMovieSceneSequence();
	if (!Sequence)
	{
		return BindingProxies;
	}
	if (!GetScriptableMovieScene(Sequence, true, TEXT("focused level sequence")))
	{
		return BindingProxies;
	}

	TArray<TWeakObjectPtr<AActor> > Actors;
	for (AActor* Actor : InActors)
	{
		Actors.Add(Actor);
	}

	TArray<FGuid> Guids = FSequencerUtilities::AddActors(Sequencer.ToSharedRef(), Actors);
	
	for (const FGuid& Guid : Guids)
	{
		BindingProxies.Add(FMovieSceneBindingProxy(Guid, Sequence));
	}

	return BindingProxies;
}

FMovieSceneBindingProxy ULevelSequenceEditorSubsystem::AddSpawnableFromInstance(UMovieSceneSequence* Sequence, UObject* ObjectToSpawn)
{
	TSharedPtr<ISequencer> Sequencer = GetActiveSequencer();
	if (Sequencer == nullptr)
	{
		return FMovieSceneBindingProxy();
	}

	UMovieSceneSequence* FocusedSequence = Sequencer->GetFocusedMovieSceneSequence();
	if (!FocusedSequence)
	{
		return FMovieSceneBindingProxy();
	}

	if (FocusedSequence != Sequence)
	{
		UE_LOGF(LogLevelSequenceEditor, Error, "AddSpawnableFromInstance requires that the requested sequence %ls be open in the editor", *GetNameSafe(Sequence));
		return FMovieSceneBindingProxy();
	}
	if (!GetScriptableMovieScene(Sequence, true, TEXT("focused level sequence")))
	{
		return FMovieSceneBindingProxy();
	}
	if (!UMovieScene::IsCustomBindingClassAllowed(UMovieSceneSpawnableActorBinding::StaticClass()))
	{
		RaiseScriptingError(TEXT("AddSpawnableFromInstance failed: spawnable bindings are not allowed in this editor"));
		return FMovieSceneBindingProxy();
	}

	if (!ObjectToSpawn)
	{
		UE_LOGF(LogLevelSequenceEditor, Error, "AddSpawnableFromInstance requires a valid ObjectToSpawn");
		return FMovieSceneBindingProxy();
	}

	UE::Sequencer::FCreateBindingParams Params;
	Params.BindingNameOverride = ObjectToSpawn->GetName();
	Params.bSpawnable = true;

	FGuid Guid = FSequencerUtilities::CreateBinding(Sequencer.ToSharedRef(), *ObjectToSpawn, Params);
	FMovieSceneBindingProxy BindingProxy(Guid, Sequence);
	return BindingProxy;
}

FMovieSceneBindingProxy ULevelSequenceEditorSubsystem::AddSpawnableFromClass(UMovieSceneSequence* Sequence, UClass* ClassToSpawn)
{
	TSharedPtr<ISequencer> Sequencer = GetActiveSequencer();
	if (Sequencer == nullptr)
	{
		return FMovieSceneBindingProxy();
	}

	UMovieSceneSequence* FocusedSequence = Sequencer->GetFocusedMovieSceneSequence();
	if (!FocusedSequence)
	{
		return FMovieSceneBindingProxy();
	}

	if (FocusedSequence != Sequence)
	{
		UE_LOGF(LogLevelSequenceEditor, Error, "AddSpawnableFromClass requires that the requested sequence %ls be open in the editor", *GetNameSafe(Sequence));
		return FMovieSceneBindingProxy();
	}
	if (!GetScriptableMovieScene(Sequence, true, TEXT("focused level sequence")))
	{
		return FMovieSceneBindingProxy();
	}
	if (!UMovieScene::IsCustomBindingClassAllowed(UMovieSceneSpawnableActorBinding::StaticClass()))
	{
		RaiseScriptingError(TEXT("AddSpawnableFromClass failed: spawnable bindings are not allowed in this editor"));
		return FMovieSceneBindingProxy();
	}

	if (!ClassToSpawn)
	{
		UE_LOGF(LogLevelSequenceEditor, Error, "AddSpawnableFromClass requires a valid ClassToSpawn");
		return FMovieSceneBindingProxy();
	}

	UE::Sequencer::FCreateBindingParams Params;
	Params.BindingNameOverride = ClassToSpawn->GetName();
	Params.bSpawnable = true;

	FGuid Guid = FSequencerUtilities::CreateBinding(Sequencer.ToSharedRef(), *ClassToSpawn, Params);
	FMovieSceneBindingProxy BindingProxy(Guid, Sequence);
	return BindingProxy;
}

FMovieSceneBindingProxy ULevelSequenceEditorSubsystem::CreateCamera(bool bSpawnable, ACineCameraActor*& OutActor)
{
	OutActor = nullptr;
	if (bSpawnable && !UMovieScene::IsCustomBindingClassAllowed(UMovieSceneSpawnableActorBinding::StaticClass()))
	{
		RaiseScriptingError(TEXT("CreateCamera failed: spawnable bindings are not allowed in this editor"));
		return FMovieSceneBindingProxy();
	}

	TSharedPtr<ISequencer> Sequencer = GetActiveSequencer();
	if (Sequencer == nullptr)
	{
		return FMovieSceneBindingProxy();
	}

	UMovieSceneSequence* Sequence = Sequencer->GetFocusedMovieSceneSequence();
	if (!Sequence)
	{
		return FMovieSceneBindingProxy();
	}
	if (!GetScriptableMovieScene(Sequence, true, TEXT("focused level sequence")))
	{
		return FMovieSceneBindingProxy();
	}

	FGuid Guid = FSequencerUtilities::CreateCamera(Sequencer.ToSharedRef(), bSpawnable, OutActor);

	return FMovieSceneBindingProxy(Guid, Sequence);
}

FMovieSceneBindingProxy ULevelSequenceEditorSubsystem::CreateCameraBinding(bool bSpawnable)
{
	// One transaction covers the creation and the conversion below, so undo removes the camera in one step
	const FScopedTransaction Transaction(LOCTEXT("CreateCameraBinding", "Create Camera"));

	ACineCameraActor* CameraActor = nullptr;
	const FMovieSceneBindingProxy Binding = CreateCamera(bSpawnable, CameraActor);
	if (bSpawnable || !Binding.BindingID.IsValid() || !GetCustomBindingType(Binding))
	{
		return Binding;
	}

	// FSequencerUtilities::CreateCamera turns a non-spawnable camera into a Replaceable binding, whose actor exists only in the editor preview.
	// Convert it to a plain possessable so the camera is a level actor that renders in Movie Render Queue and PIE.
	// The binding GUID is kept, so the Camera Cut section created for the camera still resolves.
	const FMovieSceneBindingProxy Possessable = ConvertToPossessable(Binding);
	if (!Possessable.BindingID.IsValid())
	{
		RaiseScriptingError(TEXT("CreateCameraBinding failed: the camera binding could not be converted to a possessable"));
		return Possessable;
	}

	// CreateCamera piloted the viewport to the preview actor, which the conversion destroyed. Pilot the level camera instead, as the spawnable path does.
	if (const TSharedPtr<ISequencer> Sequencer = GetActiveSequencer())
	{
		for (const TWeakObjectPtr<> WeakObject : Sequencer->FindBoundObjects(Possessable.BindingID, Sequencer->GetFocusedTemplateID()))
		{
			if (ACineCameraActor* const LevelCamera = Cast<ACineCameraActor>(WeakObject.Get()))
			{
				MovieSceneToolHelpers::LockCameraActorToViewport(Sequencer, LevelCamera);
				break;
			}
		}
	}
	return Possessable;
}

namespace
{
	bool CanAccessCustomBinding(const FMovieSceneBindingProxy& Binding, UMovieSceneSequence* Sequence, bool bRequireWritable)
	{
		UMovieScene* MovieScene = GetScriptableMovieScene(Sequence, bRequireWritable, TEXT("focused level sequence"));
		if (!MovieScene)
		{
			return false;
		}
		if (Binding.Sequence.Get() != Sequence || !Binding.BindingID.IsValid() || !MovieScene->FindBinding(Binding.BindingID))
		{
			RaiseScriptingError(TEXT("The binding must belong to the focused level sequence"));
			return false;
		}
		return true;
	}

	/** Whether InBinding exists in a level sequence scripting may read, raising when it does not. InSubject names the binding in
	 * the error, such as "The binding at index 2", and InSequenceDescription names its level sequence. */
	static bool IsReadableBindingOrRaise(const FMovieSceneBindingProxy& InBinding, const TCHAR* const InSubject, const TCHAR* const InSequenceDescription)
	{
		const UMovieScene* BindingMovieScene = GetScriptableMovieScene(InBinding.Sequence.Get(), false, InSequenceDescription);
		if (!BindingMovieScene)
		{
			return false;
		}

		if (!InBinding.BindingID.IsValid() || !BindingMovieScene->FindBinding(InBinding.BindingID))
		{
			RaiseScriptingError(FString::Printf(TEXT("%s does not exist in its level sequence"), InSubject));
			return false;
		}

		return true;
	}

	/**
	 * Resolves InBinding to the objects it is bound to in InSequencer's focused sequence context and reports whether a
	 * scripting error was raised, since a binding bound to nothing also adds nothing to OutObjects. InSubject and
	 * InSequenceDescription name the binding in the errors. The binding ID conversions raise before returning an invalid ID,
	 * and a binding of another sequence requires a unique instance of that sequence in the root hierarchy.
	 */
	static bool TryResolveBoundObjects(const TSharedPtr<ISequencer>& InSequencer, const FMovieSceneBindingProxy& InBinding, const TCHAR* const InSubject, const TCHAR* const InSequenceDescription, TArray<UObject*>& OutObjects)
	{
		if (!IsReadableBindingOrRaise(InBinding, InSubject, InSequenceDescription))
		{
			return false;
		}

		UMovieSceneSequence* const Focused = InSequencer->GetFocusedMovieSceneSequence();
		const FMovieSceneObjectBindingID BindingID = InBinding.Sequence == Focused
			? UMovieSceneSequenceExtensions::GetBindingID(Focused, InBinding)
			: UMovieSceneSequenceExtensions::GetPortableBindingID(InSequencer->GetRootMovieSceneSequence(), Focused, InBinding);
		if (!BindingID.IsValid())
		{
			return false;
		}

		// Resolved through the Sequencer the binding was validated against, which is not the Level Sequence editor's when only a Cine Assembly is open
		for (const TWeakObjectPtr<>& WeakObject : BindingID.ResolveBoundObjects(InSequencer->GetFocusedTemplateID(), *InSequencer))
		{
			if (WeakObject.IsValid())
			{
				OutObjects.Add(WeakObject.Get());
			}
		}

		return true;
	}
}

TArray<UObject*> ULevelSequenceEditorSubsystem::GetBoundObjectsForBinding(const FMovieSceneBindingProxy& Binding)
{
	TSharedPtr<ISequencer> Sequencer = GetActiveSequencer();
	if (!Sequencer)
	{
		RaiseScriptingError(TEXT("A sequence must be open to resolve bindings"));
		return {};
	}

	TArray<UObject*> BoundObjects;
	TryResolveBoundObjects(Sequencer, Binding, TEXT("The binding"), TEXT("binding's level sequence"), BoundObjects);
	return BoundObjects;
}

TArray<FMovieSceneBindingProxy> ULevelSequenceEditorSubsystem::AddActorsByName(const TArray<FString>& ActorNames)
{
	TSharedPtr<ISequencer> Sequencer = GetActiveSequencer();
	if (!Sequencer)
	{
		RaiseScriptingError(TEXT("A sequence must be open to add actors"));
		return {};
	}
	UMovieScene* MovieScene = GetScriptableMovieScene(Sequencer->GetFocusedMovieSceneSequence(), true, TEXT("focused level sequence"));
	if (!MovieScene)
	{
		return {};
	}
	const UObject* PlaybackContext = Sequencer->GetPlaybackContext();
	UWorld* World = PlaybackContext ? PlaybackContext->GetWorld() : nullptr;
	if (!World)
	{
		RaiseScriptingError(TEXT("Sequencer has no playback world to find actors in"));
		return {};
	}
	TArray<AActor*> Actors;
	for (TActorIterator<AActor> Actor(World); Actor; ++Actor)
	{
		if (ActorNames.Contains(Actor->GetActorLabel()))
		{
			Actors.Add(*Actor);
		}
	}
	if (Actors.IsEmpty())
	{
		RaiseScriptingError(TEXT("No level actors match the supplied names"));
		return {};
	}
	return AddActors(Actors);
}

TArray<FMovieSceneBindingProxy> ULevelSequenceEditorSubsystem::ConvertToSpawnable(const FMovieSceneBindingProxy& ObjectBinding)
{
	TArray<FMovieSceneBindingProxy> SpawnableProxies;

	TSharedPtr<ISequencer> Sequencer = GetActiveSequencer();
	if (Sequencer == nullptr)
	{
		return SpawnableProxies;
	}

	UMovieSceneSequence* Sequence = Sequencer->GetFocusedMovieSceneSequence();
	if (!Sequence)
	{
		return SpawnableProxies;
	}
	if (!CanAccessCustomBinding(ObjectBinding, Sequence, true))
	{
		return SpawnableProxies;
	}

	// Converting hands a pre-made binding to the Sequencer, which skips the class filter applied when a binding type is chosen automatically
	if (!UMovieScene::IsCustomBindingClassAllowed(UMovieSceneSpawnableActorBinding::StaticClass()))
	{
		RaiseScriptingError(TEXT("ConvertToSpawnable failed: spawnable bindings are not allowed in this editor"));
		return SpawnableProxies;
	}

	FMovieScenePossessable* NewPossessable = nullptr;

	if (FMovieSceneBindingReferences* BindingReferences = Sequence->GetBindingReferences())
	{
		int32 NumBindings = BindingReferences->GetReferences(ObjectBinding.BindingID).Num();
		for (int32 BindingIndex = 0; BindingIndex < NumBindings; BindingIndex++)
		{
			NewPossessable = FSequencerUtilities::ConvertToCustomBinding(Sequencer.ToSharedRef(), ObjectBinding.BindingID, UMovieSceneSpawnableActorBinding::StaticClass(), BindingIndex);
		}
	}

	if (NewPossessable)
	{
		SpawnableProxies.Add(FMovieSceneBindingProxy(NewPossessable->GetGuid(), Sequence));
	}

	return SpawnableProxies;
}

FMovieSceneBindingProxy ULevelSequenceEditorSubsystem::ConvertToPossessable(const FMovieSceneBindingProxy& ObjectBinding)
{
	FMovieSceneBindingProxy PossessableProxy;

	TSharedPtr<ISequencer> Sequencer = GetActiveSequencer();
	if (Sequencer == nullptr)
	{
		return PossessableProxy;
	}

	UMovieSceneSequence* Sequence = Sequencer->GetFocusedMovieSceneSequence();
	if (!Sequence)
	{
		return PossessableProxy;
	}
	if (!CanAccessCustomBinding(ObjectBinding, Sequence, true))
	{
		return PossessableProxy;
	}

	FMovieScenePossessable* NewPossessable = nullptr;

	if (FMovieSceneBindingReferences* BindingReferences = Sequence->GetBindingReferences())
	{
		int32 NumBindings = BindingReferences->GetReferences(ObjectBinding.BindingID).Num();
		for (int32 BindingIndex = 0; BindingIndex < NumBindings; BindingIndex++)
		{
			NewPossessable = FSequencerUtilities::ConvertToPossessable(Sequencer.ToSharedRef(), ObjectBinding.BindingID, BindingIndex);
		}
	}

	if (NewPossessable)
	{
		PossessableProxy = FMovieSceneBindingProxy(NewPossessable->GetGuid(), Sequence);
	}

	return PossessableProxy;
}


FMovieSceneBindingProxy ULevelSequenceEditorSubsystem::ConvertToCustomBinding(const FMovieSceneBindingProxy& ObjectBinding, TSubclassOf<UMovieSceneCustomBinding> BindingType)
{
	TSharedPtr<ISequencer> Sequencer = GetActiveSequencer();
	if (Sequencer == nullptr)
	{
		RaiseScriptingError(TEXT("ConvertToCustomBinding failed: no level sequence is open in Sequencer"));
		return FMovieSceneBindingProxy();
	}

	UMovieSceneSequence* Sequence = Sequencer->GetFocusedMovieSceneSequence();
	if (!Sequence)
	{
		RaiseScriptingError(TEXT("ConvertToCustomBinding failed: Sequencer has no focused sequence"));
		return FMovieSceneBindingProxy();
	}
	if (!CanAccessCustomBinding(ObjectBinding, Sequence, true))
	{
		return FMovieSceneBindingProxy();
	}

	FMovieSceneBindingReferences* BindingReferences = Sequence->GetBindingReferences();
	if (!BindingReferences)
	{
		RaiseScriptingError(TEXT("ConvertToCustomBinding failed: the focused sequence does not support custom bindings"));
		return FMovieSceneBindingProxy();
	}

	// Converting hands a pre-made binding to the Sequencer, which skips the class filter applied when a binding type is chosen automatically
	if (!BindingType || !UMovieScene::IsCustomBindingClassAllowed(BindingType))
	{
		RaiseScriptingError(FString::Printf(TEXT("ConvertToCustomBinding failed: binding type %s is not allowed in this editor"), *GetNameSafe(BindingType.Get())));
		return FMovieSceneBindingProxy();
	}

	if (!FSequencerUtilities::CanConvertToCustomBinding(Sequencer.ToSharedRef(), ObjectBinding.BindingID, BindingType))
	{
		RaiseScriptingError(FString::Printf(TEXT("ConvertToCustomBinding failed: the binding cannot be converted to %s; it may already use that type or its bound object is not supported"), *BindingType->GetName()));
		return FMovieSceneBindingProxy();
	}

	FMovieScenePossessable* NewPossessable = nullptr;
	const int32 NumBindings = BindingReferences->GetReferences(ObjectBinding.BindingID).Num();
	for (int32 BindingIndex = 0; BindingIndex < NumBindings; BindingIndex++)
	{
		NewPossessable = FSequencerUtilities::ConvertToCustomBinding(Sequencer.ToSharedRef(), ObjectBinding.BindingID, BindingType, BindingIndex);
	}

	if (!NewPossessable)
	{
		RaiseScriptingError(FString::Printf(TEXT("ConvertToCustomBinding failed: converting the binding to %s produced no binding"), *BindingType->GetName()));
		return FMovieSceneBindingProxy();
	}

	return FMovieSceneBindingProxy(NewPossessable->GetGuid(), Sequence);
}

TArray<UMovieSceneCustomBinding*> ULevelSequenceEditorSubsystem::GetCustomBindingObjects(const FMovieSceneBindingProxy& ObjectBinding)
{
	TArray<UMovieSceneCustomBinding*> CustomBindings;
	TSharedPtr<ISequencer> Sequencer = GetActiveSequencer();
	if (Sequencer == nullptr)
	{
		return CustomBindings;
	}

	UMovieSceneSequence* Sequence = Sequencer->GetFocusedMovieSceneSequence();
	if (!Sequence)
	{
		return CustomBindings;
	}
	if (!CanAccessCustomBinding(ObjectBinding, Sequence, false))
	{
		return CustomBindings;
	}

	if (FMovieSceneBindingReferences* BindingReferences = Sequence->GetBindingReferences())
	{
		for (const FMovieSceneBindingReference& BindingReference : BindingReferences->GetReferences(ObjectBinding.BindingID))
		{
			if (BindingReference.CustomBinding)
			{
				CustomBindings.Add(BindingReference.CustomBinding);
			}
		}
	}

	return CustomBindings;
}

TArray<FMovieSceneBindingProxy> ULevelSequenceEditorSubsystem::GetCustomBindingsOfType(TSubclassOf<UMovieSceneCustomBinding> CustomBindingType)
{
	TArray<FMovieSceneBindingProxy> Bindings;
	TSharedPtr<ISequencer> Sequencer = GetActiveSequencer();
	if (Sequencer == nullptr)
	{
		return Bindings;
	}

	UMovieSceneSequence* Sequence = Sequencer->GetFocusedMovieSceneSequence();
	if (!Sequence)
	{
		return Bindings;
	}
	UMovieScene* MovieScene = GetScriptableMovieScene(Sequence, false, TEXT("focused level sequence"));
	if (!MovieScene)
	{
		return Bindings;
	}
	if (!CustomBindingType)
	{
		RaiseScriptingError(TEXT("A custom binding type is required"));
		return Bindings;
	}

	if (FMovieSceneBindingReferences* BindingReferences = Sequence->GetBindingReferences())
	{
		for (const FMovieSceneBindingReference& BindingReference : BindingReferences->GetAllReferences())
		{
			if (BindingReference.CustomBinding && BindingReference.CustomBinding->IsA(CustomBindingType))
			{
				Bindings.AddUnique(FMovieSceneBindingProxy(BindingReference.ID, Sequence));
			}
		}
	}

	return Bindings;
}

TSubclassOf<UMovieSceneCustomBinding> ULevelSequenceEditorSubsystem::GetCustomBindingType(const FMovieSceneBindingProxy& ObjectBinding)
{
	TSharedPtr<ISequencer> Sequencer = GetActiveSequencer();
	if (Sequencer == nullptr)
	{
		return nullptr;
	}

	UMovieSceneSequence* Sequence = Sequencer->GetFocusedMovieSceneSequence();
	if (!Sequence)
	{
		return nullptr;
	}
	if (!CanAccessCustomBinding(ObjectBinding, Sequence, false))
	{
		return nullptr;
	}

	if (FMovieSceneBindingReferences* BindingReferences = Sequence->GetBindingReferences())
	{
		if (UMovieSceneCustomBinding* CustomBinding = BindingReferences->GetCustomBinding(ObjectBinding.BindingID, 0))
		{
			return CustomBinding->GetClass();
		}
	}

	return nullptr;
}

namespace
{
	/** Raises every paste refusal, or a generic error when the paste failed without reporting one. */
	void RaisePasteErrors(const TArray<FNotificationInfo>& PasteErrors, const TCHAR* PastedKind)
	{
		if (PasteErrors.IsEmpty())
		{
			RaiseScriptingError(FString::Printf(TEXT("No %s were pasted. Check the destination and clipboard text."), PastedKind));
		}
		for (const FNotificationInfo& PasteError : PasteErrors)
		{
			RaiseScriptingError(PasteError.Text.Get().ToString());
		}
	}

	/** The focused movie scene of the open Sequencer; raises and returns null when there is none. */
	UMovieScene* GetFocusedMovieSceneOrRaise(const TSharedPtr<ISequencer>& Sequencer)
	{
		if (!Sequencer)
		{
			RaiseScriptingError(TEXT("No level sequence is open in Sequencer"));
			return nullptr;
		}
		const UMovieSceneSequence* FocusedSequence = Sequencer->GetFocusedMovieSceneSequence();
		UMovieScene* MovieScene = FocusedSequence ? FocusedSequence->GetMovieScene() : nullptr;
		if (!MovieScene)
		{
			RaiseScriptingError(TEXT("Sequencer has no focused movie scene"));
		}
		return MovieScene;
	}

	bool CanEditBinding(const FMovieSceneBindingProxy& Binding, const UMovieSceneSequence* Sequence, UMovieScene* MovieScene)
	{
		if (Binding.Sequence.Get() != Sequence || !Binding.BindingID.IsValid()
			|| !MovieScene->FindPossessable(Binding.BindingID))
		{
			RaiseScriptingError(TEXT("The actor binding must be a possessable in the focused level sequence"));
			return false;
		}
		return true;
	}

	bool CanEditActors(const TArray<AActor*>& Actors, TSharedRef<ISequencer> Sequencer)
	{
		const UObject* PlaybackContext = Sequencer->GetPlaybackContext();
		const UWorld* PlaybackWorld = IsValid(PlaybackContext) ? PlaybackContext->GetWorld() : nullptr;
		if (!IsValid(PlaybackWorld))
		{
			RaiseScriptingError(TEXT("A valid sequencer playback world is required"));
			return false;
		}
		for (const AActor* Actor : Actors)
		{
			if (!IsValid(Actor))
			{
				RaiseScriptingError(TEXT("All actors must be valid"));
				return false;
			}
			if (Actor->GetWorld() != PlaybackWorld)
			{
				RaiseScriptingError(TEXT("All actors must belong to the sequencer playback world"));
				return false;
			}
		}
		return true;
	}

	bool CanRemoveActorsFromBinding(const TArray<AActor*>& Actors, TSharedRef<ISequencer> Sequencer, const FGuid& BindingID)
	{
		if (Actors.IsEmpty())
		{
			RaiseScriptingError(TEXT("At least one actor to remove is required"));
			return false;
		}
		const TArrayView<TWeakObjectPtr<>> BoundObjects = Sequencer->FindObjectsInCurrentSequence(BindingID);
		for (const AActor* Actor : Actors)
		{
			const bool bIsBound = BoundObjects.ContainsByPredicate([Actor](const TWeakObjectPtr<>& BoundObject)
			{
				return BoundObject.Get() == Actor;
			});
			if (!bIsBound)
			{
				RaiseScriptingError(TEXT("All actors to remove must be bound to the target binding"));
				return false;
			}
		}
		return true;
	}
}

bool ULevelSequenceEditorSubsystem::ChangeActorTemplateClass(const FMovieSceneBindingProxy& ObjectBinding, TSubclassOf<AActor> ActorClass)
{
	TSharedPtr<ISequencer> Sequencer = GetActiveSequencer();
	if (Sequencer == nullptr)
	{
		return false;
	}

	UMovieSceneSequence* Sequence = Sequencer->GetFocusedMovieSceneSequence();
	if (!Sequence)
	{
		return false;
	}
	if (!CanAccessCustomBinding(ObjectBinding, Sequence, true))
	{
		return false;
	}
	if (!ActorClass)
	{
		RaiseScriptingError(TEXT("An actor template class is required"));
		return false;
	}

	if (!MovieSceneHelpers::SupportsObjectTemplate(Sequence, ObjectBinding.BindingID, Sequencer->GetSharedPlaybackState()))
	{
		return false;
	}

	UObject* PreviousTemplate = MovieSceneHelpers::GetObjectTemplate(
		Sequence, ObjectBinding.BindingID, Sequencer->GetSharedPlaybackState());

	TArray<FSequencerChangeBindingInfo> Bindings;
	Bindings.Add(FSequencerChangeBindingInfo(ObjectBinding.BindingID, 0));

	FSequencerUtilities::HandleTemplateActorClassPicked(ActorClass, Sequencer.ToSharedRef(), Bindings, nullptr);

	UObject* CurrentTemplate = MovieSceneHelpers::GetObjectTemplate(
		Sequence, ObjectBinding.BindingID, Sequencer->GetSharedPlaybackState());
	return CurrentTemplate && CurrentTemplate != PreviousTemplate && CurrentTemplate->IsA(ActorClass);
}

void ULevelSequenceEditorSubsystem::SaveDefaultSpawnableState(const FMovieSceneBindingProxy& ObjectBinding)
{
	TSharedPtr<ISequencer> Sequencer = GetActiveSequencer();
	if (Sequencer == nullptr)
	{
		return;
	}

	UMovieSceneSequence* Sequence = Sequencer->GetFocusedMovieSceneSequence();
	if (!Sequence)
	{
		return;
	}
	if (!CanAccessCustomBinding(ObjectBinding, Sequence, true))
	{
		return;
	}

	Sequencer->GetSpawnRegister().SaveDefaultSpawnableState(ObjectBinding.BindingID, 0, Sequencer->GetFocusedTemplateID(), Sequencer->GetSharedPlaybackState());
}

namespace
{
	bool ContainsFolder(UMovieScene* MovieScene, const UMovieSceneFolder* Target)
	{
		if (!IsValid(MovieScene) || !IsValid(Target) || Target->GetTypedOuter<UMovieScene>() != MovieScene)
		{
			return false;
		}
		TArray<const UMovieSceneFolder*> PendingFolders;
		for (const UMovieSceneFolder* RootFolder : MovieScene->GetRootFolders())
		{
			PendingFolders.Add(RootFolder);
		}
		TSet<const UMovieSceneFolder*> VisitedFolders;
		while (!PendingFolders.IsEmpty())
		{
			const UMovieSceneFolder* Folder = PendingFolders.Pop(EAllowShrinking::No);
			if (!IsValid(Folder) || VisitedFolders.Contains(Folder))
			{
				continue;
			}
			if (Folder == Target)
			{
				return true;
			}
			VisitedFolders.Add(Folder);
			for (const UMovieSceneFolder* ChildFolder : Folder->GetChildFolders())
			{
				PendingFolders.Add(ChildFolder);
			}
		}
		return false;
	}

	bool CanAccessClipboardObject(UObject* Object, bool bRequireWritable, UMovieScene*& OutMovieScene)
	{
		// A movie scene or sequence can itself be the clipboard object, for example a movie scene used as a
		// decoration container, so the object counts as its own owner.
		UMovieSceneSequence* Sequence = Cast<UMovieSceneSequence>(Object);
		if (!Sequence && IsValid(Object))
		{
			Sequence = Object->GetTypedOuter<UMovieSceneSequence>();
		}
		OutMovieScene = GetScriptableMovieScene(Sequence, bRequireWritable, TEXT("level sequence"));
		if (!OutMovieScene || !Sequence)
		{
			return false;
		}
		const UMovieScene* ObjectMovieScene = Cast<UMovieScene>(Object);
		if (!ObjectMovieScene)
		{
			ObjectMovieScene = Object == Sequence ? Sequence->GetMovieScene() : Object->GetTypedOuter<UMovieScene>();
		}
		if (ObjectMovieScene != OutMovieScene)
		{
			RaiseScriptingError(TEXT("The clipboard object must belong to its level sequence"));
			return false;
		}
		return true;
	}

	bool CanAccessClipboardTrack(UMovieSceneTrack* Track, bool bRequireWritable, UMovieScene*& OutMovieScene)
	{
		if (!CanAccessClipboardObject(Track, bRequireWritable, OutMovieScene))
		{
			return false;
		}
		FGuid BindingGuid;
		if (!OutMovieScene->ContainsTrack(*Track)
			&& OutMovieScene->GetCameraCutTrack() != Track
			&& !OutMovieScene->FindTrackBinding(*Track, BindingGuid))
		{
			RaiseScriptingError(TEXT("The track must belong to its level sequence"));
			return false;
		}
		return true;
	}

	bool CanPasteFoldersInto(const FMovieScenePasteFoldersParams& PasteFoldersParams)
	{
		if (!PasteFoldersParams.Sequence)
		{
			RaiseScriptingError(TEXT("A destination sequence is required"));
			return false;
		}
		UMovieScene* MovieScene = GetScriptableMovieScene(PasteFoldersParams.Sequence.Get(), true, TEXT("level sequence"));
		if (!MovieScene)
		{
			return false;
		}
		if (PasteFoldersParams.ParentFolder && !ContainsFolder(MovieScene, PasteFoldersParams.ParentFolder))
		{
			RaiseScriptingError(TEXT("The parent folder must belong to the destination level sequence"));
			return false;
		}
		return true;
	}

	bool CanPasteSectionsInto(const FMovieScenePasteSectionsParams& PasteSectionsParams)
	{
		bool bHasDestination = PasteSectionsParams.Tracks.ContainsByPredicate([](const UMovieSceneTrack* Track) { return Track != nullptr; });
		for (const FMovieScenePasteDecorationTarget& Target : PasteSectionsParams.DecorationTargets)
		{
			if (!Target.Container && !Target.PreferredDecoration)
			{
				RaiseScriptingError(TEXT("A decoration target requires a container or a decoration"));
				return false;
			}
			bHasDestination = true;
		}
		if (!bHasDestination)
		{
			RaiseScriptingError(TEXT("A destination track or decoration is required"));
			return false;
		}

		for (UMovieSceneTrack* Track : PasteSectionsParams.Tracks)
		{
			UMovieScene* MovieScene = nullptr;
			if (Track && !CanAccessClipboardTrack(Track, true, MovieScene))
			{
				return false;
			}
		}
		for (const FMovieScenePasteDecorationTarget& Target : PasteSectionsParams.DecorationTargets)
		{
			UMovieScene* ContainerMovieScene = nullptr;
			UMovieScene* DecorationMovieScene = nullptr;
			if (Target.Container && !CanAccessClipboardObject(Target.Container, true, ContainerMovieScene))
			{
				return false;
			}
			if (Target.PreferredDecoration && !CanAccessClipboardObject(Target.PreferredDecoration, true, DecorationMovieScene))
			{
				return false;
			}
			if (ContainerMovieScene && DecorationMovieScene && ContainerMovieScene != DecorationMovieScene)
			{
				RaiseScriptingError(TEXT("The decoration target must belong to its level sequence"));
				return false;
			}
		}
		return true;
	}

	bool CanPasteTracksInto(const FMovieScenePasteTracksParams& PasteTracksParams)
	{
		for (const FMovieSceneBindingProxy& Binding : PasteTracksParams.Bindings)
		{
			const UMovieSceneSequence* BindingSequence = Binding.Sequence.Get();
			const UMovieScene* BindingMovieScene = BindingSequence ? BindingSequence->GetMovieScene() : nullptr;
			if (!BindingMovieScene || !BindingMovieScene->FindBinding(Binding.BindingID))
			{
				RaiseScriptingError(TEXT("The destination binding must belong to its level sequence"));
				return false;
			}
		}
		if (!PasteTracksParams.Sequence && PasteTracksParams.Bindings.IsEmpty())
		{
			RaiseScriptingError(TEXT("A destination sequence or binding is required"));
			return false;
		}

		UMovieScene* DestinationMovieScene = nullptr;
		if (PasteTracksParams.Sequence)
		{
			DestinationMovieScene = GetScriptableMovieScene(PasteTracksParams.Sequence, true, TEXT("level sequence"));
			if (!DestinationMovieScene)
			{
				return false;
			}
		}
		for (const FMovieSceneBindingProxy& Binding : PasteTracksParams.Bindings)
		{
			if (!GetScriptableMovieScene(Binding.Sequence.Get(), true, TEXT("level sequence")))
			{
				return false;
			}
		}
		if (PasteTracksParams.ParentFolder && !ContainsFolder(DestinationMovieScene, PasteTracksParams.ParentFolder))
		{
			RaiseScriptingError(TEXT("The parent folder must belong to the destination level sequence"));
			return false;
		}
		for (UMovieSceneFolder* Folder : PasteTracksParams.Folders)
		{
			if (!ContainsFolder(DestinationMovieScene, Folder))
			{
				RaiseScriptingError(TEXT("All destination folders must belong to the destination level sequence"));
				return false;
			}
		}
		return true;
	}

	bool CanPasteBindingsInto(UMovieSceneSequence* FocusedSequence, const FMovieScenePasteBindingsParams& PasteBindingsParams)
	{
		UMovieScene* MovieScene = GetScriptableMovieScene(FocusedSequence, true, TEXT("level sequence"));
		if (!MovieScene)
		{
			return false;
		}
		for (const FMovieSceneBindingProxy& Binding : PasteBindingsParams.Bindings)
		{
			if (Binding.Sequence.Get() != FocusedSequence || !MovieScene->FindBinding(Binding.BindingID))
			{
				RaiseScriptingError(TEXT("All destination bindings must belong to the focused level sequence"));
				return false;
			}
		}
		if (PasteBindingsParams.ParentFolder && !ContainsFolder(MovieScene, PasteBindingsParams.ParentFolder))
		{
			RaiseScriptingError(TEXT("The parent folder must belong to the focused level sequence"));
			return false;
		}
		for (UMovieSceneFolder* Folder : PasteBindingsParams.Folders)
		{
			if (!ContainsFolder(MovieScene, Folder))
			{
				RaiseScriptingError(TEXT("All destination folders must belong to the focused level sequence"));
				return false;
			}
		}
		return true;
	}
}

void ULevelSequenceEditorSubsystem::CopyFolders(const TArray<UMovieSceneFolder*>& Folders, FString& ExportedText)
{
	FString DummyText;
	CopyFolders(Folders, ExportedText, DummyText, DummyText);
}

void ULevelSequenceEditorSubsystem::CopyFolders(const TArray<UMovieSceneFolder*>&Folders, FString &FoldersExportedText, FString &ObjectsExportedText, FString &TracksExportedText)
{
	TSharedPtr<ISequencer> Sequencer = GetActiveSequencer();
	UMovieScene* MovieScene = GetFocusedMovieSceneOrRaise(Sequencer);
	if (!MovieScene)
	{
		return;
	}
	for (const UMovieSceneFolder* Folder : Folders)
	{
		if (!ContainsFolder(MovieScene, Folder))
		{
			RaiseScriptingError(TEXT("All folders must belong to the focused level sequence"));
			return;
		}
	}
	if (!GetScriptableMovieScene(Sequencer->GetFocusedMovieSceneSequence(), false, TEXT("level sequence")))
	{
		return;
	}

	FSequencerUtilities::CopyFolders(Sequencer.ToSharedRef(), Folders, FoldersExportedText, TracksExportedText, ObjectsExportedText);

	FString ExportedText;
	ExportedText += ObjectsExportedText;
	ExportedText += TracksExportedText;
	ExportedText += FoldersExportedText;

	FPlatformApplicationMisc::ClipboardCopy(*ExportedText);
}

bool ULevelSequenceEditorSubsystem::PasteFolders(const FString& InTextToImport, FMovieScenePasteFoldersParams PasteFoldersParams, TArray<UMovieSceneFolder*>& OutFolders)
{
	if (!CanPasteFoldersInto(PasteFoldersParams))
	{
		return false;
	}

	FString TextToImport = InTextToImport;
	if (TextToImport.IsEmpty())
	{
		FPlatformApplicationMisc::ClipboardPaste(TextToImport);
	}

	TArray<FNotificationInfo> PasteErrors;
	if (!FSequencerUtilities::PasteFolders(TextToImport, PasteFoldersParams, OutFolders, PasteErrors))
	{
		RaisePasteErrors(PasteErrors, TEXT("folders"));
		return false;
	}

	return true;
}

void ULevelSequenceEditorSubsystem::CopySections(const TArray<UMovieSceneSection*>& Sections, FString& ExportedText)
{
	for (UMovieSceneSection* Section : Sections)
	{
		UMovieScene* MovieScene = nullptr;
		if (!CanAccessClipboardObject(Section, false, MovieScene))
		{
			return;
		}
	}

	FSequencerUtilities::CopySections(Sections, ExportedText);

	FPlatformApplicationMisc::ClipboardCopy(*ExportedText);
}

bool ULevelSequenceEditorSubsystem::PasteSections(const FString& InTextToImport, FMovieScenePasteSectionsParams PasteSectionsParams, TArray<UMovieSceneSection*>& OutSections)
{
	if (!CanPasteSectionsInto(PasteSectionsParams))
	{
		return false;
	}

	FString TextToImport = InTextToImport;
	if (TextToImport.IsEmpty())
	{
		FPlatformApplicationMisc::ClipboardPaste(TextToImport);
	}

	TArray<FNotificationInfo> PasteErrors;
	if (!FSequencerUtilities::PasteSections(TextToImport, PasteSectionsParams, OutSections, PasteErrors))
	{
		RaisePasteErrors(PasteErrors, TEXT("sections"));
		return false;
	}

	return true;
}

void ULevelSequenceEditorSubsystem::CopyTracks(const TArray<UMovieSceneTrack*>& Tracks, FString& ExportedText)
{
	for (UMovieSceneTrack* Track : Tracks)
	{
		UMovieScene* MovieScene = nullptr;
		if (!CanAccessClipboardTrack(Track, false, MovieScene))
		{
			return;
		}
	}

	TArray<UMovieSceneFolder*> Folders;
	FSequencerUtilities::CopyTracks(Tracks, Folders, ExportedText);
	FPlatformApplicationMisc::ClipboardCopy(*ExportedText);
}

bool ULevelSequenceEditorSubsystem::PasteTracks(const FString& InTextToImport, FMovieScenePasteTracksParams PasteTracksParams, TArray<UMovieSceneTrack*>& OutTracks)
{
	if (!CanPasteTracksInto(PasteTracksParams))
	{
		return false;
	}

	FString TextToImport = InTextToImport;
	if (TextToImport.IsEmpty())
	{
		FPlatformApplicationMisc::ClipboardPaste(TextToImport);
	}

	TArray<FNotificationInfo> PasteErrors;
	if (!FSequencerUtilities::PasteTracks(TextToImport, PasteTracksParams, OutTracks, PasteErrors))
	{
		RaisePasteErrors(PasteErrors, TEXT("tracks"));
		return false;
	}

	return true;
}

void ULevelSequenceEditorSubsystem::CopyBindings(const TArray<FMovieSceneBindingProxy>& Bindings, FString& ExportedText)
{
	TSharedPtr<ISequencer> Sequencer = GetActiveSequencer();
	const UMovieScene* MovieScene = GetFocusedMovieSceneOrRaise(Sequencer);
	if (!MovieScene)
	{
		return;
	}
	for (const FMovieSceneBindingProxy& Binding : Bindings)
	{
		if (Binding.Sequence.Get() != Sequencer->GetFocusedMovieSceneSequence() || !MovieScene->FindBinding(Binding.BindingID))
		{
			RaiseScriptingError(TEXT("All copied bindings must belong to the focused level sequence"));
			return;
		}
	}
	if (!GetScriptableMovieScene(Sequencer->GetFocusedMovieSceneSequence(), false, TEXT("level sequence")))
	{
		return;
	}

	TArray<UMovieSceneFolder*> Folders;
	FSequencerUtilities::CopyBindings(Sequencer.ToSharedRef(), Bindings, Folders, ExportedText);
	FPlatformApplicationMisc::ClipboardCopy(*ExportedText);
}

bool ULevelSequenceEditorSubsystem::PasteBindings(const FString& InTextToImport, FMovieScenePasteBindingsParams PasteBindingsParams, TArray<FMovieSceneBindingProxy>& OutObjectBindings)
{
	TSharedPtr<ISequencer> Sequencer = GetActiveSequencer();
	const UMovieScene* MovieScene = GetFocusedMovieSceneOrRaise(Sequencer);
	if (!MovieScene)
	{
		return false;
	}
	if (!CanPasteBindingsInto(Sequencer->GetFocusedMovieSceneSequence(), PasteBindingsParams))
	{
		return false;
	}

	FString TextToImport = InTextToImport;
	if (TextToImport.IsEmpty())
	{
		FPlatformApplicationMisc::ClipboardPaste(TextToImport);
	}

	TArray<FNotificationInfo> PasteErrors;
	if (!FSequencerUtilities::PasteBindings(TextToImport, Sequencer.ToSharedRef(), PasteBindingsParams, OutObjectBindings, PasteErrors))
	{
		RaisePasteErrors(PasteErrors, TEXT("bindings"));
		return false;
	}

	return true;
}

FString ULevelSequenceEditorSubsystem::CopyBindingsToText(const TArray<FMovieSceneBindingProxy>& Bindings)
{
	FString ExportedText;
	CopyBindings(Bindings, ExportedText);
	return ExportedText;
}

FString ULevelSequenceEditorSubsystem::CopyTracksToText(const TArray<UMovieSceneTrack*>& Tracks)
{
	FString ExportedText;
	CopyTracks(Tracks, ExportedText);
	return ExportedText;
}

FString ULevelSequenceEditorSubsystem::CopySectionsToText(const TArray<UMovieSceneSection*>& Sections)
{
	FString ExportedText;
	CopySections(Sections, ExportedText);
	return ExportedText;
}

FMovieSceneFolderClipboardText ULevelSequenceEditorSubsystem::CopyFoldersToText(const TArray<UMovieSceneFolder*>& Folders)
{
	FMovieSceneFolderClipboardText Result;
	CopyFolders(Folders, Result.FoldersExportedText, Result.ObjectsExportedText, Result.TracksExportedText);
	return Result;
}

TArray<FMovieSceneBindingProxy> ULevelSequenceEditorSubsystem::PasteBindingsFromText(const FString& TextToImport, FMovieScenePasteBindingsParams PasteBindingsParams)
{
	TArray<FMovieSceneBindingProxy> Result;
	if (!PasteBindings(TextToImport, PasteBindingsParams, Result))
	{
		return {};
	}
	return Result;
}

TArray<UMovieSceneTrack*> ULevelSequenceEditorSubsystem::PasteTracksFromText(const FString& TextToImport, FMovieScenePasteTracksParams PasteTracksParams)
{
	TArray<UMovieSceneTrack*> Result;
	if (!PasteTracks(TextToImport, PasteTracksParams, Result))
	{
		return {};
	}
	return Result;
}

TArray<UMovieSceneSection*> ULevelSequenceEditorSubsystem::PasteSectionsFromText(const FString& TextToImport, FMovieScenePasteSectionsParams PasteSectionsParams)
{
	TArray<UMovieSceneSection*> Result;
	if (!PasteSections(TextToImport, PasteSectionsParams, Result))
	{
		return {};
	}
	return Result;
}

TArray<UMovieSceneFolder*> ULevelSequenceEditorSubsystem::PasteFoldersFromText(const FString& TextToImport, FMovieScenePasteFoldersParams PasteFoldersParams)
{
	TArray<UMovieSceneFolder*> Result;
	if (!PasteFolders(TextToImport, PasteFoldersParams, Result))
	{
		return {};
	}
	return Result;
}

void ULevelSequenceEditorSubsystem::SnapSectionsToTimelineUsingSourceTimecode(const TArray<UMovieSceneSection*>& Sections)
{
	if (TSharedPtr<ISequencer> Sequencer = GetActiveSequencer())
	{
		FSequencerUtilities::SnapSectionsToTimelineUsingSourceTimecode(Sequencer.ToSharedRef(), Sections);
	}
	else
	{
		RaiseScriptingError(TEXT("No level sequence is open in Sequencer"));
	}
}

void ULevelSequenceEditorSubsystem::SyncSectionsUsingSourceTimecode(const TArray<UMovieSceneSection*>& Sections)
{
	if (TSharedPtr<ISequencer> Sequencer = GetActiveSequencer())
	{
		FSequencerUtilities::SyncSectionsUsingSourceTimecode(Sequencer.ToSharedRef(), Sections);
	}
	else
	{
		RaiseScriptingError(TEXT("No level sequence is open in Sequencer"));
	}
}

bool ULevelSequenceEditorSubsystem::BakeTransformWithSettings(const TArray<FMovieSceneBindingProxy>& ObjectBindings, const FBakingAnimationKeySettings& InSettings, const FMovieSceneScriptingParams& Params)
{
	TSharedPtr<ISequencer> Sequencer = GetActiveSequencer();
	if (Sequencer == nullptr)
	{
		return false;
	}

	FFrameRate TickResolution = Sequencer->GetFocusedTickResolution();
	FFrameRate DisplayRate = Sequencer->GetFocusedDisplayRate();

	FBakingAnimationKeySettings Settings = InSettings;

	if (Params.TimeUnit == EMovieSceneTimeUnit::DisplayRate)
	{
		Settings.StartFrame = ConvertFrameTime(Settings.StartFrame, DisplayRate, TickResolution).GetFrame();
		Settings.EndFrame = ConvertFrameTime(Settings.EndFrame, DisplayRate, TickResolution).GetFrame();
	}

	return FSequencerUtilities::BakeTransform(Sequencer.ToSharedRef(), ObjectBindings, Settings);
}

namespace
{
	/**
	 * The focused movie scene of an open Sequencer when scripting may edit its bindings. Raises and returns null
	 * when no sequence is open or the focused sequence is hidden or read-only.
	 */
	UMovieScene* GetEditableFocusedMovieScene(const TSharedPtr<ISequencer>& Sequencer)
	{
		if (!GetFocusedMovieSceneOrRaise(Sequencer))
		{
			return nullptr;
		}
		return GetScriptableMovieScene(Sequencer->GetFocusedMovieSceneSequence(), true, TEXT("focused level sequence"));
	}

	/**
	 * Whether a binding edit may proceed: the focused sequence may be edited and the binding is one of its
	 * possessables. FSequencerUtilities edits the movie scene of the binding's own sequence, so a binding of any
	 * other sequence is refused. Actor edits also need a binding that holds assigned actors: spawnable and other
	 * custom bindings are stored as possessables too, but they resolve their objects themselves.
	 */
	bool CanEditFocusedBinding(const TSharedPtr<ISequencer>& Sequencer, const FMovieSceneBindingProxy& Binding, bool bIsActorEdit)
	{
		UMovieScene* MovieScene = GetEditableFocusedMovieScene(Sequencer);
		if (!MovieScene || !CanEditBinding(Binding, Sequencer->GetFocusedMovieSceneSequence(), MovieScene))
		{
			return false;
		}
		const FMovieSceneBindingReferences* BindingReferences = Sequencer->GetFocusedMovieSceneSequence()->GetBindingReferences();
		if (bIsActorEdit && BindingReferences && BindingReferences->GetCustomBinding(Binding.BindingID, 0))
		{
			RaiseScriptingError(TEXT("Actors can only be added to or removed from a possessable binding"));
			return false;
		}
		return true;
	}
}

void ULevelSequenceEditorSubsystem::FixActorReferences()
{
	TSharedPtr<ISequencer> Sequencer = GetActiveSequencer();
	if (GetEditableFocusedMovieScene(Sequencer))
	{
		FSequencerUtilities::FixActorReferences(Sequencer.ToSharedRef());
	}
}

void ULevelSequenceEditorSubsystem::AddActorsToBinding(const TArray<AActor*>& Actors, const FMovieSceneBindingProxy& ObjectBinding)
{
	TSharedPtr<ISequencer> Sequencer = GetActiveSequencer();
	if (CanEditFocusedBinding(Sequencer, ObjectBinding, true) && CanEditActors(Actors, Sequencer.ToSharedRef()))
	{
		FSequencerUtilities::AddActorsToBinding(Sequencer.ToSharedRef(), Actors, ObjectBinding);
	}
}

void ULevelSequenceEditorSubsystem::ReplaceBindingWithActors(const TArray<AActor*>& Actors, const FMovieSceneBindingProxy& ObjectBinding)
{
	TSharedPtr<ISequencer> Sequencer = GetActiveSequencer();
	if (CanEditFocusedBinding(Sequencer, ObjectBinding, true) && CanEditActors(Actors, Sequencer.ToSharedRef()))
	{
		FSequencerUtilities::ReplaceBindingWithActors(Sequencer.ToSharedRef(), Actors, ObjectBinding);
	}
}

void ULevelSequenceEditorSubsystem::RemoveActorsFromBinding(const TArray<AActor*>& Actors, const FMovieSceneBindingProxy& ObjectBinding)
{
	TSharedPtr<ISequencer> Sequencer = GetActiveSequencer();
	if (CanEditFocusedBinding(Sequencer, ObjectBinding, true)
		&& CanEditActors(Actors, Sequencer.ToSharedRef())
		&& CanRemoveActorsFromBinding(Actors, Sequencer.ToSharedRef(), ObjectBinding.BindingID))
	{
		FSequencerUtilities::RemoveActorsFromBinding(Sequencer.ToSharedRef(), Actors, ObjectBinding);
	}
}

void ULevelSequenceEditorSubsystem::RemoveAllBindings(const FMovieSceneBindingProxy& ObjectBinding)
{
	TSharedPtr<ISequencer> Sequencer = GetActiveSequencer();
	if (CanEditFocusedBinding(Sequencer, ObjectBinding, false))
	{
		FSequencerUtilities::RemoveAllBindings(Sequencer.ToSharedRef(), ObjectBinding);
	}
}

void ULevelSequenceEditorSubsystem::RemoveInvalidBindings(const FMovieSceneBindingProxy& ObjectBinding)
{
	TSharedPtr<ISequencer> Sequencer = GetActiveSequencer();
	if (CanEditFocusedBinding(Sequencer, ObjectBinding, false))
	{
		FSequencerUtilities::RemoveInvalidBindings(Sequencer.ToSharedRef(), ObjectBinding);
	}
}

void ULevelSequenceEditorSubsystem::DiscardPreAnimatedState(const TArray<FMovieSceneBindingProxy>& Bindings)
{
	const TSharedPtr<ISequencer> Sequencer = GetActiveSequencer();
	if (!GetFocusedMovieSceneOrRaise(Sequencer))
	{
		return;
	}

	// Every binding is resolved before anything is discarded, so a raise leaves the state intact
	TArray<UObject*> BoundObjects;
	for (int32 Index = 0; Index < Bindings.Num(); ++Index)
	{
		const FString Subject = FString::Printf(TEXT("The binding at index %d"), Index);
		const FString SequenceDescription = FString::Printf(TEXT("level sequence of the binding at index %d"), Index);
		if (!TryResolveBoundObjects(Sequencer, Bindings[Index], *Subject, *SequenceDescription, BoundObjects))
		{
			return;
		}
	}

	for (UObject* const BoundObject : BoundObjects)
	{
		// Components and other sub-objects hold tokens of their own, which the outliner's Delete and Keep State discards as well
		TArray<UObject*> SubObjects;
		GetObjectsWithOuter(BoundObject, SubObjects);

		Sequencer->PreAnimatedState.DiscardAndRemoveEntityTokensForObject(*BoundObject);

		for (UObject* const SubObject : SubObjects)
		{
			if (SubObject)
			{
				Sequencer->PreAnimatedState.DiscardAndRemoveEntityTokensForObject(*SubObject);
			}
		}
	}
}

void ULevelSequenceEditorSubsystem::AddBindingPropertiesMenu(FMenuBuilder& MenuBuilder)
{
	const TSharedPtr<ISequencer> Sequencer = GetActiveSequencer();
	if (!Sequencer.IsValid())
	{
		return;
	}

	TArray<FGuid> ObjectBindings;
	Sequencer->GetSelectedObjects(ObjectBindings);
	if (ObjectBindings.IsEmpty())
	{
		return;
	}

	TSharedRef<SWidget> DetailsView = BuildBindingPropertiesDetailsWidget(Sequencer.ToSharedRef(), ObjectBindings[0]);
	MenuBuilder.AddMenuSeparator();
	MenuBuilder.AddWidget(DetailsView, FText::GetEmpty(), true);
}

void ULevelSequenceEditorSubsystem::AddBindingPropertiesSidebar(FMenuBuilder& MenuBuilder)
{
	AddBindingPropertiesMenu(MenuBuilder);
}

void ULevelSequenceEditorSubsystem::AddTrackRowMetadataMenu(FMenuBuilder& MenuBuilder)
{
	TSharedPtr<ISequencer> Sequencer = GetActiveSequencer();
	if (Sequencer == nullptr)
	{
		return;
	}


	UMovieSceneSequence* Sequence = Sequencer->GetFocusedMovieSceneSequence();
	if (!Sequence)
	{
		return;
	}

	TArray<TPair<UMovieSceneTrack*, int32>> SelectedTrackRows;

	Sequencer->GetSelectedTrackRows(SelectedTrackRows);

	if (SelectedTrackRows.IsEmpty())
	{
		return;
	}

	NotifyHook = FBindingPropertiesNotifyHook(Sequence);

	// Set up a details panel for the list of selected track row metadata
	FDetailsViewArgs DetailsViewArgs;
	{
		DetailsViewArgs.bAllowSearch = false;
		DetailsViewArgs.bCustomFilterAreaLocation = false;
		DetailsViewArgs.bCustomNameAreaLocation = false;
		DetailsViewArgs.bHideSelectionTip = true;
		DetailsViewArgs.bLockable = false;
		DetailsViewArgs.bSearchInitialKeyFocus = true;
		DetailsViewArgs.bUpdatesFromSelection = false;
		DetailsViewArgs.bShowOptions = false;
		DetailsViewArgs.bShowModifiedPropertiesOption = false;
		DetailsViewArgs.bShowScrollBar = false;
		DetailsViewArgs.bAllowMultipleTopLevelObjects = false;
		DetailsViewArgs.NotifyHook = &NotifyHook;
	}

	TSharedRef<IDetailsView> DetailsView = FModuleManager::GetModuleChecked<FPropertyEditorModule>("PropertyEditor").CreateDetailView(DetailsViewArgs);

	AddTrackRowMetadataCustomizations(DetailsView, Sequencer, Sequence);

	RefreshTrackRowMetadataDetails(&DetailsView.Get());
	DetailsView->OnFinishedChangingProperties().AddUObject(this, &ULevelSequenceEditorSubsystem::OnFinishedChangingTrackRowMetadata, DetailsView);

	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().OnMenuBeingDestroyed().AddUObject(this, &ULevelSequenceEditorSubsystem::OnTrackRowMetadataMenuBeingDestroyed, DetailsView);
	}
	MenuBuilder.AddWidget(DetailsView, FText::GetEmpty(), true);
}

void ULevelSequenceEditorSubsystem::FBindingPropertiesNotifyHook::NotifyPreChange(FProperty* PropertyAboutToChange)
{
	if (PropertyAboutToChange != nullptr)
	{
		GEditor->BeginTransaction(FText::Format(LOCTEXT("EditProperty", "Edit {0}"), PropertyAboutToChange->GetDisplayNameText()));

		ObjectToModify->Modify();
	}
}

void ULevelSequenceEditorSubsystem::FBindingPropertiesNotifyHook::NotifyPostChange(const FPropertyChangedEvent& PropertyChangedEvent, FProperty* PropertyThatChanged)
{
	GEditor->EndTransaction();
}

TSharedRef<SWidget> ULevelSequenceEditorSubsystem::BuildBindingPropertiesDetailsWidget(TSharedRef<ISequencer> Sequencer, FGuid ObjectBindingID)
{
	if (!ObjectBindingID.IsValid())
	{
		return SNullWidget::NullWidget;
	}

	UMovieSceneSequence* Sequence = Sequencer->GetFocusedMovieSceneSequence();
	if (!Sequence)
	{
		return SNullWidget::NullWidget;
	}

	FMovieSceneBindingReferences* BindingReferences = Sequence->GetBindingReferences();
	if (!BindingReferences)
	{
		return SNullWidget::NullWidget;
	}

	// Set up a details panel for the list of locators
	FDetailsViewArgs DetailsViewArgs;
	{
		DetailsViewArgs.bAllowSearch = false;
		DetailsViewArgs.bCustomFilterAreaLocation = true;
		DetailsViewArgs.bCustomNameAreaLocation = true;
		DetailsViewArgs.bHideSelectionTip = true;
		DetailsViewArgs.bLockable = false;
		DetailsViewArgs.bSearchInitialKeyFocus = true;
		DetailsViewArgs.bUpdatesFromSelection = false;
		DetailsViewArgs.bShowOptions = false;
		DetailsViewArgs.bShowModifiedPropertiesOption = false;
		DetailsViewArgs.bShowScrollBar = false;
		DetailsViewArgs.bAllowMultipleTopLevelObjects = false;

		NotifyHook = FBindingPropertiesNotifyHook(Sequence);
		DetailsViewArgs.NotifyHook = &NotifyHook;

		DetailsViewArgs.DefaultsOnlyVisibility = EEditDefaultsOnlyNodeVisibility::Automatic;
	}

	TSharedRef<IDetailsView> DetailsView = FModuleManager::GetModuleChecked<FPropertyEditorModule>("PropertyEditor").CreateDetailView(DetailsViewArgs);

	AddBindingDetailCustomizations(DetailsView, Sequencer, ObjectBindingID);

	RefreshBindingDetails(Sequencer, &DetailsView.Get(), ObjectBindingID);
	DetailsView->OnFinishedChangingProperties().AddUObject(this, &ULevelSequenceEditorSubsystem::OnFinishedChangingLocators, Sequencer.ToWeakPtr(), DetailsView, ObjectBindingID);

	return DetailsView;
}

void ULevelSequenceEditorSubsystem::OnFinishedChangingLocators(const FPropertyChangedEvent& PropertyChangedEvent, TWeakPtr<ISequencer> WeakSequencer, TSharedRef<IDetailsView> DetailsView, FGuid ObjectBindingID)
{
	const FScopedTransaction Transaction(LOCTEXT("ChangeBindingProperties", "Change Binding Properties"));

	TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer)
	{
		return;
	}

	UMovieSceneBindingPropertyInfoList* BindingPropertyInfoList = GetBindingPropertyInfoList(Sequencer.ToSharedRef(), ObjectBindingID);
	if (!BindingPropertyInfoList)
	{
		return;
	}

	UMovieSceneSequence* Sequence = Sequencer->GetFocusedMovieSceneSequence();
	if (!Sequence)
	{
		return;
	}

	UMovieScene* MovieScene = Sequence->GetMovieScene();
	if (!MovieScene)
	{
		return;
	}
	if (FMovieSceneBindingReferences* BindingReferences = Sequence->GetBindingReferences())
	{
		// A bit hacky, but saves a complicated detail customization. If the change we've just made is to add a new entry, ensure the new entry is initialized
		// to the same binding type as previous entries.
		TArrayView<const FMovieSceneBindingReference> PreviousReferences = BindingReferences->GetReferences(ObjectBindingID);
		if (PreviousReferences.Num() > 0 && PreviousReferences.Num() == BindingPropertyInfoList->Bindings.Num() - 1)
		{
			if (UMovieSceneCustomBinding* PreviousCustomBinding = BindingPropertyInfoList->Bindings[BindingPropertyInfoList->Bindings.Num() - 2].CustomBinding)
			{
				BindingPropertyInfoList->Bindings[BindingPropertyInfoList->Bindings.Num() - 1].CustomBinding = NewObject<UMovieSceneCustomBinding>(MovieScene, PreviousCustomBinding->GetClass());
			}
		}

		MovieScene->Modify();
		Sequence->Modify();
		// Clear the previous binding
		BindingReferences->RemoveBinding(ObjectBindingID);

		// Add the new updated bindings
		for (FMovieSceneBindingPropertyInfo& LocatorInfo : BindingPropertyInfoList->Bindings)
		{
			UMovieSceneCustomBinding* CopiedBinding = nullptr;
			if (LocatorInfo.CustomBinding)
			{
				CopiedBinding = Cast<UMovieSceneCustomBinding>(StaticDuplicateObject(LocatorInfo.CustomBinding, MovieScene));
			}
			BindingReferences->AddBinding(ObjectBindingID, MoveTemp(LocatorInfo.Locator), LocatorInfo.ResolveFlags, CopiedBinding);
			if (CopiedBinding)
			{
				CopiedBinding->OnBindingAddedOrChanged(*MovieScene);
			}
		}

		Sequencer->GetEvaluationState()->Invalidate(ObjectBindingID, Sequencer->GetFocusedTemplateID());

		// Update the object class and DisplayName
		TArrayView<TWeakObjectPtr<>> ObjectsInCurrentSequence = Sequencer->FindObjectsInCurrentSequence(ObjectBindingID);
		UClass* ObjectClass = nullptr;

		for (TWeakObjectPtr<> Ptr : ObjectsInCurrentSequence)
		{
			if (UObject* BoundObject = Ptr.Get())
			{
				if (ObjectClass == nullptr)
				{
					ObjectClass = BoundObject->GetClass();
				}
				else
				{
					ObjectClass = UClass::FindCommonBase(BoundObject->GetClass(), ObjectClass);
				}
			}
		}

		// Update label
		if (ObjectsInCurrentSequence.Num() > 0)
		{
			FMovieScenePossessable* Possessable = MovieScene->FindPossessable(ObjectBindingID);
			if (Possessable && ObjectClass != nullptr)
			{
				if (ObjectsInCurrentSequence.Num() > 1)
				{
					FString NewLabel = ObjectClass->GetName() + FString::Printf(TEXT(" (%d)"), ObjectsInCurrentSequence.Num());
					Possessable->SetName(NewLabel);
				}
				else if (AActor* Actor = Cast<AActor>(ObjectsInCurrentSequence[0].Get()))
				{
					Possessable->SetName(Actor->GetActorLabel());
				}
				else if (UActorComponent* ActorComponent = Cast<UActorComponent>(ObjectsInCurrentSequence[0].Get()))
				{
					Possessable->SetName(ActorComponent->GetName());
				}
				else
				{
					Possessable->SetName(ObjectClass->GetName());
				}

				Possessable->SetPossessedObjectClass(ObjectClass);
			}
		}

		Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemsChanged);

		// Destroy any previous spawnables- they'll get recreated on the force evaluate below
		for (int32 BindingIndex = 0; BindingIndex < BindingPropertyInfoList->Bindings.Num(); ++BindingIndex)
		{
			Sequencer->GetSpawnRegister().DestroySpawnedObject(ObjectBindingID, Sequencer->GetFocusedTemplateID(), Sequencer->GetSharedPlaybackState(), BindingIndex);
		}

		// Force evaluate the Sequencer after clearing the cache (which the above will do) so that any newly loaded actors will be loaded as part of the transaction
		Sequencer->ForceEvaluate();

		// Send the OnAddBinding message, which will add a Binding Lifetime Track if necessary
		Sequencer->OnAddBinding(ObjectBindingID, MovieScene);

		// Re-copy the locator info back into the struct details
		BindingPropertyInfoList->Bindings.Empty();
		Algo::Transform(BindingReferences->GetReferences(ObjectBindingID), BindingPropertyInfoList->Bindings, [this](const FMovieSceneBindingReference& Reference)
			{
				UMovieSceneCustomBinding* CopiedBinding = nullptr;
				if (Reference.CustomBinding)
				{
					CopiedBinding = Cast<UMovieSceneCustomBinding>(StaticDuplicateObject(Reference.CustomBinding, this));
				}

				return FMovieSceneBindingPropertyInfo{ Reference.Locator, Reference.ResolveFlags, CopiedBinding };
			});


		// Force the struct details view to refresh
		DetailsView->InvalidateCachedState();
	}
}

void ULevelSequenceEditorSubsystem::OnFinishedChangingTrackRowMetadata(const FPropertyChangedEvent& PropertyChangedEvent, TSharedRef<IDetailsView> DetailsView)
{
	const FScopedTransaction Transaction(LOCTEXT("ChangeTrackRowMetadata", "Change Track Row Metadata"));

	if (TrackRowMetadataHelperList.IsEmpty())
	{
		return;
	}

	TSharedPtr<ISequencer> Sequencer = GetActiveSequencer();
	if (Sequencer == nullptr)
	{
		return;
	}
	UMovieSceneSequence* Sequence = Sequencer->GetFocusedMovieSceneSequence();
	if (!Sequence)
	{
		return;
	}

	UMovieScene* MovieScene = Sequence->GetMovieScene();
	if (!MovieScene)
	{
		return;
	}

	MovieScene->Modify();
	Sequence->Modify();

	TArray<TPair<UMovieSceneTrack*, int32>> SelectedTrackRows;

	Sequencer->GetSelectedTrackRows(SelectedTrackRows);

	ensure(SelectedTrackRows.Num() == TrackRowMetadataHelperList.Num());
	
	// Copy over the new metadata, but duplicate any condition trees over to new ownership in the sequence
	for (int32 Index = 0; Index < TrackRowMetadataHelperList.Num(); ++Index)
	{
		UMovieSceneTrack* Track = SelectedTrackRows[Index].Key;
		UMovieSceneTrackRowMetadataHelper* Helper = TrackRowMetadataHelperList[Index];
		if (Track && Helper)
		{
			FMovieSceneTrackRowMetadata& Metadata = Track->FindOrAddTrackRowMetadata(SelectedTrackRows[Index].Value);
			Metadata = Helper->TrackRowMetadata;
			if (Helper->TrackRowMetadata.ConditionContainer.Condition)
			{
				Metadata.ConditionContainer.Condition = Cast<UMovieSceneCondition>(StaticDuplicateObject(Helper->TrackRowMetadata.ConditionContainer.Condition, MovieScene));
			}
		}
	}

	Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemsChanged);

	// Re-copy the metadata info back into the struct details
	RefreshTrackRowMetadataDetails(&DetailsView.Get());

	// Force the struct details view to refresh
	DetailsView->InvalidateCachedState();
}

void ULevelSequenceEditorSubsystem::GetRebindComponentNames(TArray<FName>& OutComponentNames)
{
	OutComponentNames.Empty();

	TSharedPtr<ISequencer> Sequencer = GetActiveSequencer();
	if (Sequencer == nullptr)
	{
		return;
	}

	UMovieSceneSequence* Sequence = Sequencer->GetFocusedMovieSceneSequence();
	if (!Sequence)
	{
		return;
	}

	UMovieScene* MovieScene = Sequence->GetMovieScene();
	if (!MovieScene)
	{
		return;
	}

	TArray<FGuid> ObjectBindings;
	Sequencer->GetSelectedObjects(ObjectBindings);
	if (ObjectBindings.Num() == 0)
	{
		return;
	}

	FGuid ComponentGuid = ObjectBindings[0];

	FMovieScenePossessable* ComponentPossessable = MovieScene->FindPossessable(ComponentGuid);

	FGuid ActorParentGuid = ComponentPossessable ? ComponentPossessable->GetParent() : FGuid();

	TArrayView<TWeakObjectPtr<>> ObjectsInCurrentSequence = Sequencer->FindObjectsInCurrentSequence(ActorParentGuid);

	const AActor* Actor = nullptr;
	for (TWeakObjectPtr<> Ptr : ObjectsInCurrentSequence)
	{
		Actor = Cast<AActor>(Ptr.Get());
		if (Actor)
		{
			break;
		}
	}

	if (!Actor)
	{
		return;
	}
		
	FClassViewerModule& ClassViewerModule = FModuleManager::LoadModuleChecked<FClassViewerModule>("ClassViewer");
	const TSharedPtr<IClassViewerFilter>& GlobalClassFilter = ClassViewerModule.GetGlobalClassViewerFilter();
	TSharedRef<FClassViewerFilterFuncs> ClassFilterFuncs = ClassViewerModule.CreateFilterFuncs();
	FClassViewerInitializationOptions ClassViewerOptions = {};

	for (UActorComponent* Component : Actor->GetComponents())
	{
		if (Component && ComponentPossessable && Component->GetName() != ComponentPossessable->GetName())
		{
			bool bValidComponent = !Component->IsVisualizationComponent();

			if (GlobalClassFilter.IsValid())
			{
				// Hack - forcibly allow USkeletalMeshComponentBudgeted until FORT-527888
				static const FName SkeletalMeshComponentBudgetedClassName(TEXT("SkeletalMeshComponentBudgeted"));
				if (Component->GetClass()->GetName() == SkeletalMeshComponentBudgetedClassName)
				{
					bValidComponent = true;
				}
				else
				{
					bValidComponent = GlobalClassFilter->IsClassAllowed(ClassViewerOptions, Component->GetClass(), ClassFilterFuncs);
				}
			}

			if (bValidComponent)
			{
				OutComponentNames.Add(Component->GetFName());
			}
		}
	}
	OutComponentNames.Sort(FNameFastLess());
}

void ULevelSequenceEditorSubsystem::RebindComponentMenu(FMenuBuilder& MenuBuilder)
{
	TArray<FName> ComponentNames;
	GetRebindComponentNames(ComponentNames);

	for (const FName& ComponentName : ComponentNames)
	{
		FText RebindComponentLabel = FText::FromName(ComponentName);
		MenuBuilder.AddMenuEntry(
			RebindComponentLabel, 
			FText(), 
			FSlateIcon(), 
			FUIAction(FExecuteAction::CreateLambda([this, ComponentName]() { RebindComponentInternal(ComponentName); } ) ) );
	}
}

void ULevelSequenceEditorSubsystem::RebindComponentInternal(const FName& ComponentName)
{
	TSharedPtr<ISequencer> Sequencer = GetActiveSequencer();
	if (Sequencer == nullptr)
	{
		return;
	}

	TArray<FGuid> ObjectBindings;
	Sequencer->GetSelectedObjects(ObjectBindings);
	if (ObjectBindings.Num() == 0)
	{
		return;
	}

	UMovieSceneSequence* FocusedSequence = Sequencer->GetFocusedMovieSceneSequence();
	UMovieScene* FocusedMovieScene = FocusedSequence ? FocusedSequence->GetMovieScene() : nullptr;
	if (!FocusedMovieScene)
	{
		return;
	}

	// The selection can hold actor and spawnable bindings alongside the components; only the components are rebound.
	TArray<FMovieSceneBindingProxy> BindingProxies;
	for (const FGuid& ObjectBinding : ObjectBindings)
	{
		const FMovieScenePossessable* Possessable = FocusedMovieScene->FindPossessable(ObjectBinding);
		const UClass* PossessedClass = Possessable ? Possessable->GetPossessedObjectClass() : nullptr;
		if (Possessable && Possessable->GetParent().IsValid() && PossessedClass && PossessedClass->IsChildOf(UActorComponent::StaticClass()))
		{
			BindingProxies.Add(FMovieSceneBindingProxy(ObjectBinding, FocusedSequence));
		}
	}

	if (!BindingProxies.IsEmpty())
	{
		RebindComponent(BindingProxies, ComponentName);
	}
}

void ULevelSequenceEditorSubsystem::RebindComponent(const TArray<FMovieSceneBindingProxy>& PossessableBindings, const FName& ComponentName)
{
	TSharedPtr<ISequencer> Sequencer = GetActiveSequencer();
	UMovieScene* MovieScene = GetEditableFocusedMovieScene(Sequencer);
	if (!MovieScene)
	{
		return;
	}
	UMovieSceneSequence* Sequence = Sequencer->GetFocusedMovieSceneSequence();

	if (ComponentName.IsNone())
	{
		RaiseScriptingError(TEXT("A component name is required"));
		return;
	}
	for (const FMovieSceneBindingProxy& Binding : PossessableBindings)
	{
		if (!CanEditBinding(Binding, Sequence, MovieScene))
		{
			return;
		}
		const FMovieScenePossessable* Possessable = MovieScene->FindPossessable(Binding.BindingID);
		const FGuid ParentID = Possessable->GetParent();
		if (!ParentID.IsValid() || !MovieScene->FindBinding(ParentID)
			|| !Possessable->GetPossessedObjectClass()
			|| !Possessable->GetPossessedObjectClass()->IsChildOf(UActorComponent::StaticClass()))
		{
			RaiseScriptingError(TEXT("All component bindings must have an actor parent"));
			return;
		}
	}

	FScopedTransaction RebindComponent(LOCTEXT("RebindComponent", "Rebind Component"));

	Sequence->Modify();
	MovieScene->Modify();

	bool bAnythingChanged = false;
	for (const FMovieSceneBindingProxy& PossessableBinding : PossessableBindings)
	{
		FMovieScenePossessable* ComponentPossessable = MovieScene->FindPossessable(PossessableBinding.BindingID);

		FGuid ActorParentGuid = ComponentPossessable ? ComponentPossessable->GetParent() : FGuid();

		TArrayView<TWeakObjectPtr<>> ObjectsInCurrentSequence = Sequencer->FindObjectsInCurrentSequence(ActorParentGuid);

		for (TWeakObjectPtr<> Ptr : ObjectsInCurrentSequence)
		{
			if (const AActor* Actor = Cast<AActor>(Ptr.Get()))
			{
				for (UActorComponent* Component : Actor->GetComponents())
				{
					if (Component->GetFName() == ComponentName)
					{
						FGuid ComponentBinding = Sequence->CreatePossessable(Component);
						
						if (PossessableBinding.BindingID.IsValid() && ComponentBinding.IsValid()
							&& ComponentBinding != PossessableBinding.BindingID)
						{
							MovieScene->MoveBindingContents(PossessableBinding.BindingID, ComponentBinding);

							bAnythingChanged = true;
						}
					}
				}
			}
		}
	}

	if (bAnythingChanged)
	{
		Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemsChanged);
	}
}

UMovieSceneBindingPropertyInfoList* ULevelSequenceEditorSubsystem::GetBindingPropertyInfoList(TSharedRef<ISequencer> Sequencer, FGuid ObjectBindingID)
{
	TObjectPtr<UMovieSceneBindingPropertyInfoList>* BindingPropertyInfoListPtr = BindingPropertyInfoLists.FindByPredicate([Sequencer, ObjectBindingID](const TObjectPtr<UMovieSceneBindingPropertyInfoList>& List)
		{
			return List->Sequencer == Sequencer && List->BindingGuid == ObjectBindingID;
		});
	if (BindingPropertyInfoListPtr)
	{
		return *BindingPropertyInfoListPtr;
	}

	return nullptr;
}

void ULevelSequenceEditorSubsystem::RefreshBindingDetails(IDetailsView* DetailsView, FGuid ObjectBindingID)
{
	if (TSharedPtr<ISequencer> Sequencer = GetActiveSequencer())
	{
		RefreshBindingDetails(Sequencer.ToSharedRef(), DetailsView, ObjectBindingID);
	}
}

void ULevelSequenceEditorSubsystem::RefreshBindingDetails(TSharedRef<ISequencer> Sequencer, IDetailsView* DetailsView, FGuid ObjectBindingID)
{
	if (DetailsView == nullptr)
	{
		return;
	}

	UMovieSceneSequence* Sequence = Sequencer->GetFocusedMovieSceneSequence();
	if (!Sequence)
	{
		return;
	}

	FMovieSceneBindingReferences* BindingReferences = Sequence->GetBindingReferences();
	if (!BindingReferences)
	{
		return;
	}

	UMovieSceneBindingPropertyInfoList* BindingPropertyInfoList = GetBindingPropertyInfoList(Sequencer, ObjectBindingID);
	if (!BindingPropertyInfoList)
	{
		BindingPropertyInfoList = NewObject<UMovieSceneBindingPropertyInfoList>(this);
		BindingPropertyInfoList->Sequencer = Sequencer;
		BindingPropertyInfoList->BindingGuid = ObjectBindingID;
		BindingPropertyInfoLists.Add(BindingPropertyInfoList);
	}

	BindingPropertyInfoList->Bindings.Empty();

	Algo::Transform(BindingReferences->GetReferences(ObjectBindingID), BindingPropertyInfoList->Bindings, [this](const FMovieSceneBindingReference& Reference)
		{
			UMovieSceneCustomBinding* CopiedBinding = nullptr;
			if (Reference.CustomBinding)
			{
				CopiedBinding = Cast<UMovieSceneCustomBinding>(StaticDuplicateObject(Reference.CustomBinding, this));
			}
			return FMovieSceneBindingPropertyInfo{ Reference.Locator, Reference.ResolveFlags, CopiedBinding };
		});

	DetailsView->SetObject(BindingPropertyInfoList, true);
}

void ULevelSequenceEditorSubsystem::RefreshTrackRowMetadataDetails(IDetailsView* DetailsView)
{
	if (DetailsView == nullptr)
	{
		return;
	}
	TSharedPtr<ISequencer> Sequencer = GetActiveSequencer();
	if (Sequencer == nullptr)
	{
		return;
	}

	UMovieSceneSequence* Sequence = Sequencer->GetFocusedMovieSceneSequence();
	if (!Sequence)
	{
		return;
	}


	TArray<TPair<UMovieSceneTrack*, int32>> SelectedTrackRows;

	Sequencer->GetSelectedTrackRows(SelectedTrackRows);

	TrackRowMetadataHelperList.Empty();

	// Copy over the metadata, but duplicate any condition trees over to new ownership
	for (int32 Index = 0; Index < SelectedTrackRows.Num(); ++Index)
	{
		UMovieSceneTrack* Track = SelectedTrackRows[Index].Key;
		UMovieSceneTrackRowMetadataHelper* Helper = TrackRowMetadataHelperList.Add_GetRef(NewObject<UMovieSceneTrackRowMetadataHelper>(this));
		if (Track && Helper)
		{
			Helper->OwnerTrack = Track;
			if (const FMovieSceneTrackRowMetadata* Metadata = Track->FindTrackRowMetadata(SelectedTrackRows[Index].Value))
			{
				Helper->TrackRowMetadata = *Metadata;
				if (Metadata->ConditionContainer.Condition)
				{
					Helper->TrackRowMetadata.ConditionContainer.Condition = Cast<UMovieSceneCondition>(StaticDuplicateObject(Metadata->ConditionContainer.Condition, this));
				}
			}
		}
	}
	TArray<TWeakObjectPtr<UObject>> WeakHelpers;
	Algo::Transform(TrackRowMetadataHelperList, WeakHelpers, [](TObjectPtr<UMovieSceneTrackRowMetadataHelper> HelperPtr) { return HelperPtr;});
	DetailsView->SetObjects(WeakHelpers, true);
}


void ULevelSequenceEditorSubsystem::AddChangeBindingTypeMenu(FMenuBuilder& MenuBuilder, TSharedRef<ISequencer> Sequencer, const TArray<FSequencerChangeBindingInfo>& BindingsToChange, bool bConvert, TFunction<void()> OnBindingChanged)
{
	using namespace UE::Sequencer;

	UMovieSceneSequence* Sequence = Sequencer->GetFocusedMovieSceneSequence();
	UMovieScene* MovieScene = Sequence ? Sequence->GetMovieScene() : nullptr;

	if (!MovieScene || BindingsToChange.IsEmpty())
	{
		return;
	}

	const TWeakPtr<ISequencer> WeakSequencer = Sequencer;

	if (BindingsToChange.Num() == 1)
	{
		// This is captured by-value into the submenu lambda to keep it alive while the menu is open
		TSharedPtr<FProxyObjectBindingIDPicker> ProxyPicker = MakeShared<FProxyObjectBindingIDPicker>(Sequencer, BindingsToChange[0].BindingID, [this, WeakSequencer, Sequence, BindingsToChange, OnBindingChanged](FMovieSceneObjectBindingID ID){

			if (TSharedPtr<ISequencer> SequencerPtr = WeakSequencer.Pin())
			{
				auto OnChanged = [Sequence, ID](FGuid BindingID, int32 BindingIndex)
				{
					if (FMovieSceneBindingReferences* BindingReferences = Sequence->GetBindingReferences())
					{
						BindingReferences->AddOrReplaceBinding(BindingID, FUniversalObjectLocator(), BindingIndex);
					}

					return Sequence->GetMovieScene()->FindPossessable(BindingID);
				};

				this->ChangeBindingTypes(
					SequencerPtr.ToSharedRef(),
					BindingsToChange,
					OnChanged,
					OnBindingChanged
				);
			}
		});

		MenuBuilder.AddSubMenu(
			LOCTEXT("ConvertToProxy", "Proxy Binding"),
			LOCTEXT("ConvertToProxyTooltip", "Convert selected binding(s) to a proxy binding that simply references a binding in another sequence"),
			FNewMenuDelegate::CreateLambda([ProxyPicker](FMenuBuilder& SubMenuBuilder) {
				ProxyPicker->GetPickerMenu(SubMenuBuilder);
			}),
			false,
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Sequencer.ProxyIconOverlay")
		);
	}

	// Can convert to possessable
	if (!bConvert || Algo::AllOf(BindingsToChange, [this, Sequencer, Sequence, MovieScene](const FSequencerChangeBindingInfo& BindingInfo) {
		return FSequencerUtilities::CanConvertToPossessable(Sequencer, BindingInfo.BindingID, BindingInfo.BindingIndex);
		}))
	{
		MenuBuilder.AddMenuEntry(
			LOCTEXT("ConvertToPossessable", "Possessable"),
			bConvert ? LOCTEXT("ConvertToPossessableTooltip", "Convert selected binding(s) to a possessable") : LOCTEXT("ChangeToPossessableTooltip", "Reset selected binding(s) to a new possessable"),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([this, WeakSequencer, Sequence, BindingsToChange, bConvert, OnBindingChanged]()
				{
					const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
					if (!Sequencer)
					{
						return;
					}

					const TSharedRef<ISequencer> SequencerRef = Sequencer.ToSharedRef();

					ChangeBindingTypes(SequencerRef, BindingsToChange, [SequencerRef, Sequence, bConvert](FGuid BindingID, int32 BindingIndex)
						{
							if (bConvert)
							{
								return FSequencerUtilities::ConvertToPossessable(SequencerRef, BindingID, BindingIndex);
							}
							else if (FMovieSceneBindingReferences* BindingReferences = Sequence->GetBindingReferences())
							{
								BindingReferences->AddOrReplaceBinding(BindingID, FUniversalObjectLocator(), BindingIndex);
								return Sequence->GetMovieScene()->FindPossessable(BindingID);
							}
							return (FMovieScenePossessable*)nullptr;
						},
						OnBindingChanged);

				})));
	}


	// Sort custom binding types by engine types vs. non-engine (custom user types)
	TArrayView<const TSubclassOf<UMovieSceneCustomBinding>> PrioritySortedCustomBindingTypes = Sequencer->GetSupportedCustomBindingTypes();
	TArray<const TSubclassOf<UMovieSceneCustomBinding>> EngineClasses;
	TArray<const TSubclassOf<UMovieSceneCustomBinding>> UserClasses;
	for (const TSubclassOf<UMovieSceneCustomBinding>& CustomBindingType : PrioritySortedCustomBindingTypes)
	{
		FString PackagePathName = CustomBindingType->GetPackage()->GetPathName();
		if (PackagePathName.StartsWith(TEXT("/Engine")) || PackagePathName.StartsWith(TEXT("/Script")))
		{
			EngineClasses.Add(CustomBindingType);
		}
		else
		{
			UserClasses.Add(CustomBindingType);
		}
	}

	// Show built-in classes first
	for (const TSubclassOf<UMovieSceneCustomBinding>& CustomBindingType : EngineClasses)
	{
		FString BindingTypePath = CustomBindingType->GetPathName();
		FString OtherPath = CustomBindingType->GetPackage()->GetPathName();

		// Can convert to custom bindings
		if (!bConvert || Algo::AllOf(BindingsToChange, [this, &Sequence, &MovieScene, CustomBindingType, Sequencer](const FSequencerChangeBindingInfo& BindingInfo)
			{
				return FSequencerUtilities::CanConvertToCustomBinding(Sequencer, BindingInfo.BindingID, CustomBindingType, BindingInfo.BindingIndex);
			}))
		{
			// Special case director blueprint bindings to show sub-menu for setting endpoints
			if (CustomBindingType == UMovieSceneSpawnableDirectorBlueprintBinding::StaticClass()
				|| CustomBindingType == UMovieSceneReplaceableDirectorBlueprintBinding::StaticClass())
			{
				// Option to use a director blueprint condition and create or quick bind to an endpoint
				MenuBuilder.AddSubMenu(
					FText::Format(LOCTEXT("ConvertToDirectorBlueprintBinding", "{0}..."), CustomBindingType->GetDefaultObject<UMovieSceneCustomBinding>()->GetBindingTypePrettyName()),
					bConvert ? FText::Format(LOCTEXT("ConvertToCustomBindingTooltip", "Convert selected binding to {0}"), CustomBindingType->GetDefaultObject<UMovieSceneCustomBinding>()->GetBindingTypePrettyName())
					: FText::Format(LOCTEXT("ChangeToCustomBindingTooltip", "Reset selected binding to a new {0}"), CustomBindingType->GetDefaultObject<UMovieSceneCustomBinding>()->GetBindingTypePrettyName()),
					FNewMenuDelegate::CreateLambda([this, WeakSequencer, BindingsToChange, bConvert, OnBindingChanged, CustomBindingType](FMenuBuilder& SubMenuBuilder)
					{
						if (TSharedPtr<ISequencer> PinnedSequencer = WeakSequencer.Pin())
						{
							FillDirectorBlueprintBindingSubMenu(SubMenuBuilder, PinnedSequencer.ToSharedRef(), BindingsToChange, bConvert, OnBindingChanged, CustomBindingType);
						}
					}),
					false,
					CustomBindingType->GetDefaultObject<UMovieSceneCustomBinding>()->GetBindingTrackCustomIconOverlay()
				);
			}
			else
			{
				MenuBuilder.AddMenuEntry(
					CustomBindingType->GetDefaultObject<UMovieSceneCustomBinding>()->GetBindingTypePrettyName(),
					bConvert ? FText::Format(LOCTEXT("ConvertToCustomBindingTooltip", "Convert selected binding to {0}"), CustomBindingType->GetDefaultObject<UMovieSceneCustomBinding>()->GetBindingTypePrettyName())
					: FText::Format(LOCTEXT("ChangeToCustomBindingTooltip", "Reset selected binding to a new {0}"), CustomBindingType->GetDefaultObject<UMovieSceneCustomBinding>()->GetBindingTypePrettyName()),
					CustomBindingType->GetDefaultObject<UMovieSceneCustomBinding>()->GetBindingTrackCustomIconOverlay(),
					FUIAction(FExecuteAction::CreateLambda([this, WeakSequencer, CustomBindingType, Sequence, bConvert, BindingsToChange, OnBindingChanged]()
						{
							const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
							if (!Sequencer)
							{
								return;
							}

							const TSharedRef<ISequencer> SequencerRef = Sequencer.ToSharedRef();
							ChangeBindingTypes(SequencerRef, BindingsToChange, [SequencerRef, Sequence, bConvert, CustomBindingType](FGuid BindingID, int32 BindingIndex)
								{
									if (bConvert)
									{
										return FSequencerUtilities::ConvertToCustomBinding(SequencerRef, BindingID, CustomBindingType, BindingIndex);
									}
									else if (FMovieSceneBindingReferences* BindingReferences = Sequence->GetBindingReferences())
									{
										BindingReferences->AddOrReplaceBinding(BindingID,
											NewObject<UMovieSceneCustomBinding>(Sequence->GetMovieScene(), CustomBindingType),
											BindingIndex);
										return Sequence->GetMovieScene()->FindPossessable(BindingID);
									}
									return (FMovieScenePossessable*)nullptr;
								},
								OnBindingChanged);
						})));
			}
		}
	}

	MenuBuilder.AddSeparator();

	// Custom classes
	MenuBuilder.AddSubMenu(
		LOCTEXT("CustomBindings", "Custom Bindings..."),
		LOCTEXT("CustomBindingsTooltip", "Choose or create a custom binding type"),
		FNewMenuDelegate::CreateLambda([this, WeakSequencer, BindingsToChange, bConvert, OnBindingChanged, UserClasses](FMenuBuilder& SubMenuBuilder)
		{
			if (TSharedPtr<ISequencer> PinnedSequencer = WeakSequencer.Pin())
			{
				FillBindingClassSubMenu(SubMenuBuilder, PinnedSequencer.ToSharedRef(), BindingsToChange, bConvert, OnBindingChanged, UserClasses);
			}
		}),
		false
	);

}

void ULevelSequenceEditorSubsystem::FillDirectorBlueprintBindingSubMenu(FMenuBuilder& MenuBuilder, TSharedRef<ISequencer> Sequencer, const TArray<FSequencerChangeBindingInfo>& BindingsToChange, bool bConvert, TFunction<void()> OnBindingChanged, const TSubclassOf<UMovieSceneCustomBinding>& CustomBindingType)
{
	UMovieSceneSequence* Sequence = Sequencer->GetFocusedMovieSceneSequence();
	UMovieScene* MovieScene = Sequence ? Sequence->GetMovieScene() : nullptr;
	const TWeakPtr<ISequencer> WeakSequencer = Sequencer;
	if (Sequence)
	{
		MenuBuilder.AddMenuEntry(
			LOCTEXT("CreateBindingEndpoint_Text", "Create New Binding Endpoint"),
			LOCTEXT("CreateBindingEndpoint_Tooltip", "Creates a new binding endpoint in this sequence's blueprint."),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Sequencer.CreateEventBinding"),
			FUIAction(
				FExecuteAction::CreateLambda([this, WeakSequencer, CustomBindingType, Sequence, bConvert, BindingsToChange, OnBindingChanged]()
					{
						const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
						if (!Sequencer)
						{
							return;
						}

						const TSharedRef<ISequencer> SequencerRef = Sequencer.ToSharedRef();

						if (Sequence)
						{
							// Change or convert the binding
							ChangeBindingTypes(SequencerRef, BindingsToChange, [SequencerRef, Sequence, bConvert, CustomBindingType](FGuid BindingID, int32 BindingIndex)
								{
									FMovieScenePossessable* NewPossessable = nullptr;
									if (FMovieSceneBindingReferences* BindingReferences = Sequence->GetBindingReferences())
									{
										if (bConvert)
										{
											NewPossessable = FSequencerUtilities::ConvertToCustomBinding(SequencerRef, BindingID, CustomBindingType, BindingIndex);
										}
										else
										{
											BindingReferences->AddOrReplaceBinding(BindingID,
												NewObject<UMovieSceneCustomBinding>(Sequence->GetMovieScene(), CustomBindingType),
												BindingIndex);
											NewPossessable = Sequence->GetMovieScene()->FindPossessable(BindingID);
										}

										UMovieSceneCustomBinding* NewCustomBinding = BindingReferences->GetCustomBinding(BindingID, BindingIndex);

										TArray<void*> RawData;
										if (UMovieSceneReplaceableDirectorBlueprintBinding* ReplaceableBinding = Cast<UMovieSceneReplaceableDirectorBlueprintBinding>(NewCustomBinding))
										{
											RawData.Add(&ReplaceableBinding->DynamicBinding);
										}
										else if (UMovieSceneSpawnableDirectorBlueprintBinding* SpawnableBinding = Cast<UMovieSceneSpawnableDirectorBlueprintBinding>(NewCustomBinding))
										{
											RawData.Add(&SpawnableBinding->DynamicBinding);
										}

										// Create temporary director blueprint binding customization for use in creating the endpoint
										TSharedRef<FMovieSceneDynamicBindingCustomization> BlueprintBindingCustomization = StaticCastSharedRef<FMovieSceneDynamicBindingCustomization>(FMovieSceneDynamicBindingCustomization::MakeInstance(Sequence->GetMovieScene(), BindingID, BindingIndex));
										BlueprintBindingCustomization->SetRawData(RawData);
										BlueprintBindingCustomization->CreateEndpoint();
									}

									return NewPossessable;
								},
								OnBindingChanged);
						}
					}
				)
			));

		MenuBuilder.AddSubMenu(
			LOCTEXT("CreateQuickBinding_Text", "Quick Bind"),
			LOCTEXT("CreateQuickBinding_Tooltip", "Shows a list of functions in this sequence's blueprint that can be used for bindings."),
			FNewMenuDelegate::CreateLambda([this, WeakSequencer, BindingsToChange, bConvert, OnBindingChanged, CustomBindingType](FMenuBuilder& SubMenuBuilder)
			{
				if (TSharedPtr<ISequencer> PinnedSequencer = WeakSequencer.Pin())
				{
					PopulateQuickBindSubMenu(SubMenuBuilder, PinnedSequencer.ToSharedRef(), BindingsToChange, bConvert, OnBindingChanged, CustomBindingType);
				}
			}),
			false /* bInOpenSubMenuOnClick */,
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Sequencer.CreateQuickBinding"),
			false /* bInShouldWindowAfterMenuSelection */
		);
	}
}

void ULevelSequenceEditorSubsystem::PopulateQuickBindSubMenu(FMenuBuilder& MenuBuilder, TSharedRef<ISequencer> Sequencer, const TArray<FSequencerChangeBindingInfo>& BindingsToChange, bool bConvert, TFunction<void()> OnBindingChanged, const TSubclassOf<UMovieSceneCustomBinding>& CustomBindingType)
{
	UMovieSceneSequence* Sequence = Sequencer->GetFocusedMovieSceneSequence();
	UMovieScene* MovieScene = Sequence ? Sequence->GetMovieScene() : nullptr;

	if (!MovieScene || BindingsToChange.IsEmpty())
	{
		return;
	}

	TSharedRef<FMovieSceneDynamicBindingCustomization> BlueprintBindingCustomization = StaticCastSharedRef<FMovieSceneDynamicBindingCustomization>(FMovieSceneDynamicBindingCustomization::MakeInstance(Sequence->GetMovieScene(), BindingsToChange[0].BindingID, BindingsToChange[0].BindingIndex));

	const TWeakPtr<ISequencer> WeakSequencer = Sequencer;

	BlueprintBindingCustomization->PopulateQuickBindSubMenu(MenuBuilder,
		Sequence,
		FOnQuickBindActionSelected::CreateLambda([this, WeakSequencer, BindingsToChange, Sequence, bConvert, OnBindingChanged, CustomBindingType]
		(
			const TArray<TSharedPtr<FEdGraphSchemaAction>>& SelectedAction,
			ESelectInfo::Type InSelectionType,
			UBlueprint* Blueprint,
			FMovieSceneDirectorBlueprintEndpointDefinition EndpointDefinition
			)
			{
				const TSharedPtr<ISequencer> PinnedSequencer = WeakSequencer.Pin();
				if (!PinnedSequencer)
				{
					return;
				}

				if (!SelectedAction.IsEmpty())
				{
					const TSharedRef<ISequencer> SequencerRef = PinnedSequencer.ToSharedRef();
					// Change or convert the binding
					ChangeBindingTypes(SequencerRef, BindingsToChange, [SequencerRef, Sequence, bConvert, OnBindingChanged, CustomBindingType, &SelectedAction, InSelectionType, Blueprint, EndpointDefinition](FGuid BindingID, int32 BindingIndex)
						{
							FMovieScenePossessable* NewPossessable = nullptr;
							if (FMovieSceneBindingReferences* BindingReferences = Sequence->GetBindingReferences())
							{
								if (bConvert)
								{
									NewPossessable = FSequencerUtilities::ConvertToCustomBinding(SequencerRef, BindingID, CustomBindingType, BindingIndex);
								}
								else
								{
									BindingReferences->AddOrReplaceBinding(BindingID,
										NewObject<UMovieSceneCustomBinding>(Sequence->GetMovieScene(), CustomBindingType),
										BindingIndex);
									NewPossessable = Sequence->GetMovieScene()->FindPossessable(BindingID);
								}

								UMovieSceneCustomBinding* NewCustomBinding = BindingReferences->GetCustomBinding(BindingID, BindingIndex);

								TArray<void*> RawData;
								if (UMovieSceneReplaceableDirectorBlueprintBinding* ReplaceableBinding = Cast<UMovieSceneReplaceableDirectorBlueprintBinding>(NewCustomBinding))
								{
									RawData.Add(&ReplaceableBinding->DynamicBinding);
								}
								else if (UMovieSceneSpawnableDirectorBlueprintBinding* SpawnableBinding = Cast<UMovieSceneSpawnableDirectorBlueprintBinding>(NewCustomBinding))
								{
									RawData.Add(&SpawnableBinding->DynamicBinding);
								}

								// Create temporary director blueprint binding customization for use in creating the endpoint
								TSharedRef<FMovieSceneDynamicBindingCustomization> BlueprintBindingCustomization = StaticCastSharedRef<FMovieSceneDynamicBindingCustomization>(FMovieSceneDynamicBindingCustomization::MakeInstance(Sequence->GetMovieScene(), BindingID, BindingIndex));
								BlueprintBindingCustomization->SetRawData(RawData);
								BlueprintBindingCustomization->HandleQuickBindActionSelected(SelectedAction, InSelectionType, Blueprint, EndpointDefinition);

							}
							return NewPossessable;
						},
						OnBindingChanged);
				}
			}));
}

void ULevelSequenceEditorSubsystem::FillBindingClassSubMenu(FMenuBuilder& MenuBuilder, TSharedRef<ISequencer> Sequencer, const TArray<FSequencerChangeBindingInfo>& BindingsToChange, bool bConvert, TFunction<void()> OnBindingsChanged, const TArray<const TSubclassOf<UMovieSceneCustomBinding>>& UserCustomBindingTypes)
{
	UMovieSceneSequence* Sequence = Sequencer->GetFocusedMovieSceneSequence();
	UMovieScene* MovieScene = Sequence ? Sequence->GetMovieScene() : nullptr;

	if (!MovieScene || BindingsToChange.IsEmpty())
	{
		return;
	}

	const TWeakPtr<ISequencer> WeakSequencer = Sequencer;

	// If we allow creating binding classes from this replaceable actor binding...
	if (MovieScene->IsCustomBindingClassAllowed(UMovieSceneReplaceableActorBinding_BPBase::StaticClass()))
	{
		// Create a new custom binding Class
		MenuBuilder.AddMenuEntry(
			LOCTEXT("CreateNewCustomBindingClass", "Create new Replaceable Binding Class"),
			LOCTEXT("CreateNewCustomBindingClassTooltip", "Creates a new replaceable binding blueprint class"),
			UMovieSceneReplaceableActorBinding_BPBase::StaticClass()->GetDefaultObject<UMovieSceneReplaceableActorBinding_BPBase>()->GetBindingTrackCustomIconOverlay(),
			FUIAction(FExecuteAction::CreateLambda([this, WeakSequencer, Sequence, bConvert, BindingsToChange, OnBindingsChanged]()
				{
					const TSharedPtr<ISequencer> PinnedSequencer = WeakSequencer.Pin();
					if (!PinnedSequencer)
					{
						return;
					}
					const TSharedRef<ISequencer> SequencerRef = PinnedSequencer.ToSharedRef();

					FAssetToolsModule& AssetToolsModule = FModuleManager::GetModuleChecked<FAssetToolsModule>("AssetTools");

					FString NewBindingPath = Sequence->GetPathName();
					FString NewBindingName = Sequence->GetName() + TEXT("_BindingType");
					AssetToolsModule.Get().CreateUniqueAssetName(NewBindingPath + TEXT("/") + NewBindingName, TEXT(""), NewBindingPath, NewBindingName);

					UBlueprint* Blueprint = FKismetEditorUtilities::CreateBlueprintFromClass(LOCTEXT("CreateNewBindingClass", "Create New Replaceable Binding Class"), UMovieSceneReplaceableActorBinding_BPBase::StaticClass(), NewBindingName);

					if (Blueprint != NULL && Blueprint->GeneratedClass)
					{
						GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(Blueprint);

						// Implement the ResolveRuntimeBindingInternal function

						UFunction* OverrideFunc = FindUField<UFunction>(UMovieSceneReplaceableActorBinding_BPBase::StaticClass(), GET_FUNCTION_NAME_CHECKED(UMovieSceneReplaceableActorBinding_BPBase, BP_ResolveRuntimeBinding));
						check(OverrideFunc);
						Blueprint->Modify();
						// Implement the function graph
						UEdGraph* const NewGraph = FBlueprintEditorUtils::CreateNewGraph(Blueprint, TEXT("BP_ResolveRuntimeBinding"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
						FBlueprintEditorUtils::AddFunctionGraph(Blueprint, NewGraph, /*bIsUserCreated=*/ false, UMovieSceneReplaceableActorBinding_BPBase::StaticClass());
						NewGraph->Modify();
						FKismetEditorUtilities::CompileBlueprint(Blueprint);

						// Change or convert the binding
						ChangeBindingTypes(SequencerRef, BindingsToChange, [Blueprint, SequencerRef, Sequence, bConvert, OnBindingsChanged](FGuid BindingID, int32 BindingIndex)
							{
								FMovieScenePossessable* NewPossessable = nullptr;
								if (FMovieSceneBindingReferences* BindingReferences = Sequence->GetBindingReferences())
								{
									if (bConvert)
									{
										NewPossessable = FSequencerUtilities::ConvertToCustomBinding(SequencerRef, BindingID, TSubclassOf<UMovieSceneCustomBinding>(Blueprint->GeneratedClass), BindingIndex);
									}
									else
									{
										BindingReferences->AddOrReplaceBinding(BindingID,
											NewObject<UMovieSceneCustomBinding>(Sequence->GetMovieScene(), Blueprint->GeneratedClass),
											BindingIndex);
										NewPossessable = Sequence->GetMovieScene()->FindPossessable(BindingID);
									}
								}
								return NewPossessable;
							},
							OnBindingsChanged);


						FKismetEditorUtilities::BringKismetToFocusAttentionOnObject(NewGraph);
						SequencerRef->RefreshSupportedCustomBindingTypes();
					}
				}
		)));

		class FUserCustomBindingFilter : public IClassViewerFilter
		{
		public:

			TArray<const TSubclassOf<UMovieSceneCustomBinding>> UserCustomBindingTypes;

			virtual bool IsClassAllowed(const FClassViewerInitializationOptions& InInitOptions, const UClass* InClass, TSharedRef< FClassViewerFilterFuncs > InFilterFuncs) override
			{
				return UserCustomBindingTypes.Contains(InClass);
			}

			virtual bool IsUnloadedClassAllowed(const FClassViewerInitializationOptions& InInitOptions, const TSharedRef< const IUnloadedBlueprintData > InBlueprint, TSharedRef< FClassViewerFilterFuncs > InFilterFuncs) override
			{
				return InBlueprint->GetNativeParent() && InBlueprint->GetNativeParent()->IsChildOf(UMovieSceneReplaceableActorBinding_BPBase::StaticClass());
			}
		};

		MenuBuilder.BeginSection(TEXT("ChooseCustomBindingClass"), LOCTEXT("ChooseCustomBindingClass", "Choose Custom Binding Class"));
		{
			TSharedPtr<FUserCustomBindingFilter> BindingClassFilter = MakeShared<FUserCustomBindingFilter>();
			BindingClassFilter->UserCustomBindingTypes = UserCustomBindingTypes;

			FClassViewerInitializationOptions Options;
			Options.bShowBackgroundBorder = false;
			Options.bShowUnloadedBlueprints = true;
			Options.NameTypeToDisplay = EClassViewerNameTypeToDisplay::DisplayName;

			Options.ClassFilters.Add(BindingClassFilter.ToSharedRef());

			MenuBuilder.AddWidget(FModuleManager::LoadModuleChecked<FClassViewerModule>("ClassViewer").CreateClassViewer(Options,
				FOnClassPicked::CreateLambda([this, WeakSequencer, Sequence, bConvert, BindingsToChange, OnBindingsChanged](UClass* Class)
					{
						const TSharedPtr<ISequencer> PinnedSequencer = WeakSequencer.Pin();
						if (!PinnedSequencer)
						{
							return;
						}
						const TSharedRef<ISequencer> SequencerRef = PinnedSequencer.ToSharedRef();

						// Change or convert the binding
						ChangeBindingTypes(SequencerRef, BindingsToChange, [SequencerRef, Sequence, Class, bConvert, OnBindingsChanged](FGuid BindingID, int32 BindingIndex)
							{
								FMovieScenePossessable* NewPossessable = nullptr;
								if (FMovieSceneBindingReferences* BindingReferences = Sequence->GetBindingReferences())
								{
									if (bConvert)
									{
										NewPossessable = FSequencerUtilities::ConvertToCustomBinding(SequencerRef, BindingID, TSubclassOf<UMovieSceneCustomBinding>(Class), BindingIndex);
									}
									else
									{
										BindingReferences->AddOrReplaceBinding(BindingID,
											NewObject<UMovieSceneCustomBinding>(Sequence->GetMovieScene(), Class),
											BindingIndex);
										NewPossessable = Sequence->GetMovieScene()->FindPossessable(BindingID);
									}
								}
								return NewPossessable;
							},
							OnBindingsChanged);
						FSlateApplication::Get().DismissAllMenus();
					})), FText::GetEmpty(), true);
		}
		MenuBuilder.EndSection();
	}
}

void ULevelSequenceEditorSubsystem::ChangeBindingTypes(const TSharedRef<ISequencer>& InSequencer
	, const TArray<FSequencerChangeBindingInfo>& InBindingsToChange
	, TFunction<FMovieScenePossessable* (FGuid, int32)> InDoChangeType
	, TFunction<void()> InOnBindingChanged)
{
	using namespace UE::Sequencer;

	UMovieSceneSequence* const Sequence = InSequencer->GetFocusedMovieSceneSequence();
	if (!IsValid(Sequence))
	{
		return;
	}

	UMovieScene* const MovieScene = Sequence->GetMovieScene();
	if (!IsValid(MovieScene))
	{
		return;
	}

	if (InBindingsToChange.Num() == 0)
	{
		return;
	}

	if (MovieScene->IsReadOnly())
	{
		FSequencerUtilities::ShowReadOnlyError();
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("ConvertSelectedNodes", "Convert Selected Nodes Binding Type"));
	MovieScene->Modify();

	FScopedSlowTask SlowTask(InBindingsToChange.Num(), LOCTEXT("ConvertProgress", "Converting Selected Nodes Binding Type"));
	SlowTask.MakeDialog(true);

	TArray<AActor*> PossessedActors;
	for (const FSequencerChangeBindingInfo& BindingInfo : InBindingsToChange)
	{
		SlowTask.EnterProgressFrame();

		if (FMovieScenePossessable* Possessable = InDoChangeType(BindingInfo.BindingID, BindingInfo.BindingIndex))
		{
			InSequencer->ForceEvaluate();

			for (TWeakObjectPtr<> WeakObject : InSequencer->FindBoundObjects(Possessable->GetGuid(), InSequencer->GetFocusedTemplateID()))
			{
				if (AActor* PossessedActor = Cast<AActor>(WeakObject.Get()))
				{
					PossessedActors.Add(PossessedActor);
				}
			}

			if (GWarn->ReceivedUserCancel())
			{
				break;
			}
		}
	}

	if (PossessedActors.Num())
	{
		const bool bNotifySelectionChanged = true;
		const bool bDeselectBSP = true;
		const bool bWarnAboutTooManyActors = false;
		const bool bSelectEvenIfHidden = false;

		GEditor->GetSelectedActors()->Modify();
		GEditor->GetSelectedActors()->BeginBatchSelectOperation();
		GEditor->SelectNone(bNotifySelectionChanged, bDeselectBSP, bWarnAboutTooManyActors);
		for (auto PossessedActor : PossessedActors)
		{
			GEditor->SelectActor(PossessedActor, true, bNotifySelectionChanged, bSelectEvenIfHidden);
		}
		GEditor->GetSelectedActors()->EndBatchSelectOperation();
		GEditor->NoteSelectionChange();

		InSequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemsChanged);
	}

	if (InOnBindingChanged != nullptr)
	{
		InOnBindingChanged();
	}
}

void ULevelSequenceEditorSubsystem::RefreshThumbnails(const TArray<UMovieSceneSection*>& Sections)
{
	using namespace UE::MovieScene;
	using namespace UE::Sequencer;

	const TSharedPtr<ISequencer> Sequencer = GetActiveSequencer();
	if (!Sequencer.IsValid())
	{
		RaiseScriptingError(TEXT("No level sequence is open in Sequencer"));
		return;
	}

	const FMovieSceneRootEvaluationTemplateInstance& Template = Sequencer->GetEvaluationTemplate();
	if (!GetScriptableMovieScene(Template.GetRootSequence(), false, TEXT("root level sequence"))
		|| !GetScriptableMovieScene(Sequencer->GetFocusedMovieSceneSequence(), false, TEXT("focused level sequence")))
	{
		return;
	}

	const TSharedPtr<FSequencerEditorViewModel> ViewModel = Sequencer->GetViewModel();
	if (!ViewModel.IsValid())
	{
		RaiseScriptingError(TEXT("RefreshThumbnails failed: the active Sequencer's sections are unavailable"));
		return;
	}

	const FViewModelPtr RootModel = ViewModel->GetRootModel();
	const FSectionModelStorageExtension* const SectionModels = RootModel->CastDynamic<FSectionModelStorageExtension>();
	if (!SectionModels)
	{
		RaiseScriptingError(TEXT("RefreshThumbnails failed: the active Sequencer's sections are unavailable"));
		return;
	}

	{
		// A section the script added this frame has no section model until its deferred change flushes, which the Sequencer's
		// tick does for an implicit scope and a transaction does when it ends, so force the flush now
		const FViewModelHierarchyOperation HierarchyOperation(RootModel->GetSharedData());
		const FScopedSignedObjectModifyDefer ForcedFlush(true);
	}

	TArray<TSharedPtr<ISequencerSection>> SectionInterfaces;
	SectionInterfaces.Reserve(Sections.Num());
	for (int32 Index = 0; Index < Sections.Num(); ++Index)
	{
		const UMovieSceneSection* const Section = Sections[Index];
		if (!Section)
		{
			RaiseScriptingError(FString::Printf(TEXT("RefreshThumbnails failed: section %d is null"), Index));
			return;
		}

		const TSharedPtr<FSectionModel> SectionModel = SectionModels->FindModelForSection(Section);
		// A model outside this Sequencer's tree is one a holder kept alive after its section or track was removed, so its section is not shown
		const TSharedPtr<ISequencerSection> SectionInterface = (SectionModel.IsValid() && SectionModel->GetRoot() == RootModel)
			? SectionModel->GetSectionInterface() : nullptr;
		if (!SectionInterface.IsValid())
		{
			RaiseScriptingError(FString::Printf(TEXT("RefreshThumbnails failed: the active Sequencer does not show '%s'"), *Section->GetPathName()));
			return;
		}

		if (!SectionInterface->HasThumbnails())
		{
			RaiseScriptingError(FString::Printf(TEXT("RefreshThumbnails failed: '%s' has no thumbnails"), *Section->GetPathName()));
			return;
		}

		SectionInterfaces.Add(SectionInterface);
	}

	for (const TSharedPtr<ISequencerSection>& SectionInterface : SectionInterfaces)
	{
		SectionInterface->RefreshThumbnails();
	}
}

#undef LOCTEXT_NAMESPACE
