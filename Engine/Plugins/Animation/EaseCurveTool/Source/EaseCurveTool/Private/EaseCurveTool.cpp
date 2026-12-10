// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EaseCurveTool.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "CoreGlobals.h"
#include "CurveEditor.h"
#include "Dialogs/DlgPickAssetPath.h"
#include "EaseCurveLibrary.h"
#include "EaseCurvePreset.h"
#include "EaseCurveToolCommands.h"
#include "EaseCurveToolExtender.h"
#include "EaseCurveToolSettings.h"
#include "EaseCurveToolTab.h"
#include "EaseCurveToolUtils.h"
#include "Editor.h"
#include "EngineAnalytics.h"
#include "Factories/CurveFactory.h"
#include "Framework/Notifications/NotificationManager.h"
#include "HAL/PlatformApplicationMisc.h"
#include "ISequencer.h"
#include "ISettingsModule.h"
#include "ScopedTransaction.h"
#include "UObject/UObjectBase.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/SEaseCurveTool.h"

#define LOCTEXT_NAMESPACE "EaseCurveTool"

namespace UE::EaseCurveTool
{

FEaseCurveTool::FEaseCurveTool(const TSharedRef<ISequencer>& InSequencer)
	: SequencerWeak(InSequencer)
	, ToolTab(MakeShared<FEaseCurveToolTab>(*this))
	, CommandList(MakeShared<FUICommandList>())
{
	EaseCurve = NewObject<UEaseCurve>(GetTransientPackage(), NAME_None, RF_Transient | RF_Transactional);

	// Taken here rather than on each save, because the Sequencer is only held weakly from now on and a
	// save that could not resolve it would have no type to write under.
	SequencerTypeId = FEaseCurveToolExtender::GetSequencerTypeId(*InSequencer);

	ToolSettings = GetMutableDefault<UEaseCurveToolSettings>();
	WeakPresetLibrary = ToolSettings->GetPresetLibrary();

	ToolSettings->OnSequencerTypeSettingsChanged().AddRaw(this, &FEaseCurveTool::OnSequencerTypeSettingsChanged);

	InSequencer->GetSelectionChangedObjectGuids().AddRaw(this, &FEaseCurveTool::OnSequencerSelectionChanged);
	InSequencer->OnMovieSceneDataChanged().AddRaw(this, &FEaseCurveTool::OnMovieSceneDataChanged);
	if (const TSharedPtr<FCurveEditor> CurveEditor = FEaseCurveToolUtils::GetCurveEditorFromSequencer(InSequencer))
	{
		CurveEditor->Selection.OnSelectionChanged().AddRaw(this, &FEaseCurveTool::OnCurveEditorSelectionChanged);
	}
}

FEaseCurveTool::~FEaseCurveTool()
{
	if (ToolSettings && UObjectInitialized())
	{
		ToolSettings->OnSequencerTypeSettingsChanged().RemoveAll(this);
	}

	if (const TSharedPtr<ISequencer> Sequencer = SequencerWeak.Pin())
	{
		Sequencer->GetSelectionChangedObjectGuids().RemoveAll(this);
		Sequencer->OnMovieSceneDataChanged().RemoveAll(this);
		
		if (const TSharedPtr<FCurveEditor> CurveEditor = FEaseCurveToolUtils::GetCurveEditorFromSequencer(Sequencer.ToSharedRef()))
		{
			CurveEditor->Selection.OnSelectionChanged().RemoveAll(this);
		}
	}

	ToolTab->Shutdown();
}

void FEaseCurveTool::OnSequencerSelectionChanged(TArray<FGuid> InObjectGuids)
{
	bRefreshForKeySelectionChange = true;
}

void FEaseCurveTool::OnMovieSceneDataChanged(const EMovieSceneDataChangeType InMetaData)
{
	bRefreshForKeySelectionChange = true;
}

void FEaseCurveTool::AddReferencedObjects(FReferenceCollector& Collector)
{
	Collector.AddReferencedObject(EaseCurve);
}

FString FEaseCurveTool::GetReferencerName() const
{
	return TEXT("EaseCurveTool");
}

TSharedPtr<ISequencer> FEaseCurveTool::GetSequencer() const
{
	return SequencerWeak.Pin();
}

void FEaseCurveTool::Init(const FName InToolId)
{
	ToolId = InToolId;

	const FEaseCurveToolSequencerTypeSettings TypeSettings = LoadToolInstanceSettings();

	// Read after the settings, because averaging the selected key tangents reads whether this tool
	// flips descending tangents.
	UpdateEaseCurveFromKeySelections();

	BindCommands();

	ToolTab->Init(TypeSettings.bToolTabVisible);
}

FEaseCurveToolSequencerTypeSettings FEaseCurveTool::LoadToolInstanceSettings()
{
	if (!ToolSettings)
	{
		return FEaseCurveToolSequencerTypeSettings();
	}

	const FEaseCurveToolSequencerTypeSettings TypeSettings = ToolSettings->GetSequencerTypeSettings(SequencerTypeId);

	GraphSize = TypeSettings.GraphSize;
	GridSize = TypeSettings.GridSize;
	bGridSnap = TypeSettings.bGridSnap;
	bAutoZoomToFit = TypeSettings.bAutoZoomToFit;
	bAutoFlipTangents = TypeSettings.bAutoFlipTangents;

	return TypeSettings;
}

void FEaseCurveTool::SaveToolInstanceSettings(const bool bInSaveToolTabVisible)
{
	// Skipped once the engine is exiting, so a tab closed by teardown rather than by the user is not
	// saved as one the user hid. Every other setting this writes is dropped along with it, which is why
	// the view settings save when the user finishes changing one rather than waiting for teardown.
	if (IsEngineExitRequested())
	{
		return;
	}

	// A tool on a Sequencer with no settings object has no type to key a record on, so nothing is saved
	// rather than a NAME_None record no tool reads back. The extender gives up before building a tool for
	// such a Sequencer, so nothing is expected to reach this.
	if (SequencerTypeId.IsNone())
	{
		return;
	}

	if (!ToolSettings)
	{
		return;
	}

	// Started from what the type has saved, so a tool changing only a view setting leaves the tab flag
	// where the last tab change on this type put it
	FEaseCurveToolSequencerTypeSettings TypeSettings = ToolSettings->GetSequencerTypeSettings(SequencerTypeId);
	TypeSettings.GraphSize = GraphSize;
	TypeSettings.GridSize = GridSize;
	TypeSettings.bGridSnap = bGridSnap;
	TypeSettings.bAutoZoomToFit = bAutoZoomToFit;
	TypeSettings.bAutoFlipTangents = bAutoFlipTangents;

	if (bInSaveToolTabVisible)
	{
		TypeSettings.bToolTabVisible = ShouldShowToolTab();
	}

	ToolSettings->SetSequencerTypeSettings(TypeSettings);
	ToolSettings->SaveConfig();
}

bool FEaseCurveTool::ShouldShowToolTab() const
{
	return ToolTab->ShouldShowToolTab();
}

bool FEaseCurveTool::IsToolTabVisible() const
{
	return ToolTab->IsToolTabVisible();
}

void FEaseCurveTool::ShowHideToolTab(const bool bInVisible)
{
	ToolTab->ShowHideToolTab(bInVisible);
}

void FEaseCurveTool::ToggleToolTabVisible()
{
	ShowHideToolTab(!IsToolTabVisible());
}

void FEaseCurveTool::OnSequencerTypeSettingsChanged(const FName InSequencerTypeId)
{
	if (InSequencerTypeId != SequencerTypeId)
	{
		return;
	}

	// Read back rather than told which value changed, because every setting the widgets show is bound
	// through to these members, so re-reading them is all a widget needs to catch up.
	LoadToolInstanceSettings();
}

void FEaseCurveTool::OnCurveEditorSelectionChanged()
{
	// OnCurveEditorSelectionChanged is usually invoked as part of a transaction that changes selection, or as part of an undo / redo.
	// Generally, changes to selection in FCurveEditor should be wrapped by FScopedSelectionChangeEventSuppression, which effectively bundles multiple
	// changes into one broadcast at the end; FScopedSelectionChange constructs FScopedSelectionChangeEventSuppression. So, at this point, we needn't
	// worry about OnCurveEditorSelectionChanged being called multiple times in the same frame.
	if (
		// Processed at once inside a transaction or an undo so the graph shows the keys that selection leaves before the frame ends. The
		// refresh itself records nothing, so neither case adds to the undo buffer.
		GUndo
		|| GIsTransacting)
	{
		UpdateEaseCurveFromKeySelections();
	}
	else
	{
		// Otherwise we'll optimize a little by deferring the update in case more changes are made.
		bRefreshForKeySelectionChange = true;
	}
}

TSharedRef<SWidget> FEaseCurveTool::GenerateWidget(const EEaseCurveToolHost InHost)
{
	UpdateEaseCurveFromKeySelections();

	// Each host keeps its own widget, so a host is never handed the widget another host is showing. The
	// widget is kept rather than made again on every call, because the sidebar rebuilds its content and
	// a new widget would lose the graph view state each time it did.
	TSharedPtr<SEaseCurveTool>& HostToolWidget = (InHost == EEaseCurveToolHost::Tab) ? TabToolWidget : SidebarToolWidget;

	if (!HostToolWidget.IsValid())
	{
		HostToolWidget = SNew(SEaseCurveTool, SharedThis(this))
			.InitialTangents(GetEaseCurveTangents())
			.Host(InHost)
			.ToolOperation(this, &FEaseCurveTool::GetToolOperation);
	}

	return HostToolWidget.ToSharedRef();
}

void FEaseCurveTool::ForEachToolWidget(TFunctionRef<void(SEaseCurveTool&)> InFunction)
{
	if (TabToolWidget.IsValid())
	{
		InFunction(*TabToolWidget);
	}

	if (SidebarToolWidget.IsValid())
	{
		InFunction(*SidebarToolWidget);
	}
}

int32 FEaseCurveTool::GetGraphSize() const
{
	return GraphSize;
}

void FEaseCurveTool::SetGraphSize(const int32 InNewSize)
{
	GraphSize = InNewSize;
}

int32 FEaseCurveTool::GetGridSize() const
{
	return GridSize;
}

void FEaseCurveTool::SetGridSize(const int32 InNewSize)
{
	GridSize = InNewSize;
}

bool FEaseCurveTool::GetGridSnap() const
{
	return bGridSnap;
}

void FEaseCurveTool::ToggleGridSnap()
{
	bGridSnap = !bGridSnap;

	SaveToolInstanceSettings();
}

bool FEaseCurveTool::GetAutoZoomToFit() const
{
	return bAutoZoomToFit;
}

void FEaseCurveTool::ToggleAutoZoomToFit()
{
	bAutoZoomToFit = !bAutoZoomToFit;

	SaveToolInstanceSettings();
}

bool FEaseCurveTool::GetAutoFlipTangents() const
{
	return bAutoFlipTangents;
}

void FEaseCurveTool::ToggleAutoFlipTangents()
{
	bAutoFlipTangents = !bAutoFlipTangents;

	SaveToolInstanceSettings();
}

UEaseCurveLibrary* FEaseCurveTool::GetPresetLibrary() const
{
	return WeakPresetLibrary.Get();
}

void FEaseCurveTool::SetPresetLibrary(const TWeakObjectPtr<UEaseCurveLibrary>& InPresetLibrary)
{
	WeakPresetLibrary = InPresetLibrary;

	if (ToolSettings)
	{
		ToolSettings->SetPresetLibrary(InPresetLibrary.Get());
		ToolSettings->SaveConfig();
	}

	PresetLibraryChangedDelegate.Broadcast(WeakPresetLibrary);
}

TObjectPtr<UEaseCurve> FEaseCurveTool::GetToolCurve() const
{
	return EaseCurve;
}

FRichCurve* FEaseCurveTool::GetToolRichCurve() const
{
	return &EaseCurve->FloatCurve;
}

FEaseCurveTangents FEaseCurveTool::GetEaseCurveTangents() const
{
	if (!IsValid(EaseCurve))
	{
		return FEaseCurveTangents();
	}
	return EaseCurve->GetTangents();
}

void FEaseCurveTool::SetEaseCurveTangents_Internal(const FEaseCurveTangents& InTangents, const EEaseCurveToolOperation InOperation, const bool bInBroadcastUpdate) const
{
	switch (InOperation)
	{
	case EEaseCurveToolOperation::InOut:
		EaseCurve->SetTangents(InTangents);
		break;
	case EEaseCurveToolOperation::In:
		EaseCurve->SetEndTangent(InTangents.End, InTangents.EndWeight);
		break;
	case EEaseCurveToolOperation::Out:
		EaseCurve->SetStartTangent(InTangents.Start, InTangents.StartWeight);
		break;
	}

	if (bInBroadcastUpdate)
	{
		EaseCurve->BroadcastUpdate();
	}
}

void FEaseCurveTool::SetEaseCurveTangents(const FEaseCurveTangents& InTangents
	, const EEaseCurveToolOperation InOperation
	, const bool bInBroadcastUpdate
	, const bool bInSetSequencerTangents
	, const FText& InTransactionText)
{
	if (!IsValid(EaseCurve))
	{
		return;
	}

	if (InTangents == GetEaseCurveTangents())
	{
		return;
	}

	SetEaseCurveTangentsTransacted(InTangents, InOperation, bInBroadcastUpdate, bInSetSequencerTangents, InTransactionText);
}

void FEaseCurveTool::SetEaseCurveTangentsTransacted(const FEaseCurveTangents& InTangents
	, const EEaseCurveToolOperation InOperation
	, const bool bInBroadcastUpdate
	, const bool bInSetSequencerTangents
	, const FText& InTransactionText)
{
	const FScopedTransaction Transaction(InTransactionText, !GIsTransacting);

	EaseCurve->Modify();

	SetEaseCurveTangents_Internal(InTangents, InOperation, bInBroadcastUpdate);

	if (bInSetSequencerTangents)
	{
		SetSequencerKeySelectionTangents(InTangents, InOperation);
	}

	KeyCache = ReadKeySelection();

	// The tool's own writes raise no data change the refresh listens for, so the interpolation the keys now play is drawn here
	if (bInSetSequencerTangents)
	{
		ShowPlayedInterpMode(GetEaseCurveTangents());
	}
}

void FEaseCurveTool::ResetEaseCurveTangents(const EEaseCurveToolOperation InOperation)
{
	FText TransactionText;

	switch (InOperation)
	{
	case EEaseCurveToolOperation::InOut:
		TransactionText = LOCTEXT("ResetTangents", "Reset Tangents");
		break;
	case EEaseCurveToolOperation::In:
		TransactionText = LOCTEXT("ResetEndTangents", "Reset End Tangents");
		break;
	case EEaseCurveToolOperation::Out:
		TransactionText = LOCTEXT("ResetStartTangents", "Reset Start Tangents");
		break;
	}

	const FScopedTransaction Transaction(TransactionText);
	EaseCurve->ModifyOwner();

	const FEaseCurveTangents ZeroTangents;
	SetEaseCurveTangents(ZeroTangents, InOperation, /*bInBroadcastUpdate=*/true, /*bInSetSequencerTangents=*/true, TransactionText);

	// Update ease curve combobox widget and zoom graph editor
	ForEachToolWidget([&ZeroTangents, InOperation](SEaseCurveTool& InToolWidget)
		{
			InToolWidget.SetTangents(ZeroTangents, InOperation, /*bInSetEaseCurve=*/false, /*bInBroadcastUpdate=*/false, /*bInSetSequencerTangents=*/false);
		});
}

void FEaseCurveTool::FlattenOrStraightenTangents(const EEaseCurveToolOperation InOperation, const bool bInFlattenTangents)
{
	FText TransactionText;
	if (bInFlattenTangents)
	{
		switch (InOperation)
		{
		case EEaseCurveToolOperation::InOut:
			TransactionText = LOCTEXT("FlattenTangents", "Flatten Tangents");
			break;
		case EEaseCurveToolOperation::In:
			TransactionText = LOCTEXT("FlattenEndTangents", "Flatten End Tangents");
			break;
		case EEaseCurveToolOperation::Out:
			TransactionText = LOCTEXT("FlattenStartTangents", "Flatten Start Tangents");
			break;
		}
	}
	else
	{
		switch (InOperation)
		{
		case EEaseCurveToolOperation::InOut:
			TransactionText = LOCTEXT("StraightenTangents", "Straighten Tangents");
			break;
		case EEaseCurveToolOperation::In:
			TransactionText = LOCTEXT("StraightenEndTangents", "Straighten End Tangents");
			break;
		case EEaseCurveToolOperation::Out:
			TransactionText = LOCTEXT("StraightenStartTangents", "Straighten Start Tangents");
			break;
		}
	}
	const FScopedTransaction Transaction(TransactionText);
	EaseCurve->ModifyOwner();

	if (InOperation == EEaseCurveToolOperation::Out || InOperation == EEaseCurveToolOperation::InOut)
	{
		EaseCurve->FlattenOrStraightenTangents(EaseCurve->GetStartKeyHandle(), bInFlattenTangents);
	}
	if (InOperation == EEaseCurveToolOperation::In || InOperation == EEaseCurveToolOperation::InOut)
	{
		EaseCurve->FlattenOrStraightenTangents(EaseCurve->GetEndKeyHandle(), bInFlattenTangents);
	}

	const FEaseCurveTangents NewTangents = EaseCurve->GetTangents();
	SetEaseCurveTangents(NewTangents, InOperation, /*bInBroadcastUpdate=*/true, /*bInSetSequencerTangents=*/true, TransactionText);

	// Update ease curve combobox widget and zoom graph editor
	ForEachToolWidget([&NewTangents, InOperation](SEaseCurveTool& InToolWidget)
		{
			InToolWidget.SetTangents(NewTangents, InOperation, /*bInSetEaseCurve=*/false, /*bInBroadcastUpdate=*/false, /*bInSetSequencerTangents=*/false);
		});
}

bool FEaseCurveTool::CanApplyQuickEaseToSequencerKeySelections() const
{
	FEaseCurveTangents Tangents;
	return FEaseCurveTangents::FromString(ToolSettings->GetQuickEaseTangents(), Tangents);
}

void FEaseCurveTool::ApplyQuickEaseToSequencerKeySelections(const EEaseCurveToolOperation InOperation)
{
	FEaseCurveTangents Tangents;
	if (!FEaseCurveTangents::FromString(ToolSettings->GetQuickEaseTangents(), Tangents))
	{
		UE_LOGF(LogTemp, Warning, "Ease curve tool failed to apply quick ease tangents: "
			"Could not parse configured quick ease tangent string.");
		return;
	}

	SetEaseCurveTangents(Tangents, InOperation, /*bInBroadcastUpdate=*/true, /*bInSetSequencerTangents=*/true);

	// Update ease curve combobox widget and zoom graph editor
	ForEachToolWidget([&Tangents, InOperation](SEaseCurveTool& InToolWidget)
		{
			InToolWidget.SetTangents(Tangents, InOperation, /*bInSetEaseCurve=*/false, /*bInBroadcastUpdate=*/false, /*bInSetSequencerTangents=*/false);
		});

	if (FEngineAnalytics::IsAvailable())
	{
		FString ParamValue;
		switch (InOperation)
		{
		case EEaseCurveToolOperation::InOut:
			ParamValue = TEXT("InOut");
			break;
		case EEaseCurveToolOperation::In:
			ParamValue = TEXT("In");
			break;
		case EEaseCurveToolOperation::Out:
			ParamValue = TEXT("Out");
			break;
		}
		FEngineAnalytics::GetProvider().RecordEvent(TEXT("Editor.Usage.EaseCurveTool"), TEXT("QuickEase"), ParamValue);
	}
}

void FEaseCurveTool::SetSequencerKeySelectionTangents(const FEaseCurveTangents& InTangents, const EEaseCurveToolOperation InOperation)
{
	KeyCache = ReadKeySelection();

	if (KeyCache.GetTotalSelectedKeys() == 0)
	{
		return;
	}

	KeyCache.SetTangents(InTangents, InOperation, GetDisplayRate(), GetTickResolution(), GetAutoFlipTangents());
}

FEaseCurveKeySelection FEaseCurveTool::ReadKeySelection() const
{
	return FEaseCurveKeySelection(SequencerWeak.Pin());
}

bool FEaseCurveTool::ApplyTangentsToKeySelection(const FEaseCurveKeySelection& InSelection
	, const FEaseCurveTangents& InTangents, const EEaseCurveToolOperation InOperation)
{
	// The caller's read rather than a fresh one, so the keys written are the keys it checked
	KeyCache = InSelection;

	if (!EaseCurve || !KeyCache.CanEase())
	{
		return false;
	}

	// One transaction for the keys and the graph, which the two calls below join instead of opening their own
	const FText TransactionText = LOCTEXT("ApplyTangentsToKeySelection", "Apply Ease Curve Tangents");
	const FScopedTransaction Transaction(TransactionText, !GIsTransacting);

	KeyCache.SetTangents(InTangents, InOperation, GetDisplayRate(), GetTickResolution(), GetAutoFlipTangents());

	// Not SetEaseCurveTangents(), which skips tangents the graph already shows
	SetEaseCurveTangentsTransacted(InTangents, InOperation, /*bInBroadcastUpdate=*/true, /*bInSetSequencerTangents=*/false, TransactionText);

	// Shown from the keys rather than from InTangents, because an In or Out apply writes only one side of them and the
	// widgets would otherwise show a value no key carries
	UpdateEaseCurveFromKeyCache();

	return true;
}

void FEaseCurveTool::UpdateEaseCurveFromKeySelections()
{
	bRefreshForKeySelectionChange = false;

	const TSharedPtr<ISequencer> Sequencer = SequencerWeak.Pin();
	if (!Sequencer.IsValid() || !IsValid(EaseCurve))
	{
		return;
	}

	KeyCache = FEaseCurveKeySelection(Sequencer);
	UpdateEaseCurveFromKeyCache();
}

FEaseCurveTangents FEaseCurveTool::GetAverageTangentsFromKeyCache()
{
	return KeyCache.AverageTangents(GetDisplayRate()
		, GetTickResolution(), GetAutoFlipTangents());
}

void FEaseCurveTool::UpdateEaseCurveFromKeyCache()
{
	const FEaseCurveTangents AverageTangents = GetAverageTangentsFromKeyCache();

	// Display state the next refresh recomputes, so it is set without a transaction and selecting keys adds no undo entry. A
	// user edit records the graph through SetEaseCurveTangents before the keys, and the refresh it ends with lands in that
	// transaction with it.
	if (AverageTangents != GetEaseCurveTangents())
	{
		SetEaseCurveTangents_Internal(AverageTangents, EEaseCurveToolOperation::InOut, /*bInBroadcastUpdate=*/true);
	}

	ShowPlayedInterpMode(AverageTangents);

	// Update the preset combo box widget
	ForEachToolWidget([&AverageTangents](SEaseCurveTool& InToolWidget)
		{
			InToolWidget.SetTangents(AverageTangents, EEaseCurveToolOperation::InOut
				, /*bInSetEaseCurve=*/false, /*bInBroadcastUpdate=*/false, /*bInSetSequencerTangents*/false);
		});
}

void FEaseCurveTool::ShowPlayedInterpMode(const FEaseCurveTangents& InTangents)
{
	// The graph draws the interpolation the channel plays between each selected key and the next, a step for constant keys
	// and a line for linear ones, which an ease on those keys would not change. The tangent setters draw the cubic ease by
	// themselves, apart from a refresh whose tangents already match the graph and skip it and an ease in, which sets the end
	// key alone, so those cases are drawn here. With no key to read, the graph goes back to the ease it draws by default.
	const ERichCurveInterpMode InterpMode = KeyCache.GetPlayedInterpMode().Get(RCIM_Cubic);
	if (EaseCurve->FloatCurve.GetKeyInterpMode(EaseCurve->GetStartKeyHandle()) == InterpMode)
	{
		return;
	}

	if (InterpMode == RCIM_Cubic)
	{
		EaseCurve->SetTangents(InTangents);
	}
	else
	{
		EaseCurve->SetInterpMode(InterpMode, RCTM_Auto);
	}

	EaseCurve->BroadcastUpdate();
}

UCurveBase* FEaseCurveTool::CreateCurveAsset() const
{
	FAssetToolsModule* const AssetToolsModule = FModuleManager::GetModulePtr<FAssetToolsModule>(TEXT("AssetTools"));
	if (!AssetToolsModule)
	{
		return nullptr;
	}

	FString OutNewPackageName;
	FString OutNewAssetName;
	AssetToolsModule->Get().CreateUniqueAssetName(TEXT("/Game/NewCurve"), TEXT(""), OutNewPackageName, OutNewAssetName);

	const TSharedRef<SDlgPickAssetPath> NewAssetDialog =
		SNew(SDlgPickAssetPath)
		.Title(LOCTEXT("CreateExternalCurve", "Create External Curve"))
		.DefaultAssetPath(FText::FromString(OutNewPackageName));

	if (NewAssetDialog->ShowModal() != EAppReturnType::Cancel)
	{
		const FString PackageName = NewAssetDialog->GetFullAssetPath().ToString();
		const FName AssetName = FName(*NewAssetDialog->GetAssetName().ToString());

		UPackage* const Package = CreatePackage(*PackageName);
		
		// Create curve object
		UObject* NewCurveObject = nullptr;
		
		if (UCurveFactory* const CurveFactory = Cast<UCurveFactory>(NewObject<UFactory>(GetTransientPackage(), UCurveFactory::StaticClass())))
		{
			CurveFactory->CurveClass = UCurveFloat::StaticClass();
			NewCurveObject = CurveFactory->FactoryCreateNew(CurveFactory->GetSupportedClass(), Package, AssetName, RF_Public | RF_Standalone, nullptr, GWarn);
		}

		if (NewCurveObject)
		{
			UCurveBase* AssetCurve = nullptr;
			
			// Copy curve data from current curve to newly create curve
			UCurveFloat* const DestCurve = CastChecked<UCurveFloat>(NewCurveObject);
			if (EaseCurve && DestCurve)
			{
				DestCurve->bIsEventCurve = false;

				AssetCurve = DestCurve;

				for (auto It(EaseCurve->FloatCurve.GetKeyIterator()); It; ++It)
				{
					const FRichCurveKey& Key = *It;
					const FKeyHandle KeyHandle = DestCurve->FloatCurve.AddKey(Key.Time, Key.Value);
					DestCurve->FloatCurve.GetKey(KeyHandle) = Key;
				}
			}

			FAssetRegistryModule::AssetCreated(NewCurveObject);

			Package->GetOutermost()->MarkPackageDirty();

			return AssetCurve;
		}
	}

	return nullptr;
}

EEaseCurveToolOperation FEaseCurveTool::GetToolOperation() const
{
	return OperationMode;
}

void FEaseCurveTool::SetToolOperation(const EEaseCurveToolOperation InNewOperation)
{
	OperationMode = InNewOperation;
}

bool FEaseCurveTool::IsToolOperation(const EEaseCurveToolOperation InNewOperation) const
{
	return OperationMode == InNewOperation;
}

bool FEaseCurveTool::CanCopyTangentsToClipboard() const
{
	return true;
}

void FEaseCurveTool::CopyTangentsToClipboard() const
{
	FPlatformApplicationMisc::ClipboardCopy(*EaseCurve->GetTangents().ToJson());

	ShowNotificationMessage(LOCTEXT("EaseCurveToolTangentsCopied", "Ease Curve Tool Tangents Copied!"));
}

bool FEaseCurveTool::CanPasteTangentsFromClipboard() const
{
	FEaseCurveTangents Tangents;
	return TangentsFromClipboardPaste(Tangents);
}

void FEaseCurveTool::PasteTangentsFromClipboard() const
{
	FEaseCurveTangents Tangents;
	if (TangentsFromClipboardPaste(Tangents))
	{
		EaseCurve->SetTangents(Tangents);
	}
}

bool FEaseCurveTool::TangentsFromClipboardPaste(FEaseCurveTangents& OutTangents)
{
	FString ClipboardString;
	FPlatformApplicationMisc::ClipboardPaste(ClipboardString);

	// Expects four comma separated cubic bezier points that define the curve
	return FEaseCurveTangents::FromString(ClipboardString, OutTangents);
}

bool FEaseCurveTool::IsKeyInterpMode(const ERichCurveInterpMode InInterpMode, const ERichCurveTangentMode InTangentMode) const
{
	const FKeyHandle StartKeyHandle = EaseCurve->GetStartKeyHandle();
	return (EaseCurve->FloatCurve.GetKeyInterpMode(StartKeyHandle) == InInterpMode
		&& EaseCurve->FloatCurve.GetKeyTangentMode(StartKeyHandle) == InTangentMode);
}

void FEaseCurveTool::SetKeyInterpMode(const ERichCurveInterpMode InInterpMode, const ERichCurveTangentMode InTangentMode) const
{
	const FKeyHandle StartKeyHandle = EaseCurve->GetStartKeyHandle();

	const FScopedTransaction Transaction(LOCTEXT("CurveEditor_SetInterpolationMode", "Select Interpolation Mode"));
	EaseCurve->ModifyOwner();

	EaseCurve->FloatCurve.SetKeyInterpMode(StartKeyHandle, InInterpMode);
	EaseCurve->FloatCurve.SetKeyTangentMode(StartKeyHandle, InTangentMode);

	if (InInterpMode != ERichCurveInterpMode::RCIM_Cubic)
	{
		FRichCurveKey& StartKey = EaseCurve->GetStartKey();
		StartKey.LeaveTangentWeight = 0.f;
		
		FRichCurveKey& EndKey = EaseCurve->GetEndKey();
		EndKey.ArriveTangentWeight = 0.f;
	}

	TArray<FRichCurveEditInfo> ChangedCurveEditInfos;
	ChangedCurveEditInfos.Add(FRichCurveEditInfo(&EaseCurve->FloatCurve));
	EaseCurve->OnCurveChanged(ChangedCurveEditInfos);
}

void FEaseCurveTool::BeginTransaction(const FText& InDescription) const
{
	if (GEditor)
	{
		EaseCurve->ModifyOwnerChange();

		GEditor->BeginTransaction(InDescription);
	}
}

void FEaseCurveTool::EndTransaction() const
{
	if (GEditor)
	{
		GEditor->EndTransaction();
	}
}

void FEaseCurveTool::PostUndo(const bool bInSuccess)
{
	UpdateEaseCurveFromKeySelections();
}

void FEaseCurveTool::PostRedo(const bool bInSuccess)
{
	UpdateEaseCurveFromKeySelections();
}

bool FEaseCurveTool::IsTickable() const
{
	return true;
}

ETickableTickType FEaseCurveTool::GetTickableTickType() const
{
	return ETickableTickType::Always;
}

TStatId FEaseCurveTool::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(FEaseCurveTool, STATGROUP_Tickables);
}

void FEaseCurveTool::Tick(float InDeltaTime)
{
	ToolTab->SavePendingToolTabClose();

	if (bRefreshForKeySelectionChange)
	{
		UpdateEaseCurveFromKeySelections();
	}
}

void FEaseCurveTool::OpenToolSettings() const
{
	if (ISettingsModule* const SettingsModule = FModuleManager::GetModulePtr<ISettingsModule>(TEXT("Settings")))
	{
		SettingsModule->ShowViewer(ToolSettings->GetContainerName(), ToolSettings->GetCategoryName(), ToolSettings->GetSectionName());
	}
}

FFrameRate FEaseCurveTool::GetTickResolution() const
{
	if (const TSharedPtr<ISequencer> Sequencer = SequencerWeak.Pin())
	{
		return Sequencer->GetFocusedTickResolution();
	}

	return FFrameRate();
}

FFrameRate FEaseCurveTool::GetDisplayRate() const
{
	if (const TSharedPtr<ISequencer> Sequencer = SequencerWeak.Pin())
	{
		return Sequencer->GetFocusedDisplayRate();
	}
	return FFrameRate();
}

void FEaseCurveTool::ShowNotificationMessage(const FText& InMessageText)
{
	FNotificationInfo Info(InMessageText);
	Info.ExpireDuration = 3.0f;
	FSlateNotificationManager::Get().AddNotification(Info);
}

void FEaseCurveTool::RecordPresetAnalytics(const TSharedPtr<FEaseCurvePreset>& InPreset, const FString& InLocation)
{
	if (!FEngineAnalytics::IsAvailable() || !InPreset.IsValid())
	{
		return;
	}

	// Only send analytics for default presets
	const TArray<FEaseCurvePreset> DefaultPresets = UEaseCurveLibrary::GetDefaultPresets();

	if (DefaultPresets.Contains(*InPreset))
	{
		TArray<FAnalyticsEventAttribute> Attributes;
		Attributes.Emplace(TEXT("Category"), InPreset->Category.ToString());
		Attributes.Emplace(TEXT("Name"), InPreset->Name.ToString());
		Attributes.Emplace(TEXT("Location"), InLocation);

		FEngineAnalytics::GetProvider().RecordEvent(TEXT("Editor.Usage.EaseCurveTool.SetTangentsPreset"), Attributes);
	}
}

bool FEaseCurveTool::HasCachedKeysToEase() const
{
	return KeyCache.HasCachedKeysToEase();
}

EEaseCurveToolError FEaseCurveTool::GetSelectionError() const
{
	return KeyCache.GetSelectionError();
}

FText FEaseCurveTool::GetSelectionErrorText() const
{
	switch (GetSelectionError())
	{
	case EEaseCurveToolError::None:
		return FText::GetEmpty();
	case EEaseCurveToolError::LastKey:
		return LOCTEXT("LastSelectedKey", "No next key to ease to!");
	case EEaseCurveToolError::SameValues:
		return LOCTEXT("EqualValueKeys", "No different key values!");
	case EEaseCurveToolError::NoWeightedBrokenCubicTangents:
		return LOCTEXT("NoEaseCurve", "No weighted, broken, cubic tangents!");
	}
	return FText::GetEmpty();
}

bool FEaseCurveTool::IsCurveEditorSelection() const
{
	return KeyCache.IsCurveEditorSelection();
}

void FEaseCurveTool::ApplyTangents()
{
	SetEaseCurveTangents(GetEaseCurveTangents(), GetToolOperation(), /*bInBroadcastUpdate=*/true, /*bInSetSequencerTangents=*/true);
}

void FEaseCurveTool::ZoomToFit()
{
	ForEachToolWidget([](SEaseCurveTool& InToolWidget)
		{
			InToolWidget.ZoomToFit();
		});
}

TSharedPtr<FUICommandList> FEaseCurveTool::GetCommandList() const
{
	return CommandList;
}

void FEaseCurveTool::BindCommands()
{
	const FEaseCurveToolCommands& EaseCurveToolCommands = FEaseCurveToolCommands::Get();

	CommandList->MapAction(EaseCurveToolCommands.ToggleToolTabVisible
		, FExecuteAction::CreateSP(this, &FEaseCurveTool::ToggleToolTabVisible)
		, FCanExecuteAction()
		, FIsActionChecked::CreateSP(this, &FEaseCurveTool::IsToolTabVisible));

	CommandList->MapAction(EaseCurveToolCommands.OpenToolSettings
		, FExecuteAction::CreateSP(this, &FEaseCurveTool::OpenToolSettings));

	CommandList->MapAction(EaseCurveToolCommands.Refresh
		, FExecuteAction::CreateSP(this, &FEaseCurveTool::UpdateEaseCurveFromKeySelections));
	
	CommandList->MapAction(EaseCurveToolCommands.Apply
		, FExecuteAction::CreateSP(this, &FEaseCurveTool::ApplyTangents));

	CommandList->MapAction(EaseCurveToolCommands.ZoomToFit
		, FExecuteAction::CreateSP(this, &FEaseCurveTool::ZoomToFit));

	CommandList->MapAction(EaseCurveToolCommands.ToggleGridSnap
		, FExecuteAction::CreateSP(this, &FEaseCurveTool::ToggleGridSnap)
		, FCanExecuteAction()
		, FIsActionChecked::CreateSP(this, &FEaseCurveTool::GetGridSnap));

	CommandList->MapAction(EaseCurveToolCommands.ToggleAutoFlipTangents
		, FExecuteAction::CreateSP(this, &FEaseCurveTool::ToggleAutoFlipTangents)
		, FCanExecuteAction()
		, FIsActionChecked::CreateSP(this, &FEaseCurveTool::GetAutoFlipTangents));

	CommandList->MapAction(EaseCurveToolCommands.ToggleAutoZoomToFit
		, FExecuteAction::CreateSP(this, &FEaseCurveTool::ToggleAutoZoomToFit)
		, FCanExecuteAction()
		, FIsActionChecked::CreateSP(this, &FEaseCurveTool::GetAutoZoomToFit));

	CommandList->MapAction(EaseCurveToolCommands.SetOperationToEaseOut
		, FExecuteAction::CreateSP(this, &FEaseCurveTool::SetToolOperation, EEaseCurveToolOperation::Out)
		, FCanExecuteAction()
		, FIsActionChecked::CreateSP(this, &FEaseCurveTool::IsToolOperation, EEaseCurveToolOperation::Out));

	CommandList->MapAction(EaseCurveToolCommands.SetOperationToEaseInOut
		, FExecuteAction::CreateSP(this, &FEaseCurveTool::SetToolOperation, EEaseCurveToolOperation::InOut)
		, FCanExecuteAction()
		, FIsActionChecked::CreateSP(this, &FEaseCurveTool::IsToolOperation, EEaseCurveToolOperation::InOut));

	CommandList->MapAction(EaseCurveToolCommands.SetOperationToEaseIn
		, FExecuteAction::CreateSP(this, &FEaseCurveTool::SetToolOperation, EEaseCurveToolOperation::In)
		, FCanExecuteAction()
		, FIsActionChecked::CreateSP(this, &FEaseCurveTool::IsToolOperation, EEaseCurveToolOperation::In));

	CommandList->MapAction(EaseCurveToolCommands.QuickEase
		, FExecuteAction::CreateSP(this, &FEaseCurveTool::ApplyQuickEaseToSequencerKeySelections, EEaseCurveToolOperation::InOut)
		, FCanExecuteAction::CreateSP(this, &FEaseCurveTool::CanApplyQuickEaseToSequencerKeySelections));

	CommandList->MapAction(EaseCurveToolCommands.QuickEaseIn
		, FExecuteAction::CreateSP(this, &FEaseCurveTool::ApplyQuickEaseToSequencerKeySelections, EEaseCurveToolOperation::In)
		, FCanExecuteAction::CreateSP(this, &FEaseCurveTool::CanApplyQuickEaseToSequencerKeySelections));

	CommandList->MapAction(EaseCurveToolCommands.QuickEaseOut
		, FExecuteAction::CreateSP(this, &FEaseCurveTool::ApplyQuickEaseToSequencerKeySelections, EEaseCurveToolOperation::Out)
		, FCanExecuteAction::CreateSP(this, &FEaseCurveTool::CanApplyQuickEaseToSequencerKeySelections));

	CommandList->MapAction(EaseCurveToolCommands.ResetTangents
		, FExecuteAction::CreateSP(this, &FEaseCurveTool::ResetEaseCurveTangents, EEaseCurveToolOperation::InOut));

	CommandList->MapAction(EaseCurveToolCommands.ResetStartTangent
		, FExecuteAction::CreateSP(this, &FEaseCurveTool::ResetEaseCurveTangents, EEaseCurveToolOperation::Out));

	CommandList->MapAction(EaseCurveToolCommands.ResetEndTangent
		, FExecuteAction::CreateSP(this, &FEaseCurveTool::ResetEaseCurveTangents, EEaseCurveToolOperation::In));

	CommandList->MapAction(EaseCurveToolCommands.FlattenTangents
		, FExecuteAction::CreateSP(this, &FEaseCurveTool::FlattenOrStraightenTangents, EEaseCurveToolOperation::InOut, true));

	CommandList->MapAction(EaseCurveToolCommands.FlattenStartTangent
		, FExecuteAction::CreateSP(this, &FEaseCurveTool::FlattenOrStraightenTangents, EEaseCurveToolOperation::Out, true));

	CommandList->MapAction(EaseCurveToolCommands.FlattenEndTangent
		, FExecuteAction::CreateSP(this, &FEaseCurveTool::FlattenOrStraightenTangents, EEaseCurveToolOperation::In, true));

	CommandList->MapAction(EaseCurveToolCommands.StraightenTangents
		, FExecuteAction::CreateSP(this, &FEaseCurveTool::FlattenOrStraightenTangents, EEaseCurveToolOperation::InOut, false));

	CommandList->MapAction(EaseCurveToolCommands.StraightenStartTangent
		, FExecuteAction::CreateSP(this, &FEaseCurveTool::FlattenOrStraightenTangents, EEaseCurveToolOperation::Out, false));

	CommandList->MapAction(EaseCurveToolCommands.StraightenEndTangent
		, FExecuteAction::CreateSP(this, &FEaseCurveTool::FlattenOrStraightenTangents, EEaseCurveToolOperation::In, false));

	CommandList->MapAction(EaseCurveToolCommands.CopyTangents
		, FExecuteAction::CreateSP(this, &FEaseCurveTool::CopyTangentsToClipboard)
		, FCanExecuteAction::CreateSP(this, &FEaseCurveTool::CanCopyTangentsToClipboard));

	CommandList->MapAction(EaseCurveToolCommands.PasteTangents
		, FExecuteAction::CreateSP(this, &FEaseCurveTool::PasteTangentsFromClipboard)
		, FCanExecuteAction::CreateSP(this, &FEaseCurveTool::CanPasteTangentsFromClipboard));

	CommandList->MapAction(EaseCurveToolCommands.CreateExternalCurveAsset
		, FExecuteAction::CreateSPLambda(this, [this]()
			{
				CreateCurveAsset();
			})
		, FCanExecuteAction());

	CommandList->MapAction(EaseCurveToolCommands.SetKeyInterpConstant,
		FExecuteAction::CreateSP(this, &FEaseCurveTool::SetKeyInterpMode, RCIM_Constant, RCTM_Auto),
		FCanExecuteAction(),
		FIsActionChecked::CreateSP(this, &FEaseCurveTool::IsKeyInterpMode, RCIM_Constant, RCTM_Auto));

	CommandList->MapAction(EaseCurveToolCommands.SetKeyInterpLinear,
		FExecuteAction::CreateSP(this, &FEaseCurveTool::SetKeyInterpMode, RCIM_Linear, RCTM_Auto),
		FCanExecuteAction(),
		FIsActionChecked::CreateSP(this, &FEaseCurveTool::IsKeyInterpMode, RCIM_Linear, RCTM_Auto));

	CommandList->MapAction(EaseCurveToolCommands.SetKeyInterpCubicAuto,
		FExecuteAction::CreateSP(this, &FEaseCurveTool::SetKeyInterpMode, RCIM_Cubic, RCTM_Auto),
		FCanExecuteAction(),
		FIsActionChecked::CreateSP(this, &FEaseCurveTool::IsKeyInterpMode, RCIM_Cubic, RCTM_Auto));

	CommandList->MapAction(EaseCurveToolCommands.SetKeyInterpCubicSmartAuto,
		FExecuteAction::CreateSP(this, &FEaseCurveTool::SetKeyInterpMode, RCIM_Cubic, RCTM_SmartAuto),
		FCanExecuteAction(),
		FIsActionChecked::CreateSP(this, &FEaseCurveTool::IsKeyInterpMode, RCIM_Cubic, RCTM_SmartAuto));

	CommandList->MapAction(EaseCurveToolCommands.SetKeyInterpCubicUser,
		FExecuteAction::CreateSP(this, &FEaseCurveTool::SetKeyInterpMode, RCIM_Cubic, RCTM_User),
		FCanExecuteAction(),
		FIsActionChecked::CreateSP(this, &FEaseCurveTool::IsKeyInterpMode, RCIM_Cubic, RCTM_User));

	CommandList->MapAction(EaseCurveToolCommands.SetKeyInterpCubicBreak,
		FExecuteAction::CreateSP(this, &FEaseCurveTool::SetKeyInterpMode, RCIM_Cubic, RCTM_Break),
		FCanExecuteAction(),
		FIsActionChecked::CreateSP(this, &FEaseCurveTool::IsKeyInterpMode, RCIM_Cubic, RCTM_Break));
}

} // namespace UE::EaseCurveTool

#undef LOCTEXT_NAMESPACE
