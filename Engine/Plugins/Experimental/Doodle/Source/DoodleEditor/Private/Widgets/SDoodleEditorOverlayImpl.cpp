// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SDoodleEditorOverlayImpl.h"
#include "Algo/AnyOf.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "DoodleEditorAnalytics.h"
#include "DoodleEditorCommands.h"
#include "DoodleEditorSettings.h"
#include "DoodleEditorToolbox.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Commands/GenericCommands.h"
#include "Framework/Commands/InputChord.h"
#include "Framework/Commands/UICommandInfo.h"
#include "Framework/Commands/UICommandList.h"
#include "Input/Events.h"
#include "InputCoreTypes.h"
#include "Math/IntPoint.h"
#include "Modes/DoodleEditorContext.h"
#include "Modes/DoodleEditorDefaultMode.h"
#include "Modes/DoodleEditorModeRegistry.h"
#include "Templates/Function.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SConstraintCanvas.h"
#include "Widgets/SNullWidget.h"

namespace UE::Doodle
{
namespace Private
{
namespace
{

/** Determines whether the key event triggers one of the editor commands the overlay lets through, while it consumes every other key */
bool IsPassThroughCommandKey(const FKeyEvent& InKeyEvent)
{
	const FGenericCommands& GenericCommands = FGenericCommands::Get();

	const TSharedPtr<FUICommandInfo> PassThroughCommands[] =
	{
		GenericCommands.Undo,
		GenericCommands.Redo,
	};

	const FInputChord Chord(InKeyEvent.GetKey(), InKeyEvent.IsShiftDown(), InKeyEvent.IsControlDown(), InKeyEvent.IsAltDown(), InKeyEvent.IsCommandDown());

	return Algo::AnyOf(PassThroughCommands,
		[&Chord](const TSharedPtr<FUICommandInfo>& InCommand)
		{
			return InCommand->HasActiveChord(Chord);
		});
}

/** Returns true if the button pans the drawings */
bool IsPanButton(const FKey& InButton)
{
	return InButton == EKeys::RightMouseButton || InButton == EKeys::MiddleMouseButton;
}

/** The context for an overlay with no host, such as the debug tab. The overlay zooms and pans its drawings itself. */
class FDefaultContext : public IEditorContext
{
public:
	FDefaultContext()
		: ViewRect(MakeShared<FViewRect>())
	{
	}

	TSharedRef<FViewRect> GetDefaultViewRect() const
	{
		return ViewRect;
	}

	//~ Begin IEditorContext
	virtual UObject* GetProviderScope() const override
	{
		return nullptr;
	}
	virtual ESizeMode GetSizeMode() const override
	{
		return ESizeMode::Fit;
	}
	virtual TOptional<FViewRect> GetViewRect() const override
	{
		return *ViewRect;
	}
	virtual TOptional<FIntPoint> GetCaptureSize() const override
	{
		return {};
	}
	virtual bool CaptureImage(TFunctionRef<void(FImageView)> InFunc) const override
	{
		return false;
	}
	virtual FString GetDescription() const override
	{
		return FString();
	}
	//~ End IEditorContext

protected:
	//~ Begin IEditorContext
	virtual UObject* OnFindContextObject(UClass* InContextObjectClass) const override
	{
		return nullptr;
	}
	//~ End IEditorContext

private:
	/** The rect the drawings are placed in. Zoom and pan change it. */
	TSharedRef<FViewRect> ViewRect;
};

} // Anonymous namespace
} // Private

TSharedRef<SEditorOverlay> SEditorOverlay::New()
{
	return MakeShared<SEditorOverlayImpl>();
}

SEditorOverlayImpl::SEditorOverlayImpl()
	: CommandList(MakeShared<FUICommandList>())
	, Toolbox(MakeShared<FEditorToolbox>())
{
}

SEditorOverlayImpl::~SEditorOverlayImpl()
{
	if (FModeRegistry* const ModeRegistry = FModeRegistry::GetPtr())
	{
		ModeRegistry->OnModeUnregistered().Remove(OnModeUnregisteredHandle);
	}
	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().OnFocusChanging().Remove(OnFocusChangingHandle);
	}
	if (ActiveMode.IsValid())
	{
		ActiveMode->Exit();
	}
}

void SEditorOverlayImpl::Construct(const FArguments& InArgs)
{
	if (InArgs._Context.IsValid())
	{
		OverlayContext = InArgs._Context;
	}
	else
	{
		TSharedRef<Private::FDefaultContext> DefaultContext = MakeShared<Private::FDefaultContext>();
		DefaultViewRectWeak = DefaultContext->GetDefaultViewRect();
		OverlayContext = MoveTemp(DefaultContext);
	}
	OnRequestExitDelegate = InArgs._OnRequestExit;

	Analytics::RecordStarted(OverlayContext->GetDescription());

	Toolbox->Initialize(SharedThis(this));

	if (FModeRegistry* const ModeRegistry = FModeRegistry::GetPtr())
	{
		OnModeUnregisteredHandle = ModeRegistry->OnModeUnregistered().AddSP(this, &SEditorOverlayImpl::HandleModeUnregistered);
	}

	if (FSlateApplication::IsInitialized())
	{
		OnFocusChangingHandle = FSlateApplication::Get().OnFocusChanging().AddSP(this, &SEditorOverlayImpl::HandleFocusChanging);
	}

	ChildSlot
	[
		SNew(SConstraintCanvas)
		+ SConstraintCanvas::Slot()
		.Anchors(FAnchors(0.f, 0.f, 1.f, 1.f)) // Anchor to full screen
		.Offset(FMargin(0.f))
		.ZOrder(0)
		[
			SAssignNew(ContentBox, SBox)
		]
		+ SConstraintCanvas::Slot()
		.Anchors(FAnchors(0.f, 1.f, 1.f, 1.f)) // Anchor to bottom center of the space
		.Alignment(FVector2D(0.5, 1.0)) // Pivot at the bottom center
		.Offset(FMargin(0.f, -16.f, 0.f, 0.f)) // Pad toolbox from bottom edge
		.AutoSize(true)
		.ZOrder(1)
		[
			SAssignNew(ToolboxBox, SBox)
			.VAlign(VAlign_Center)
			.HAlign(HAlign_Center)
		]
	];

	const TSharedPtr<FMode> DefaultMode = ActivateModeInternal(TModeTraits<FDefaultMode>::GetModeName(), /*bInSaveAsLastMode*/false);
	if (!DefaultMode.IsValid())
	{
		ClearActiveMode();
	}
}

TSharedPtr<FMode> SEditorOverlayImpl::ActivateMode(FName InModeName)
{
	return ActivateModeInternal(InModeName, /*bInSaveAsLastMode*/true);
}

TSharedPtr<FMode> SEditorOverlayImpl::ActivateModeInternal(FName InModeName, bool bInSaveAsLastMode)
{
	TSharedPtr<FMode> Mode = CastActiveMode(InModeName);
	if (!Mode.IsValid())
	{
		Mode = FindOrCreateMode(InModeName);
		if (!Mode.IsValid())
		{
			return nullptr;
		}
		SetActiveMode(Mode.ToSharedRef());
	}

	if (bInSaveAsLastMode)
	{
		if (UDoodleEditorSettings* const Settings = GetMutableDefault<UDoodleEditorSettings>())
		{
			Settings->SetLastModeName(*OverlayContext, InModeName);
		}
	}
	return Mode;
}

void SEditorOverlayImpl::CycleMode()
{
	const FModeRegistry* const ModeRegistry = FModeRegistry::GetPtr();
	if (!ModeRegistry)
	{
		return;
	}

	const TArray<FName> ModeNames = ModeRegistry->GetSupportedModeNames(*OverlayContext);
	if (ModeNames.IsEmpty())
	{
		return;
	}

	const int32 ActiveIndex = ActiveMode.IsValid()
		? ModeNames.IndexOfByKey(ActiveMode->GetModeName())
		: INDEX_NONE;

	ActivateMode(ModeNames[(ActiveIndex + 1) % ModeNames.Num()]);
	RequestKeyboardFocus();
}

TSharedPtr<FMode> SEditorOverlayImpl::FindMode(FName InModeName) const
{
	if (const TSharedRef<FMode>* const CreatedMode = Modes.Find(InModeName))
	{
		return *CreatedMode;
	}
	return nullptr;
}

TSharedPtr<FMode> SEditorOverlayImpl::FindOrCreateMode(FName InModeName)
{
	if (TSharedPtr<FMode> CreatedMode = FindMode(InModeName))
	{
		return CreatedMode;
	}

	const FModeRegistry* const ModeRegistry = FModeRegistry::GetPtr();
	if (!ModeRegistry)
	{
		return nullptr;
	}

	const TSharedPtr<FMode> Mode = ModeRegistry->CreateMode(InModeName, *OverlayContext);
	if (!Mode.IsValid())
	{
		return nullptr;
	}

	Mode->Initialize(InModeName, OverlayContext.ToSharedRef());
	Modes.Add(InModeName, Mode.ToSharedRef());
	return Mode;
}

void SEditorOverlayImpl::SetActiveMode(TSharedRef<FMode> InMode)
{
	if (ActiveMode.IsValid())
	{
		ActiveMode->Exit();
	}

	ActiveMode = InMode;

	RebuildCommandList();

	ContentBox->SetContent(InMode->GetWidget());
	RebuildToolboxWidget();

	InMode->Enter();
}

void SEditorOverlayImpl::ClearActiveMode()
{
	if (ActiveMode.IsValid())
	{
		ActiveMode->Exit();
		ActiveMode.Reset();
	}

	RebuildCommandList();

	ContentBox->SetContent(SNullWidget::NullWidget);
	RebuildToolboxWidget();
}

void SEditorOverlayImpl::RebuildCommandList()
{
	const FEditorCommands& Commands = FEditorCommands::Get();

	CommandList = MakeShared<FUICommandList>();

	CommandList->MapAction(Commands.Exit
		, FExecuteAction::CreateSPLambda(this, [this]()
		{
			OnRequestExitDelegate.ExecuteIfBound(SharedThis(this));
		}));

	CommandList->MapAction(Commands.CycleMode, FExecuteAction::CreateSP(this, &SEditorOverlayImpl::CycleMode));

	if (ActiveMode.IsValid())
	{
		CommandList->Append(ActiveMode->GetCommandList());
	}
}

void SEditorOverlayImpl::RebuildToolboxWidget()
{
	ToolboxBox->SetContent(Toolbox->GenerateWidget(CommandList));
}

void SEditorOverlayImpl::HandleModeUnregistered(FName InModeName)
{
	if (CastActiveMode(InModeName).IsValid())
	{
		const FName DefaultModeName = TModeTraits<FDefaultMode>::GetModeName();
		if (InModeName == DefaultModeName || !ActivateModeInternal(DefaultModeName, /*bInSaveAsLastMode*/false).IsValid())
		{
			ClearActiveMode();
		}
	}
	Modes.Remove(InModeName);
}

void SEditorOverlayImpl::RequestKeyboardFocus()
{
	RegisterActiveTimer(0.f, FWidgetActiveTimerDelegate::CreateSP(this, &SEditorOverlayImpl::RestoreKeyboardFocus));
}

EActiveTimerReturnType SEditorOverlayImpl::RestoreKeyboardFocus(double InCurrentTime, float InDeltaTime)
{
	FSlateApplication& SlateApplication = FSlateApplication::Get();
	if (!SlateApplication.GetKeyboardFocusedWidget().IsValid())
	{
		SlateApplication.SetUserFocus(SlateApplication.GetUserIndexForKeyboard(), SharedThis(this), EFocusCause::SetDirectly);
	}
	return EActiveTimerReturnType::Stop;
}

void SEditorOverlayImpl::HandleFocusChanging(const FFocusEvent& InFocusEvent, const FWeakWidgetPath& InOldFocusPath, const TSharedPtr<SWidget>& InOldFocusedWidget, const FWidgetPath& InNewFocusPath, const TSharedPtr<SWidget>& InNewFocusedWidget)
{
	// Only a cleared focus needs taking back
	if (InNewFocusedWidget.IsValid())
	{
		return;
	}

	// Gives keyboard focus back to the overlay when the keyboard user's focus is cleared with the cursor over the overlay.
	const FSlateApplication& SlateApplication = FSlateApplication::Get();

	if (InFocusEvent.GetUser() == SlateApplication.GetUserIndexForKeyboard()
		&& GetPaintSpaceGeometry().IsUnderLocation(SlateApplication.GetCursorPos()))
	{
		RequestKeyboardFocus();
	}
}

TSharedRef<IEditorContext> SEditorOverlayImpl::GetOverlayContext() const
{
	return OverlayContext.ToSharedRef();
}

UObject* SEditorOverlayImpl::FindContextObject(UClass* InContextObjectClass) const
{
	return OverlayContext->FindContextObject(InContextObjectClass);
}

TSharedPtr<FMode> SEditorOverlayImpl::GetActiveMode() const
{
	return ActiveMode;
}

TSharedPtr<FMode> SEditorOverlayImpl::CastActiveMode(FName InModeName) const
{
	if (ActiveMode.IsValid() && ActiveMode->GetModeName() == InModeName)
	{
		return ActiveMode;
	}
	return nullptr;
}

bool SEditorOverlayImpl::SupportsKeyboardFocus() const
{
	return true;
}

FReply SEditorOverlayImpl::OnKeyChar(const FGeometry& InGeometry, const FCharacterEvent& InCharacterEvent)
{
	return GetDefaultReply();
}

FReply SEditorOverlayImpl::OnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	// A command that switches modes replaces CommandList while the old list runs it
	const TSharedRef<FUICommandList> ProcessingCommandList = CommandList;
	if (ProcessingCommandList->ProcessCommandBindings(InKeyEvent))
	{
		return FReply::Handled();
	}

	return Private::IsPassThroughCommandKey(InKeyEvent)
		? FReply::Unhandled()
		: GetDefaultReply();
}

FReply SEditorOverlayImpl::OnAnalogValueChanged(const FGeometry& InGeometry, const FAnalogInputEvent& InAnalogInputEvent)
{
	return GetDefaultReply();
}

FReply SEditorOverlayImpl::OnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (DefaultViewRectWeak.IsValid() && Private::IsPanButton(InMouseEvent.GetEffectingButton()))
	{
		LastPanPosition = FVector2f(InGeometry.AbsoluteToLocal(InMouseEvent.GetScreenSpacePosition()));
		return FReply::Handled().CaptureMouse(SharedThis(this));
	}

	return ShouldPassMouseEvent(InMouseEvent)
		? FReply::Unhandled()
		: GetDefaultReply();
}

FReply SEditorOverlayImpl::OnMouseButtonDoubleClick(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (DefaultViewRectWeak.IsValid() && Private::IsPanButton(InMouseEvent.GetEffectingButton()))
	{
		return OnMouseButtonDown(InGeometry, InMouseEvent);
	}

	return ShouldPassMouseEvent(InMouseEvent)
		? FReply::Unhandled()
		: GetDefaultReply();
}

FReply SEditorOverlayImpl::OnMouseMove(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (DefaultViewRectWeak.IsValid() && LastPanPosition.IsSet() && HasMouseCapture())
	{
		PanDefaultView(InGeometry, InMouseEvent);
		return FReply::Handled();
	}

	return ShouldPassMouseEvent(InMouseEvent)
		? FReply::Unhandled()
		: GetDefaultReply();
}

FReply SEditorOverlayImpl::OnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (DefaultViewRectWeak.IsValid() && LastPanPosition.IsSet() && Private::IsPanButton(InMouseEvent.GetEffectingButton()))
	{
		LastPanPosition.Reset();
		return FReply::Handled().ReleaseMouseCapture();
	}

	return ShouldPassMouseEvent(InMouseEvent)
		? FReply::Unhandled()
		: GetDefaultReply();
}

FReply SEditorOverlayImpl::OnMouseWheel(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (DefaultViewRectWeak.IsValid())
	{
		ZoomDefaultView(MyGeometry, MouseEvent);
		return FReply::Handled();
	}

	return OverlayContext->ShouldPassNavigationInput()
		? FReply::Unhandled()
		: GetDefaultReply();
}

void SEditorOverlayImpl::OnMouseCaptureLost(const FCaptureLostEvent& InCaptureLostEvent)
{
	LastPanPosition.Reset();
}

FReply SEditorOverlayImpl::OnTouchGesture(const FGeometry& MyGeometry, const FPointerEvent& GestureEvent)
{
	return GetDefaultReply();
}

FReply SEditorOverlayImpl::OnTouchStarted(const FGeometry& InGeometry, const FPointerEvent& InTouchEvent)
{
	return GetDefaultReply();
}

FReply SEditorOverlayImpl::OnTouchMoved(const FGeometry& InGeometry, const FPointerEvent& InTouchEvent)
{
	return GetDefaultReply();
}

FReply SEditorOverlayImpl::OnTouchEnded(const FGeometry& InGeometry, const FPointerEvent& InTouchEvent)
{
	return GetDefaultReply();
}

FReply SEditorOverlayImpl::OnTouchForceChanged(const FGeometry& InGeometry, const FPointerEvent& InTouchEvent)
{
	return GetDefaultReply();
}

FReply SEditorOverlayImpl::OnTouchFirstMove(const FGeometry& InGeometry, const FPointerEvent& InTouchEvent)
{
	return GetDefaultReply();
}

FReply SEditorOverlayImpl::OnMotionDetected(const FGeometry& InGeometry, const FMotionEvent& InMotionEvent)
{
	return GetDefaultReply();
}

FReply SEditorOverlayImpl::GetDefaultReply() const
{
	return ActiveMode.IsValid()
		? ActiveMode->GetDefaultReply()
		: FReply::Unhandled();
}

bool SEditorOverlayImpl::ShouldPassMouseEvent(const FPointerEvent& InMouseEvent) const
{
	if (!OverlayContext->ShouldPassNavigationInput())
	{
		return false;
	}

	const bool bPanButton = Private::IsPanButton(InMouseEvent.GetEffectingButton());
	const bool bPanning = InMouseEvent.IsMouseButtonDown(EKeys::RightMouseButton) || InMouseEvent.IsMouseButtonDown(EKeys::MiddleMouseButton);

	return bPanButton || bPanning;
}

void SEditorOverlayImpl::ZoomDefaultView(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	const TSharedPtr<FViewRect> ViewRect = DefaultViewRectWeak.Pin();
	if (!ViewRect.IsValid())
	{
		return;
	}

	const FVector2f LocalSize(InGeometry.GetLocalSize());
	if (LocalSize.X <= 0.f || LocalSize.Y <= 0.f)
	{
		return;
	}

	constexpr float ZoomStep = 1.1f;
	constexpr float MinScale = 0.1f;
	constexpr float MaxScale = 50.f;

	const float Scale = ViewRect->Size.X;
	const float NewScale = FMath::Clamp(Scale * FMath::Pow(ZoomStep, InMouseEvent.GetWheelDelta()), MinScale, MaxScale);
	const float Factor = NewScale / Scale;

	const FVector2f Cursor = FVector2f(InGeometry.AbsoluteToLocal(InMouseEvent.GetScreenSpacePosition())) / LocalSize;
	ViewRect->Position = Cursor - (Cursor - ViewRect->Position) * Factor;
	ViewRect->Size *= Factor;
}

void SEditorOverlayImpl::PanDefaultView(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	const FVector2f Position(InGeometry.AbsoluteToLocal(InMouseEvent.GetScreenSpacePosition()));

	if (const TSharedPtr<FViewRect> ViewRect = DefaultViewRectWeak.Pin())
	{
		const FVector2f LocalSize(InGeometry.GetLocalSize());
		if (LocalSize.X > 0.f && LocalSize.Y > 0.f)
		{
			ViewRect->Position += (Position - *LastPanPosition) / LocalSize;
		}
	}

	LastPanPosition = Position;
}

} // UE::Doodle
