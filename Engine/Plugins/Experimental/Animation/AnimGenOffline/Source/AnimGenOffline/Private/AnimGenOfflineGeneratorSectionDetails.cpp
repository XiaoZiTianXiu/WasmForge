// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineGeneratorSectionDetails.h"
#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineGenerationManager.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineLog.h"
#include "AnimGenOfflineModule.h"
#include "AnimGenOfflinePoseGeneratorEditor.h"
#include "AnimGenOfflineRetargeting.h"
#include "AnimGenOfflineRetargeterWidgets.h"
#include "Retargeter/IKRetargeter.h"
#include "Animation/AnimSequence.h"
#include "DetailLayoutBuilder.h"
#include "DetailCategoryBuilder.h"
#include "ISequencer.h"
#include "PropertyCustomizationHelpers.h"
#include "PropertyHandle.h"
#include "ScopedTransaction.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "ContentBrowserModule.h"
#include "IContentBrowserSingleton.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "SWarningOrErrorBox.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Layout/SUniformGridPanel.h"

#define LOCTEXT_NAMESPACE "AnimGenOfflineGeneratorSectionDetails"

namespace UE::AnimGenOffline
{
	TSharedRef<IDetailCustomization> FAnimGenOfflineGeneratorSectionDetails::MakeInstance(const TWeakPtr<ISequencer>& Sequencer)
	{
		FAnimGenOfflineGeneratorSectionDetails* Instance = new FAnimGenOfflineGeneratorSectionDetails();
		Instance->Sequencer = Sequencer;
		return MakeShareable(Instance);
	}

	void FAnimGenOfflineGeneratorSectionDetails::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
	{
		TArray<TWeakObjectPtr<UObject>> Objects;
		DetailBuilder.GetObjectsBeingCustomized(Objects);
		if (Objects.Num() != 1 || !Objects[0].IsValid())
		{
			return;
		}

		const TWeakObjectPtr<UObject> Object = Objects[0];
		UAnimGenOfflineGeneratorSection* GeneratorSection = Cast<UAnimGenOfflineGeneratorSection>(Object);
		if (!GeneratorSection)
		{
			return;
		}

		// The attribute lambdas below run every paint and can outlive the section (e.g. it gets
		// deleted while its details are visible), so they capture a weak pointer and bail when stale.
		const TWeakObjectPtr<UAnimGenOfflineGeneratorSection> WeakSection = GeneratorSection;

		IDetailCategoryBuilder& AnimGenCategory = DetailBuilder.EditCategory(TEXT("Animation Generation"));

		// Variations picker, visible once a generation produced multiple variations; selecting one re-bakes it
		// onto the character. The fixed slots laid out in a uniform grid cover the variation cap while fitting
		// the details column width, and surplus ones collapse away so the grid tracks a regenerate live.
		// Matches the worker transport's MaxVariations cap in AnimGenOfflineWorkerProcess.cpp, which lists
		// the linked copies that must change together with it.
		constexpr int32 MaxVariationButtons = 8;
		constexpr int32 NumVariationButtonColumns = 4;
		const TSharedRef<SUniformGridPanel> VariationButtons = SNew(SUniformGridPanel)
			.SlotPadding(FMargin(0.0f, 0.0f, 2.0f, 2.0f));
		for (int32 VariationIndex = 0; VariationIndex < MaxVariationButtons; ++VariationIndex)
		{
			VariationButtons->AddSlot(VariationIndex % NumVariationButtonColumns, VariationIndex / NumVariationButtonColumns)
				[
					SNew(SButton)
					.Text(FText::AsNumber(VariationIndex + 1))
					.HAlign(HAlign_Center)
					.Visibility_Lambda([WeakSection, VariationIndex]()
						{
							const UAnimGenOfflineGeneratorSection* Section = WeakSection.Get();
							return Section && VariationIndex < Section->GetNumGeneratedVariations()
								? EVisibility::Visible
								: EVisibility::Collapsed;
						})
					.IsEnabled_Lambda([WeakSection, VariationIndex]()
						{
							// The active variation stays clickable while the baked sequence disagrees with it,
							// which is how an undo of a switch is recovered: undo rewinds the active index
							// but the bake's bone track writes are not transacted.
							const UAnimGenOfflineGeneratorSection* Section = WeakSection.Get();
							if (!Section || (Section->GetActiveVariationIndex() == VariationIndex
								&& Section->GetBakedVariationIndex() == VariationIndex))
							{
								return false;
							}

							// Switching mid-generation would race the finalize that replaces the variations.
							const FAnimGenOfflineGenerationManager* Manager = FAnimGenOfflineModule::GetGenerationManager();
							return Manager == nullptr || !Manager->IsGeneratingFor(Section);
						})
					.OnClicked_Lambda([this, WeakSection, VariationIndex]() -> FReply
						{
							UAnimGenOfflineGeneratorSection* Section = WeakSection.Get();
							const TSharedPtr<ISequencer> SequencerPtr = Sequencer.Pin();
							if (Section && SequencerPtr.IsValid())
							{
								FAnimGenOfflineEditorHelpers::SetActiveVariation(*SequencerPtr, *Section, VariationIndex);
							}
							return FReply::Handled();
						})
				];
		}

		AnimGenCategory
			.AddCustomRow(LOCTEXT("VariationsRow", "Variations"))
			.Visibility(TAttribute<EVisibility>::CreateLambda([WeakSection]()
				{
					const UAnimGenOfflineGeneratorSection* Section = WeakSection.Get();
					return Section && Section->GetNumGeneratedVariations() > 1 ? EVisibility::Visible : EVisibility::Collapsed;
				}))
			.NameContent()
			[
				SNew(STextBlock)
				.Text(LOCTEXT("VariationsLabel", "Variations"))
				.ToolTipText(LOCTEXT("VariationsTooltip",
					"The variations of the last generation. Selecting one re-bakes it onto the character."))
				.Font(IDetailLayoutBuilder::GetDetailFont())
			]
			.ValueContent()
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.HAlign(HAlign_Left)
				[
					VariationButtons
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 2.0f)
				[
					SNew(STextBlock)
					.Text_Lambda([WeakSection]()
						{
							const UAnimGenOfflineGeneratorSection* Section = WeakSection.Get();
							if (!Section || Section->GetNumGeneratedVariations() == 0)
							{
								return FText();
							}

							const TArray<FAnimGenOfflineGeneratedVariation>& Variations = Section->GetGeneratedVariations();
							const int32 ActiveVariationIndex = FMath::Clamp(Section->GetActiveVariationIndex(), 0, Variations.Num() - 1);
							return FText::Format(LOCTEXT("VariationsInfoFormat", "Variation {0} of {1}, Seed {2}"),
								ActiveVariationIndex + 1, Variations.Num(), Variations[ActiveVariationIndex].BatchSeed);
						})
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
					.Font(IDetailLayoutBuilder::GetDetailFont())
				]
			];

		const TSharedPtr<IPropertyHandle> PoseGeneratorProperty =
			DetailBuilder.GetProperty(UAnimGenOfflineGeneratorSection::GetPoseGeneratorPropertyName());
		const TSharedPtr<IPropertyHandle> MovementSourceProperty = PoseGeneratorProperty
			? PoseGeneratorProperty->GetChildHandle(UAnimGenOfflinePoseGenerator::GetMovementSourcePropertyName()) : nullptr;
		if (MovementSourceProperty && MovementSourceProperty->IsValidHandle())
		{
			AnimGenCategory.AddProperty(MovementSourceProperty)
				.IsEnabled(TAttribute<bool>::CreateLambda([WeakSection, SequencerWeak = Sequencer]()
					{
						const UAnimGenOfflineGeneratorSection* Section = WeakSection.Get();
						const TSharedPtr<ISequencer> SequencerPtr = SequencerWeak.Pin();
						return Section && !Section->IsReadOnly() && !Section->IsLocked()
							&& (!SequencerPtr || !SequencerPtr->IsReadOnly());
					}));
		}

		// Allow Auto Generate On Change toggle. Only shown for pose generators that support background
		// generation, since synchronous generators would freeze the editor on every edit.
		AnimGenCategory
			.AddCustomRow(LOCTEXT("AutoGenerateRow", "Allow Auto Generate On Change"))
			.Visibility(TAttribute<EVisibility>::CreateLambda([WeakSection]()
				{
					const UAnimGenOfflineGeneratorSection* Section = WeakSection.Get();
					UAnimGenOfflinePoseGenerator* PoseGenerator = Section ? Section->GetPoseGenerator() : nullptr;
					if (!PoseGenerator)
					{
						return EVisibility::Collapsed;
					}
					const UAnimGenOfflinePoseGeneratorEditor* Editor = FAnimGenOfflineModule::GetOrCreatePoseGeneratorEditor(PoseGenerator);
					return (Editor && Editor->SupportsAsyncGeneration()) ? EVisibility::Visible : EVisibility::Collapsed;
				}))
			.NameContent()
			[
				SNew(STextBlock)
				.Text(LOCTEXT("AutoGenerateLabel", "Allow Auto Generate On Change"))
				.ToolTipText(LOCTEXT("AutoGenerateTooltip",
					"Automatically regenerate this section in the background when its keyframes or bound actor change."))
				.Font(IDetailLayoutBuilder::GetDetailFont())
			]
			.ValueContent()
			[
				SNew(SCheckBox)
				.IsChecked_Lambda([WeakSection]()
					{
						const UAnimGenOfflineGeneratorSection* Section = WeakSection.Get();
						return Section && Section->GetAutoGenerateOnChange() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
					})
				.OnCheckStateChanged_Lambda([WeakSection](ECheckBoxState NewState)
					{
						if (UAnimGenOfflineGeneratorSection* Section = WeakSection.Get())
						{
							const FScopedTransaction Transaction(LOCTEXT("SetAutoGenerate_Transaction", "Set Allow Auto Generate On Change"));
							Section->SetAutoGenerateOnChange(NewState == ECheckBoxState::Checked);
						}
					})
			];

		AnimGenCategory
			.AddProperty(PoseGeneratorProperty)
			.ShouldAutoExpand(true);

		// The skeleton compatibility warning goes directly under the pose generator field. Its
		// visibility lambda polls every frame, so it reacts to mesh changes by our code or the user.
		AnimGenCategory
			.AddCustomRow(LOCTEXT("SkeletonCompatibilityRow", "Skeleton Compatibility"))
			.Visibility(TAttribute<EVisibility>::CreateLambda([this, WeakSection]()
				{
					UAnimGenOfflineGeneratorSection* Section = WeakSection.Get();
					const TSharedPtr<ISequencer> SequencerPtr = Sequencer.Pin();
					if (!Section || !SequencerPtr.IsValid())
					{
						return EVisibility::Collapsed;
					}

					return FAnimGenOfflineEditorHelpers::IsCharacterMeshCompatibleWithGenerator(*SequencerPtr, *Section)
						? EVisibility::Collapsed
						: EVisibility::Visible;
				}))
			.WholeRowContent()
			[
				SNew(SBox)
				.Padding(FMargin(0.0f, 4.0f))
				[
					SNew(SWarningOrErrorBox)
					.MessageStyle(EMessageStyle::Warning)
					.Message(TAttribute<FText>::CreateLambda([this, WeakSection]()
						{
							UAnimGenOfflineGeneratorSection* Section = WeakSection.Get();
							if (!Section)
							{
								return FText();
							}

							const TSharedPtr<ISequencer> SequencerPtr = Sequencer.Pin();
							if (SequencerPtr.IsValid())
							{
								// Auto-retargeting is what normally bridges a mismatch, so when it failed its
								// own reason is far more actionable than a generic incompatibility notice.
								const FAnimGenOfflineRetargetPair* RetargetPair =
									GetRetargetPairForSection(*Section, *SequencerPtr);
								if (RetargetPair && !RetargetPair->bIsValid)
								{
									return RetargetPair->FailureReason;
								}
							}

							const FText UnknownText = LOCTEXT("UnknownAsset", "Unknown");

							const USkeletalMesh* CurrentMesh = nullptr;
							if (SequencerPtr.IsValid())
							{
								const USkeletalMeshComponent* LiveComponent =
									FAnimGenOfflineEditorHelpers::FindSkeletalMeshComponent(Section, *SequencerPtr);
								CurrentMesh = LiveComponent ? LiveComponent->GetSkeletalMeshAsset() : nullptr;
							}
							const FText CurrentMeshName = CurrentMesh ? FText::FromName(CurrentMesh->GetFName()) : UnknownText;

							const USkeletalMesh* GenerationMesh = FAnimGenOfflineEditorHelpers::GetGenerationSkeletalMesh(*Section);
							const FText GenerationMeshName = GenerationMesh ? FText::FromName(GenerationMesh->GetFName()) : UnknownText;
							const USkeleton* GenerationSkeleton = GenerationMesh ? GenerationMesh->GetSkeleton() : nullptr;
							const FText GenerationSkeletonName = GenerationSkeleton
								? FText::FromName(GenerationSkeleton->GetFName())
								: UnknownText;

							return FText::Format(LOCTEXT("SkeletonCompatibilityWarning",
									"The character's skeletal mesh '{0}' is not compatible with the pose generator's "
									"skeletal mesh '{1}'. Generated animations will not play on this character unless "
									"its skeleton is compatible with, or retargeted from, '{2}'."),
								CurrentMeshName, GenerationMeshName, GenerationSkeletonName);
						}))
				]
			];

		AnimGenCategory.AddProperty(DetailBuilder.GetProperty(UAnimGenOfflineGeneratorSection::GetTrajectoryGeneratorPropertyName()));
		const auto AddRetargeterProperty = [&AnimGenCategory, &DetailBuilder, WeakSection](
			const FName PropertyName,
			const bool bReverseRetargeter)
			{
				const TSharedPtr<IPropertyHandle> RetargeterProperty = DetailBuilder.GetProperty(PropertyName);
				IDetailPropertyRow& RetargeterRow = AnimGenCategory.AddProperty(RetargeterProperty);
				RetargeterRow.CustomWidget()
				.NameContent()
				[
					RetargeterProperty->CreatePropertyNameWidget()
				]
				.ValueContent()
				.MinDesiredWidth(200.0f)
				[
					MakeOptionalRetargeterWidget(
						RetargeterProperty->CreatePropertyValueWidget(),
						TAttribute<EVisibility>::CreateLambda([WeakSection, bReverseRetargeter]()
							{
								UAnimGenOfflineGeneratorSection* Section = WeakSection.Get();
								if (!Section)
								{
									return EVisibility::Collapsed;
								}

								const bool bHasRetargeter = bReverseRetargeter
									? !Section->GetReverseRetargeter().IsNull()
									: !Section->GetRetargeter().IsNull();
								return bHasRetargeter ? EVisibility::Collapsed : EVisibility::Visible;
							}))
				];
			};
		AddRetargeterProperty(UAnimGenOfflineGeneratorSection::GetRetargeterPropertyName(), false);
		AddRetargeterProperty(UAnimGenOfflineGeneratorSection::GetReverseRetargeterPropertyName(), true);

		// Both retargeters are auto-generated when left empty, so surface which templates they matched and
		// offer to write them out as assets for anyone who wants to hand-tune the result.
		AnimGenCategory
			.AddCustomRow(LOCTEXT("AutoRetargetRow", "Auto Retargeting"))
			.Visibility(TAttribute<EVisibility>::CreateLambda([this, WeakSection]()
				{
					UAnimGenOfflineGeneratorSection* Section = WeakSection.Get();
					const TSharedPtr<ISequencer> SequencerPtr = Sequencer.Pin();
					if (!Section || !SequencerPtr.IsValid())
					{
						return EVisibility::Collapsed;
					}

					// Nothing left to save once both directions are driven by assets the user owns.
					if (!Section->GetRetargeter().IsNull() && !Section->GetReverseRetargeter().IsNull())
					{
						return EVisibility::Collapsed;
					}

					const FAnimGenOfflineRetargetPair* RetargetPair = GetRetargetPairForSection(*Section, *SequencerPtr);
					return (RetargetPair && RetargetPair->bIsValid) ? EVisibility::Visible : EVisibility::Collapsed;
				}))
			.NameContent()
			[
				SNew(STextBlock)
				.Text(LOCTEXT("AutoRetargetLabel", "Auto Retargeting"))
				.ToolTipText_Lambda([this, WeakSection]()
					{
						UAnimGenOfflineGeneratorSection* Section = WeakSection.Get();
						const TSharedPtr<ISequencer> SequencerPtr = Sequencer.Pin();
						const FAnimGenOfflineRetargetPair* RetargetPair = (Section && SequencerPtr.IsValid())
							? GetRetargetPairForSection(*Section, *SequencerPtr)
							: nullptr;
						if (!RetargetPair || !RetargetPair->bIsValid)
						{
							return FText();
						}

						return FText::Format(LOCTEXT("AutoRetargetTooltip",
								"Retargeting between the generation skeleton (matched the '{0}' template) and the "
								"character skeleton (matched the '{1}' template)."),
							FText::FromName(RetargetPair->GenerationTemplateName),
							FText::FromName(RetargetPair->CharacterTemplateName));
					})
				.Font(IDetailLayoutBuilder::GetDetailFont())
			]
			.ValueContent()
			.MinDesiredWidth(200.0f)
			[
				SNew(SButton)
				.Text(LOCTEXT("SaveRetargetersLabel", "Save As Assets"))
				.ToolTipText(LOCTEXT("SaveRetargetersTooltip",
					"Create the auto-generated IK Rigs and IK Retargeters as assets and assign them above, so "
					"they can be edited by hand. The new assets are left dirty for the next save to write."))
				.HAlign(HAlign_Center)
				.VAlign(VAlign_Center)
				.OnClicked_Lambda([this, WeakSection, &DetailBuilder]()
					{
						if (UAnimGenOfflineGeneratorSection* Section = WeakSection.Get())
						{
							OnSaveRetargetersClicked(*Section);
							DetailBuilder.ForceRefreshDetails();
						}
						return FReply::Handled();
					})
			];

		// Foot-contact marker toggle. Only relevant for generators that produce foot contacts, so
		// hide it when the active generator opts out via GetSupportsFootContacts().
		AnimGenCategory
			.AddProperty(DetailBuilder.GetProperty(UAnimGenOfflineGeneratorSection::GetShowFootContactsPropertyName()))
			.Visibility(TAttribute<EVisibility>::CreateLambda([WeakSection]()
				{
					const UAnimGenOfflineGeneratorSection* Section = WeakSection.Get();
					const UAnimGenOfflinePoseGenerator* PoseGenerator = Section ? Section->GetPoseGenerator() : nullptr;
					return PoseGenerator && PoseGenerator->GetSupportsFootContacts()
						? EVisibility::Visible
						: EVisibility::Collapsed;
				}));

		// Retarget debugging overlay toggle. Only meaningful for generators that author target poses, and
		// only when a retarget is actually in play, since without one all three overlays coincide.
		AnimGenCategory
			.AddProperty(DetailBuilder.GetProperty(UAnimGenOfflineGeneratorSection::GetShowRetargetDebugPropertyName()))
			.Visibility(TAttribute<EVisibility>::CreateLambda([this, WeakSection]()
				{
					UAnimGenOfflineGeneratorSection* Section = WeakSection.Get();
					const UAnimGenOfflinePoseGenerator* PoseGenerator = Section ? Section->GetPoseGenerator() : nullptr;
					const TSharedPtr<ISequencer> SequencerPtr = Sequencer.Pin();
					if (!PoseGenerator || !PoseGenerator->GetSupportsTargetPoses() || !SequencerPtr.IsValid())
					{
						return EVisibility::Collapsed;
					}

					return GetRetargetPairForSection(*Section, *SequencerPtr) != nullptr
						? EVisibility::Visible
						: EVisibility::Collapsed;
				}));

		// Let the generator's editor add its own foot-contact rows (e.g. a contact source selector)
		// right next to the toggle, so generator-specific options stay grouped with it.
		if (UAnimGenOfflinePoseGenerator* PoseGenerator = GeneratorSection->GetPoseGenerator())
		{
			if (PoseGenerator->GetSupportsFootContacts())
			{
				if (UAnimGenOfflinePoseGeneratorEditor* PoseGeneratorEditor =
					FAnimGenOfflineModule::GetOrCreatePoseGeneratorEditor(PoseGenerator))
				{
					PoseGeneratorEditor->CustomizeFootContactDetails(AnimGenCategory, *GeneratorSection);
				}
			}
		}

		// Animation export settings.
		IDetailCategoryBuilder& ExportCategory = DetailBuilder.EditCategory(TEXT("Animation Export"));

		const TSharedPtr<IPropertyHandle> OutputAnimSequencePropertyHandle = DetailBuilder.GetProperty(
			UAnimGenOfflineGeneratorSection::GetOutputAssetPropertyName());
		const TSharedPtr<IPropertyHandle> StartAtOriginPropertyHandle = DetailBuilder.GetProperty(
			UAnimGenOfflineGeneratorSection::GetStartAtOriginPropertyName());
		const TSharedPtr<IPropertyHandle> ExportAnimationPropertyHandle = DetailBuilder.GetProperty(
			UAnimGenOfflineGeneratorSection::GetIncludeInBatchExportPropertyName());

		DetailBuilder.HideProperty(ExportAnimationPropertyHandle);
		DetailBuilder.HideProperty(StartAtOriginPropertyHandle);
		DetailBuilder.HideProperty(OutputAnimSequencePropertyHandle);

		ExportCategory.AddProperty(ExportAnimationPropertyHandle);
		ExportCategory.AddProperty(StartAtOriginPropertyHandle);

		const TSharedPtr<ISequencer> PinnedSequencer = Sequencer.Pin();
		const USkeleton* Skeleton = nullptr;
		if (PinnedSequencer.IsValid())
		{
			const USkeletalMeshComponent* SkelMeshComponent = FAnimGenOfflineEditorHelpers::FindSkeletalMeshComponent(GeneratorSection,
				*PinnedSequencer);
			Skeleton = SkelMeshComponent && SkelMeshComponent->GetSkeletalMeshAsset()
				? SkelMeshComponent->GetSkeletalMeshAsset()->GetSkeleton()
				: nullptr;
		}

		// Check if our export asset exists on disk.
		const FText ExportOutputAssetPathText = FText::FromString(GeneratorSection->GetExportOutputAssetPath().GetAssetPath().ToString());
		const FSoftObjectPath& ExportOutputPath = GeneratorSection->GetExportOutputAssetPath();
		bool bAssetExistsOnDisk = false;
		if (ExportOutputPath.IsValid() && !ExportOutputPath.IsNull())
		{
			const FAssetData AssetData = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry")
			                             .Get().GetAssetByObjectPath(ExportOutputPath);
			bAssetExistsOnDisk = AssetData.IsValid();
		}

		// Add a custom output animation property with a "New" button behind it.
		ExportCategory
			.AddCustomRow(FText::FromName(UAnimGenOfflineGeneratorSection::GetOutputAssetPropertyName()))
			.NameContent()
			[
				OutputAnimSequencePropertyHandle->CreatePropertyNameWidget()
			]
			.ValueContent()
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					[
						SNew(SObjectPropertyEntryBox)
						.PropertyHandle(OutputAnimSequencePropertyHandle)
						.AllowedClass(UAnimSequence::StaticClass())
						.ObjectPath_Lambda([WeakSection]()
							{
								const UAnimGenOfflineGeneratorSection* Section = WeakSection.Get();
								return Section ? Section->GetExportOutputAssetPath().GetAssetPath().ToString() : FString();
							})
						.ThumbnailPool(DetailBuilder.GetThumbnailPool())
						.OnShouldFilterAsset(this, &FAnimGenOfflineGeneratorSectionDetails::FilterAnimSequences, Skeleton)
						.OnObjectChanged_Lambda([&DetailBuilder, WeakSection](const FAssetData& Data)
							{
								if (UAnimGenOfflineGeneratorSection* Section = WeakSection.Get())
								{
									Section->SetExportOutputAssetPath(Data.ToSoftObjectPath());
									DetailBuilder.ForceRefreshDetails();
								}
							})
					]
					+ SHorizontalBox::Slot()
					.Padding(FMargin(8.0f, 2.0f, 2.0f, 2.0f))
					.MaxWidth(200)
					.VAlign(VAlign_Center)
					[
						SNew(SButton)
						.Text(FText::FromString("New"))
						.HAlign(HAlign_Center)
						.VAlign(VAlign_Center)
						.IsEnabled_Lambda([WeakSection]()
							{
								const UAnimGenOfflineGeneratorSection* Section = WeakSection.Get();
								return Section && Section->GetIncludeInBatchExport();
							})
						.OnClicked_Lambda([this, WeakSection, &DetailBuilder]()
							{
								if (UAnimGenOfflineGeneratorSection* Section = WeakSection.Get())
								{
									OnCreateNewButtonClicked(*Section);
									DetailBuilder.ForceRefreshDetails();
								}
								return FReply::Handled();
							})
					]
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(STextBlock)
					.Text_Lambda([ExportOutputAssetPathText, bAssetExistsOnDisk]()
						{
							if (!bAssetExistsOnDisk && !ExportOutputAssetPathText.IsEmpty())
							{
								return FText::Format(LOCTEXT("ExportAssetFormat", "Asset to be created:\n{0}"),
									FText::FromString(ExportOutputAssetPathText.ToString()));
							}
							return FText();
						})
					.ToolTipText(ExportOutputAssetPathText)
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
					.WrappingPolicy(ETextWrappingPolicy::AllowPerCharacterWrapping)
					.AutoWrapText(true)
					.Font(IDetailLayoutBuilder::GetDetailFont())
				]
			];
	}

	bool FAnimGenOfflineGeneratorSectionDetails::FilterAnimSequences(const FAssetData& AssetData, const USkeleton* Skeleton) const
	{
		// With nothing to compare against, show everything rather than an empty picker.
		if (!Sequencer.IsValid() || !Skeleton)
		{
			return false;
		}

		return !Skeleton->IsCompatibleForEditor(AssetData);
	}

	namespace
	{
		bool GetFolderFromPackagePath(const FString& PackagePath, FString& OutFolderPath)
		{
			int32 LastSlashIndex = INDEX_NONE;
			if (PackagePath.FindLastChar('/', LastSlashIndex) && LastSlashIndex != INDEX_NONE)
			{
				OutFolderPath = PackagePath.Left(LastSlashIndex);
				return true;
			}

			return false;
		}
	}

	void FAnimGenOfflineGeneratorSectionDetails::OnSaveRetargetersClicked(UAnimGenOfflineGeneratorSection& GeneratorSection) const
	{
		const TSharedPtr<ISequencer> SequencerPtr = Sequencer.Pin();
		if (!SequencerPtr.IsValid())
		{
			return;
		}

		// The save dialog picks a file, but both IK rigs plus each unset retargeter direction are written,
		// so only its folder matters.
		const FContentBrowserModule& ContentBrowserModule = FModuleManager::LoadModuleChecked<FContentBrowserModule>("ContentBrowser");
		FSaveAssetDialogConfig SaveAssetConfig;
		SaveAssetConfig.DialogTitleOverride = LOCTEXT("SaveRetargetersWindowTitle", "Select Folder For Retarget Assets");
		SaveAssetConfig.DefaultPath = FAnimGenOfflineEditorHelpers::GetLastExportFolder();
		SaveAssetConfig.DefaultAssetName = TEXT("RTG_AnimGenToCharacter");
		SaveAssetConfig.ExistingAssetPolicy = ESaveAssetDialogExistingAssetPolicy::Type::AllowButWarn;
		SaveAssetConfig.AssetClassNames = {UIKRetargeter::StaticClass()->GetClassPathName()};
		const FString SaveObjectPath = ContentBrowserModule.Get().CreateModalSaveAssetDialog(SaveAssetConfig);
		if (SaveObjectPath.IsEmpty())
		{
			return;
		}

		FString FolderPath;
		if (!GetFolderFromPackagePath(SaveObjectPath, FolderPath))
		{
			return;
		}
		FAnimGenOfflineEditorHelpers::SetLastExportFolder(FolderPath);

		const FScopedTransaction Transaction(LOCTEXT("SaveRetargeters_Transaction", "Create Auto-Generated Retargeter Assets"));
		if (CreateAutoGeneratedRetargeterAssets(GeneratorSection, *SequencerPtr, FolderPath))
		{
			FAnimGenOfflineEditorHelpers::ShowNotification(
				LOCTEXT("SaveRetargetersSuccess", "Retarget assets created"),
				FText::FromString(FolderPath),
				SNotificationItem::CS_Success);
		}
		else
		{
			FAnimGenOfflineEditorHelpers::ShowNotification(
				LOCTEXT("SaveRetargetersFail", "Failed to create retarget assets.\nView log for more details."),
				FText(),
				SNotificationItem::CS_Fail);
		}
	}

	void FAnimGenOfflineGeneratorSectionDetails::OnCreateNewButtonClicked(UAnimGenOfflineGeneratorSection& GeneratorSection)
	{
		FAnimGenOfflineEditorHelpers::PromptForExportOutputAsset(GeneratorSection);
	}

} // namespace UE::AnimGenOffline

#undef LOCTEXT_NAMESPACE
