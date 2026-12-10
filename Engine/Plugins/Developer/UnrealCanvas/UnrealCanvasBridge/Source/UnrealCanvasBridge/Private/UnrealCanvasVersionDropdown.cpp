// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasVersionDropdown.h"

#include "Widgets/Input/SComboBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Styling/AppStyle.h"
#include "Misc/MessageDialog.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasVersionDropdown"

void FUnrealCanvasVersionDropdown::BuildOptions(
    const TArray<FUnrealCanvasVersionInfo>& Versions,
    TArray<TSharedPtr<FUnrealCanvasVersionInfo>>& OutOptions,
    const TArray<FUnrealCanvasVersionInfo>& RemoteVersions)
{
    OutOptions.Empty(Versions.Num() + RemoteVersions.Num());
    for (const FUnrealCanvasVersionInfo& Version : Versions)
    {
        OutOptions.Add(MakeShared<FUnrealCanvasVersionInfo>(Version));
    }
    for (const FUnrealCanvasVersionInfo& Version : RemoteVersions)
    {
        OutOptions.Add(MakeShared<FUnrealCanvasVersionInfo>(Version));
    }
}

bool FUnrealCanvasVersionDropdown::ConfirmRemoteDownload(const FUnrealCanvasVersionInfo& Version)
{
    const FText Body = FText::Format(
        LOCTEXT("ConfirmRemoteDownloadBody",
            "Download Unreal Canvas {0} from the build server and switch to it?\n\n"
            "It installs into your user folder and the Unreal Canvas server restarts on it when the download finishes. "
            "Save any unsaved graph changes first."),
        FText::FromString(Version.Version));
    return FMessageDialog::Open(EAppMsgType::YesNo, Body, LOCTEXT("ConfirmRemoteDownloadTitle", "Download Unreal Canvas build"))
        == EAppReturnType::Yes;
}

namespace UE::UnrealCanvasVersion::Private
{
    // Heap-resident state shared between the combo's OnSelectionChanged callback and
    // the closed-combo Text_Lambda. Lets the Text_Lambda render whatever the user just
    // picked without needing a reverse handle to the SComboBox.
    struct FDropdownState
    {
        TSharedPtr<FUnrealCanvasVersionInfo> Selected;
        FText Placeholder;
        TWeakPtr<SComboBox<TSharedPtr<FUnrealCanvasVersionInfo>>> Combo;
    };
}

TSharedRef<SWidget> FUnrealCanvasVersionDropdown::Make(
    TArray<TSharedPtr<FUnrealCanvasVersionInfo>>* Options,
    FOnUnrealCanvasVersionPicked OnPicked,
    const FText& PlaceholderLabel,
    const FString& InitialSelectionFolder,
    TSharedPtr<SComboBox<TSharedPtr<FUnrealCanvasVersionInfo>>>* OutComboBox,
    TAttribute<bool> IsEnabledAttr)
{
	using namespace UE::UnrealCanvasVersion::Private;
    TSharedRef<FDropdownState> State = MakeShared<FDropdownState>();
    State->Placeholder = PlaceholderLabel;

    // Pre-resolve the initial selection from Options so the closed combo opens
    // already displaying the saved pinned version.
    if (!InitialSelectionFolder.IsEmpty() && Options)
    {
        for (const TSharedPtr<FUnrealCanvasVersionInfo>& Option : *Options)
        {
            if (Option.IsValid() && Option->FolderName == InitialSelectionFolder)
            {
                State->Selected = Option;
                break;
            }
        }
    }

    TSharedRef<SComboBox<TSharedPtr<FUnrealCanvasVersionInfo>>> Combo =
        SNew(SComboBox<TSharedPtr<FUnrealCanvasVersionInfo>>)
        .OptionsSource(Options)
        .InitiallySelectedItem(State->Selected)
        .IsEnabled(IsEnabledAttr)
        .OnGenerateWidget_Lambda([](TSharedPtr<FUnrealCanvasVersionInfo> VersionInfo) -> TSharedRef<SWidget>
        {
            if (!VersionInfo.IsValid())
            {
                return SNullWidget::NullWidget;
            }
            if (VersionInfo->bIsGroupHeader)
            {
                return SNew(SBox)
                    .Padding(FMargin(4.0f, 6.0f, 4.0f, 2.0f))
                    [
                        SNew(STextBlock)
                        .Text(VersionInfo->GetDisplayText())
                        .Font(FAppStyle::GetFontStyle("BoldFont"))
                        .ColorAndOpacity(FSlateColor::UseSubduedForeground())
                    ];
            }
            return SNew(SBox)
                .Padding(FMargin(4.0f, 2.0f))
                .ToolTipText(VersionInfo->GetTooltip())
                [
                    SNew(STextBlock)
                    .Text(VersionInfo->GetDisplayText())
                    .Font(FAppStyle::GetFontStyle("NormalFont"))
                ];
        })
        .OnSelectionChanged_Lambda([OnPicked, State](TSharedPtr<FUnrealCanvasVersionInfo> NewVersion, ESelectInfo::Type SelectInfo)
        {
            if (SelectInfo == ESelectInfo::Direct)
            {
                return;
            }
            if (NewVersion.IsValid() && (NewVersion->bIsGroupHeader || NewVersion->bIsRemote))
            {
                // Neither is a build that is running or pinned yet, so the combo keeps
                // showing the previous one; re-selecting it also lets the same entry be
                // picked again after a declined or failed download.
                if (const TSharedPtr<SComboBox<TSharedPtr<FUnrealCanvasVersionInfo>>> Combo = State->Combo.Pin())
                {
                    Combo->SetSelectedItem(State->Selected);
                }
                if (NewVersion->bIsRemote)
                {
                    OnPicked.ExecuteIfBound(NewVersion);
                }
                return;
            }
            State->Selected = NewVersion;
            OnPicked.ExecuteIfBound(NewVersion);
        })
        .Content()
        [
            SNew(STextBlock)
            .Text_Lambda([State]() -> FText
            {
                return State->Selected.IsValid()
                    ? State->Selected->GetDisplayText()
                    : State->Placeholder;
            })
            .Font(FAppStyle::GetFontStyle("NormalFont"))
        ];

    State->Combo = Combo;
    if (OutComboBox)
    {
        *OutComboBox = Combo;
    }

    return SNew(SBox).WidthOverride(300.0f)[Combo];
}

#undef LOCTEXT_NAMESPACE
