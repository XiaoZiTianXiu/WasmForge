// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModelContextProtocolSettingsCustomization.h"

#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "IDetailPropertyRow.h"
#include "IModelContextProtocolModule.h"
#include "ModelContextProtocolClientConfig.h"
#include "ModelContextProtocolServer.h"
#include "ModelContextProtocolSettings.h"

#include "Framework/Notifications/NotificationManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/Paths.h"
#include "PropertyCustomizationHelpers.h"
#include "PropertyHandle.h"
#include "Styling/AppStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "ModelContextProtocolSettingsCustomization"

TSharedRef<IDetailCustomization> FModelContextProtocolSettingsCustomization::MakeInstance()
{
	return MakeShared<FModelContextProtocolSettingsCustomization>();
}

TOptional<EModelContextProtocolClient> FModelContextProtocolSettingsCustomization::ResolveClientSelection(EModelContextProtocolClientSelection ClientSelection)
{
	switch (ClientSelection)
	{
	case EModelContextProtocolClientSelection::ClaudeCode:
		return EModelContextProtocolClient::ClaudeCode;
	case EModelContextProtocolClientSelection::Codex:
		return EModelContextProtocolClient::Codex;
	case EModelContextProtocolClientSelection::Cursor:
		return EModelContextProtocolClient::Cursor;
	case EModelContextProtocolClientSelection::Gemini:
		return EModelContextProtocolClient::Gemini;
	case EModelContextProtocolClientSelection::VSCode:
		return EModelContextProtocolClient::VSCode;
	case EModelContextProtocolClientSelection::All:
	default:
		return {};
	}
}

TOptional<FModelContextProtocolSettingsCustomization::FClientConfigurationConnection> FModelContextProtocolSettingsCustomization::ResolveClientConfigurationConnection(const FModelContextProtocolServer* Server)
{
	if (Server == nullptr || !Server->IsRunning())
	{
		return {};
	}
	return FClientConfigurationConnection{ Server->GetPort(), Server->GetUrlPath() };
}

FText FModelContextProtocolSettingsCustomization::GetServerActionText(bool bIsServerRunning)
{
	return bIsServerRunning ? LOCTEXT("StopServer", "Stop Server") : LOCTEXT("StartServer", "Start Server");
}

namespace
{
	void ShowClientConfigurationNotification(const FText& Message, SNotificationItem::ECompletionState CompletionState)
	{
		FNotificationInfo NotificationInfo(Message);
		NotificationInfo.ExpireDuration = 5.0f;
		if (TSharedPtr<SNotificationItem> Notification = FSlateNotificationManager::Get().AddNotification(NotificationInfo))
		{
			Notification->SetCompletionState(CompletionState);
		}
	}
}

void FModelContextProtocolSettingsCustomization::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
	TArray<TWeakObjectPtr<UObject>> Objects;
	DetailBuilder.GetObjectsBeingCustomized(Objects);

	// The settings page only ever customizes the CDO, so the first match is the only one.
	TWeakObjectPtr<UModelContextProtocolSettings> Settings;
	for (const TWeakObjectPtr<UObject>& Object : Objects)
	{
		if (UModelContextProtocolSettings* SettingsObject = Cast<UModelContextProtocolSettings>(Object.Get()))
		{
			Settings = SettingsObject;
			break;
		}
	}

	if (!Settings.IsValid())
	{
		return;
	}

	const auto MakeRowLabel = [](const FText& Label)
	{
		return SNew(STextBlock)
			.Text(Label)
			.Font(IDetailLayoutBuilder::GetDetailFont());
	};

	const auto ResolveServer = []() -> FModelContextProtocolServer*
	{
		IModelContextProtocolModule* Module = IModelContextProtocolModule::Get();
		return Module ? Module->GetServer() : nullptr;
	};

	// Polled on paint - the plugin exposes no server-state change delegate to bind to.
	const auto IsServerRunning = [ResolveServer]()
	{
		FModelContextProtocolServer* Server = ResolveServer();
		return Server != nullptr && Server->IsRunning();
	};

	const auto GetServerStatusText = [ResolveServer]() -> FText
	{
		FModelContextProtocolServer* Server = ResolveServer();
		if (Server == nullptr || !Server->IsRunning())
		{
			return LOCTEXT("ServerStopped", "Stopped");
		}

		return FText::Format(LOCTEXT("ServerRunningFormat", "Running - {0}"), FText::FromString(Server->GetUrl()));
	};

	// Properties are added explicitly because custom rows precede properties that the category adds by default.
	IDetailCategoryBuilder& ServerCategory = DetailBuilder.EditCategory(TEXT("MCP Server"), FText::GetEmpty(), ECategoryPriority::Important);
	ServerCategory.AddProperty(
		DetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UModelContextProtocolSettings, ServerUrlPath)));
	ServerCategory.AddProperty(
		DetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UModelContextProtocolSettings, ServerPortNumber)));
	ServerCategory.AddProperty(
		DetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UModelContextProtocolSettings, bAutoStartServer)));
	ServerCategory.AddProperty(
		DetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UModelContextProtocolSettings, AdditionalAllowedOrigins)));

	ServerCategory.AddCustomRow(LOCTEXT("ServerStatusSearch", "Status Start Server Stop Server Running Stopped MCP Model Context Protocol"))
	.NameContent()
	[
		MakeRowLabel(LOCTEXT("ServerStatus", "Status"))
	]
	.ValueContent()
	.HAlign(HAlign_Left)
	.VAlign(VAlign_Center)
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			// Pinning the width stops the button shifting when the status text beside it changes length.
			SNew(SBox)
			.MinDesiredWidth(90.0f)
			[
				SNew(SButton)
				.HAlign(HAlign_Center)
				.Text_Lambda([IsServerRunning]()
				{
					return GetServerActionText(IsServerRunning());
				})
				.OnClicked_Lambda([]()
				{
					if (IModelContextProtocolModule* Module = IModelContextProtocolModule::Get())
					{
						FModelContextProtocolServer* Server = Module->GetServer();
						if (Server != nullptr && Server->IsRunning())
						{
							Module->StopServer();
						}
						else
						{
							Module->StartServer(UE::ModelContextProtocol::GetServerPortNumber(), UE::ModelContextProtocol::GetServerUrlPath());
						}
					}
					return FReply::Handled();
				})
			]
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(8.0f, 0.0f, 0.0f, 0.0f)
		[
			SNew(STextBlock)
			.Text_Lambda(GetServerStatusText)
			.ColorAndOpacity_Lambda([IsServerRunning]()
			{
				return IsServerRunning() ? FAppStyle::Get().GetSlateColor("Colors.AccentGreen") : FSlateColor::UseSubduedForeground();
			})
			.Font(IDetailLayoutBuilder::GetDetailFont())
		]
	];

	// Rebuilding the dropdown's own row lets the button share it without hand-rolling an enum picker.
	IDetailCategoryBuilder& ClientCategory = DetailBuilder.EditCategory(TEXT("MCP Client"), FText::GetEmpty(), ECategoryPriority::Important);
	IDetailPropertyRow& ClientSelectionRow = ClientCategory.AddProperty(
		DetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UModelContextProtocolSettings, ClientSelection)));

	TSharedPtr<SWidget> ClientSelectionNameWidget;
	TSharedPtr<SWidget> ClientSelectionValueWidget;
	// The transient selector has no useful persisted reset action; omit the default-value decoration.
	ClientSelectionRow.GetDefaultWidgets(ClientSelectionNameWidget, ClientSelectionValueWidget);

	const auto GetClientConfigTooltip = [Settings, IsServerRunning]() -> FText
	{
		UModelContextProtocolSettings* SettingsObject = Settings.Get();
		if (!SettingsObject)
		{
			return FText::GetEmpty();
		}

		if (!IsServerRunning())
		{
			return LOCTEXT("ClientConfigServerNotRunning", "The MCP server is not running. Click Start Server before generating a client configuration.");
		}

		if (SettingsObject->ClientSelection == EModelContextProtocolClientSelection::All)
		{
			// The root is hoisted into the lead line so the entries below it stay readable as relative paths.
			FString RootDirectory = UE::ModelContextProtocol::ClientConfiguration::GetRootDirectory();
			FPaths::NormalizeFilename(RootDirectory);
			RootDirectory.RemoveFromEnd(TEXT("/"));

			FString RelativePaths;
			for (uint8 Index = 0; Index < static_cast<uint8>(EModelContextProtocolClient::Count); ++Index)
			{
				RelativePaths += FString::Printf(TEXT("\n    %s"), *UE::ModelContextProtocol::ClientConfiguration::GetRelativePath(static_cast<EModelContextProtocolClient>(Index)));
			}

			return FText::Format(
				LOCTEXT("AllClientConfigPaths", "Configs will be saved under {0}:{1}"),
				FText::FromString(RootDirectory),
				FText::FromString(RelativePaths));
		}

		const TOptional<EModelContextProtocolClient> Client = ResolveClientSelection(SettingsObject->ClientSelection);
		if (!Client.IsSet())
		{
			return FText::GetEmpty();
		}

		FString FilePath = UE::ModelContextProtocol::ClientConfiguration::GetFilePath(Client.GetValue());
		FPaths::NormalizeFilename(FilePath);
		return FText::Format(LOCTEXT("ClientConfigPath", "Config will be saved to {0}"), FText::FromString(FilePath));
	};

	const FString RootDirectory = FPaths::ConvertRelativePathToFull(UE::ModelContextProtocol::ClientConfiguration::GetRootDirectory());

	ClientSelectionRow.CustomWidget()
	.NameContent()
	[
		ClientSelectionNameWidget.ToSharedRef()
	]
	.ValueContent()
	.HAlign(HAlign_Left)
	.VAlign(VAlign_Center)
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			ClientSelectionValueWidget.ToSharedRef()
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(4.0f, 0.0f, 0.0f, 0.0f)
		[
			SNew(SButton)
			.ToolTipText_Lambda(GetClientConfigTooltip)
			.Text(LOCTEXT("GenerateClientConfig", "Generate Client Config"))
			.OnClicked_Lambda([Settings, ResolveServer]()
			{
				if (UModelContextProtocolSettings* SettingsObject = Settings.Get())
				{
					const TOptional<FClientConfigurationConnection> Connection = ResolveClientConfigurationConnection(ResolveServer());
					if (!Connection.IsSet())
					{
						ShowClientConfigurationNotification(LOCTEXT("ServerNotRunning", "No client configuration was generated because the MCP server is not running. Click Start Server, then try again."), SNotificationItem::CS_Fail);
						return FReply::Handled();
					}

					if (SettingsObject->ClientSelection == EModelContextProtocolClientSelection::All)
					{
						const int32 ClientCount = static_cast<int32>(EModelContextProtocolClient::Count);
						const int32 SuccessCount = UE::ModelContextProtocol::ClientConfiguration::WriteAll(Connection->Port, Connection->UrlPath);
						const bool bAllSucceeded = SuccessCount == ClientCount;
						const FText Message = bAllSucceeded
							? FText::Format(LOCTEXT("GeneratedAllClientConfigs", "Generated {0} client configuration files."), FText::AsNumber(SuccessCount))
							: FText::Format(LOCTEXT("FailedSomeClientConfigs", "Generated {0} of {1} client configuration files. See Output Log."), FText::AsNumber(SuccessCount), FText::AsNumber(ClientCount));
						ShowClientConfigurationNotification(Message, bAllSucceeded ? SNotificationItem::CS_Success : SNotificationItem::CS_Fail);
						return FReply::Handled();
					}

					const TOptional<EModelContextProtocolClient> Client = ResolveClientSelection(SettingsObject->ClientSelection);
					if (!Client.IsSet())
					{
						ShowClientConfigurationNotification(LOCTEXT("InvalidClientSelection", "Select a client before generating its configuration."), SNotificationItem::CS_Fail);
						return FReply::Handled();
					}

					FString FilePath = UE::ModelContextProtocol::ClientConfiguration::GetFilePath(Client.GetValue());
					FPaths::NormalizeFilename(FilePath);
					const bool bSucceeded = UE::ModelContextProtocol::ClientConfiguration::Write(Client.GetValue(), Connection->Port, Connection->UrlPath);
					const FText Message = bSucceeded
						? FText::Format(LOCTEXT("GeneratedClientConfig", "Generated client configuration at {0}."), FText::FromString(FilePath))
						: FText::Format(LOCTEXT("FailedClientConfig", "Failed to generate client configuration at {0}. See Output Log."), FText::FromString(FilePath));
					ShowClientConfigurationNotification(Message, bSucceeded ? SNotificationItem::CS_Success : SNotificationItem::CS_Fail);
				}
				else
				{
					ShowClientConfigurationNotification(LOCTEXT("SettingsUnavailable", "Model Context Protocol settings are no longer available."), SNotificationItem::CS_Fail);
				}
				return FReply::Handled();
			})
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(4.0f, 0.0f, 0.0f, 0.0f)
		[
			PropertyCustomizationHelpers::MakeBrowseButton(FSimpleDelegate::CreateLambda([RootDirectory]() { FPlatformProcess::ExploreFolder(*RootDirectory); }), FText::Format(LOCTEXT("OpenClientRootDirectory", "Open {0} to start your MCP client session."), FText::FromString(RootDirectory)), true, false, FAppStyle::Get().GetBrush("Icons.FolderOpen"))
		]
	];
}

#undef LOCTEXT_NAMESPACE
