// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DialogService.h"
#include "View/Widgets/ConfirmDialogWidget.h"
#include "Widgets/SWindow.h"
#include "Framework/Application/SlateApplication.h"
#include "Logging/SubmitToolLog.h"

EDialogFactoryResult FDialogService::ShowDialog(
	const FText& Title,
	const FText& Message,
	const TArray<FString>& Buttons,
	const TSharedPtr<SWidget> AdditionalContent,
	TFunction<bool(size_t)> InIsBtnEnabled)
{
	TSharedPtr<SWindow> Window = SNew(SWindow)
		.Title(Title)
		.SizingRule(ESizingRule::Autosized)
		.SupportsMaximize(false)
		.SupportsMinimize(false)
		.MinWidth(400)
		.MinHeight(1);

	EDialogFactoryResult ButtonClicked = EDialogFactoryResult::ClosedWithX;
	const FOnResult ResultsCallback = FOnResult::CreateLambda([&Window, &ButtonClicked](size_t InResult)
	{
		ButtonClicked = static_cast<EDialogFactoryResult>(InResult);
		Window->RequestDestroyWindow();
	});

	const TSharedPtr<SConfirmDialogWidget> ConfirmWidget = SNew(SConfirmDialogWidget)
		.DescriptionText(Message)
		.Buttons(Buttons)
		.ResultCallback(ResultsCallback)
		.AdditionalContent(AdditionalContent)
		.IsBtnEnabled(InIsBtnEnabled);

	Window->SetContent(ConfirmWidget.ToSharedRef());

	FSlateApplication::Get().AddModalWindow(Window.ToSharedRef(), nullptr);

	return ButtonClicked;
}

EDialogFactoryResult FNullDialogService::ShowDialog(
	const FText& Title,
	const FText& Message,
	const TArray<FString>& Buttons,
	const TSharedPtr<SWidget> AdditionalContent,
	TFunction<bool(size_t)> InIsBtnEnabled)
{
	UE_LOGF(LogSubmitTool, Display, "[NullDialog] Auto-accepting dialog: [%ls]", *Title.ToString());
	return EDialogFactoryResult::FirstButton;
}
