// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AIAssistantToolMenuPrompts.h"

#include "AIAssistantInstance.h"
#include "AIAssistantLog.h"
#include "ToolMenu.h"
#include "ToolMenuDelegates.h"
#include "ToolMenuEntry.h"
#include "ToolMenuMisc.h"
#include "ToolMenuSection.h"
#include "ToolMenus.h"
#include "AsyncFunctionResult/AsyncFunctionResultFutureHandler.h"
#include "AsyncFunctionResult/AsyncFunctionResultString.h"
#include "Templates/ValueOrError.h"
#include "UObject/StrongObjectPtr.h"

#define LOCTEXT_NAMESPACE "FAIAssistantToolMenuPrompts"



namespace UE::AIAssistant
{

const FName FToolMenuPrompts::SectionName = "AIAssistant";

void FToolMenuPrompts::Register()
{
	IEditorAIPromptProvider::Register(this);
}

void FToolMenuPrompts::Unregister()
{
	UToolMenus::UnregisterOwner(this);
	IEditorAIPromptProvider::Unregister(this);
}

FName FToolMenuPrompts::MakeDynamicSectionName(const FName InEntryName)
{
	return InEntryName.IsNone()
		? NAME_None
		: FName(*FString::Printf(TEXT("AIAssistantPrompt_%s"), *InEntryName.ToString()));
}

void FToolMenuPrompts::AddMenuEntry(UToolMenu& InMenu, const TSharedRef<IEditorAIPromptEntry>& InEntry)
{
	const FName DynamicSectionName = MakeDynamicSectionName(InEntry->GetName());

	// The menu outlives this module, so Unregister must remove this section
	FToolMenuOwnerScoped OwnerScoped(this);

	InMenu.AddDynamicSection(
		DynamicSectionName,
		FNewToolMenuDelegate::CreateLambda([Entry = InEntry](UToolMenu* InDynamicMenu)
		{
			if (InDynamicMenu)
			{
				BuildSection(*InDynamicMenu, Entry);
			}
		}),
		FToolMenuInsert(NAME_None, EToolMenuInsertType::First));
}

void FToolMenuPrompts::BuildSection(UToolMenu& InMenu, const TSharedRef<IEditorAIPromptEntry>& InEntry)
{
	FToolMenuSection& Section = InMenu.FindOrAddSection(SectionName, LOCTEXT("SectionLabel", "Assistant"));

	FToolUIAction SendAction;
	SendAction.ExecuteAction = FToolMenuExecuteAction::CreateLambda(
		[InEntry](const FToolMenuContext& InMenuContext)
		{
			const FEditorAIPromptRequest Request = InEntry->BuildRequest(InMenuContext);
			if (Request.VisiblePrompt.IsEmpty())
			{
				UE_LOGF(LogAIAssistant, Warning, "Menu prompt '%ls' has no visible prompt", *InEntry->GetName().ToString());
				return;
			}
			SendPrompt(InEntry->GetName(), Request);
		});
	SendAction.CanExecuteAction = FToolMenuCanExecuteAction::CreateLambda(
		[InEntry](const FToolMenuContext& InMenuContext)
		{
			return InEntry->CanExecute(InMenuContext);
		});

	Section.AddEntry(FToolMenuEntry::InitMenuEntry(
		InEntry->GetName(),
		InEntry->GetLabel(InMenu.Context),
		InEntry->GetToolTip(InMenu.Context),
		InEntry->GetIcon(InMenu.Context),
		FToolUIActionChoice(SendAction))
	);
}

void FToolMenuPrompts::SendPrompt(const FName InEntryName, const FEditorAIPromptRequest& InRequest)
{
	UAsyncFunctionResultString* Result = UAIAssistantInstance::SendTextMessage(
		FString(),
		InRequest.VisiblePrompt.ToString(),
		InRequest.HiddenContext
	);

	if (!Result)
	{
		UE_LOGF(LogAIAssistant, Warning, "Menu prompt '%ls' could not be sent. SendTextMessage returned no result", *InEntryName.ToString());
		return;
	}

	TStrongObjectPtr<UAsyncFunctionResultFutureHandler> Handler = UAsyncFunctionResultFutureHandler::Create(Result);
	Handler->GetValueAsJson().Next(
		[InEntryName, Handler](TValueOrError<TSharedPtr<FJsonValue>, FString>&& ValueOrError)
		{
			if (!ValueOrError.HasError())
			{
				return;
			}

			const FString& Error = ValueOrError.GetError();
			if (Error != UAsyncFunctionResultFutureHandler::CanceledError)
			{
				UE_LOGF(LogAIAssistant, Warning, "Menu prompt '%ls' could not be sent. %ls", *InEntryName.ToString(), *Error);
			}
		});
}

} // namespace UE::AIAssistant

#undef LOCTEXT_NAMESPACE
