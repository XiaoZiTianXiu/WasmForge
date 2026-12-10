// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "AIAssistantWebConnectionWidget.h"
#include "AIAssistantFadingThrobber.h"

#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/SBoxPanel.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Styling/CoreStyle.h"
#include "Styling/StyleColors.h"
#include "HAL/PlatformTime.h"


#define LOCTEXT_NAMESPACE "SAIAssistantWebConnectionWidget"


static constexpr float ReconnectingTickerCheckPeriodSeconds = 5.0;


//
// SAIAssistantWebConnectionWidget
//


void SAIAssistantWebConnectionWidget::Construct(const FArguments& InArgs)
{
	bUseReconnectingTicker = InArgs._bUseReconnectingTicker;
	OnConnectedDelegate = InArgs._OnConnected;
	OnDisconnectedDelegate = InArgs._OnDisconnected;
	OnReconnectDelegate = InArgs._OnReconnect;
	OnRequestConnectionStateFunction = InArgs._OnRequestConnectionState;	

	
	// Makes Reconnect button enabled at start.
	if (LastReconnectAttemptSeconds <= 0.0)
	{
		LastReconnectAttemptSeconds = FPlatformTime::Seconds() - ReconnectingTickerCheckPeriodSeconds;
	}


	static const FSlateRoundedBoxBrush CardBrush(
		FStyleColors::Panel, 8.0f, FStyleColors::InputOutline, 1.0f);


	auto IsReconnectWaiting = [this]() -> bool
	{
		return ((FPlatformTime::Seconds() - LastReconnectAttemptSeconds) < ReconnectingTickerCheckPeriodSeconds);
	};


	auto IsReconnecting = [this, IsReconnectWaiting]() -> bool
	{
		return (ConnectionState == EConnectionState::Reconnecting) || IsReconnectWaiting();
	};


	ChildSlot
	[
		SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("Brushes.Background"))
			.Padding(8.0f)
			[
				SNew(SVerticalBox)
					+ SVerticalBox::Slot()
						.VAlign(VAlign_Center)
						.FillHeight(1.0f)
						[
							SNew(SBox)
								.HAlign(HAlign_Center)
								.VAlign(VAlign_Center)
								.MaxDesiredWidth(800.0f)
								[
									SNew(SBorder)
										.Clipping(EWidgetClipping::ClipToBounds)
										.BorderImage(&CardBrush)
										.Padding(18.0f)
										[
											SNew(SBox)
												.MinDesiredWidth(332.0f)
												[
													SNew(SVerticalBox)
														+ SVerticalBox::Slot()
															.AutoHeight()
															.Padding(0.0f, 0.0f, 0.0f, 18.0f)
															.HAlign(HAlign_Center)
															[
																SNew(SBox)
																	.WidthOverride(45.0f)
																	.HeightOverride(45.0f)
																	[
																		SNew(SImage)
																			.Image(FAppStyle::GetBrush("Icons.WarningWithColor.Thumbnail"))
																	]
															]
														+ SVerticalBox::Slot()
															.AutoHeight()
															.Padding(0.0f, 0.0f, 0.0f, 8.0f)
															[
																SNew(STextBlock)
																	.Font(FCoreStyle::GetDefaultFontStyle("Regular", 12))
																	.Text(LOCTEXT("AIAssistantWebConnection_Title", "The Unreal Assistant is unavailable"))
																	.ColorAndOpacity(FStyleColors::White)
																	.AutoWrapText(true)
																	// Not slot HAlign: that shrinks the block and breaks AutoWrapText.
																	.Justification(ETextJustify::Center)
															]
														+ SVerticalBox::Slot()
															.AutoHeight()
															.Padding(0.0f, 0.0f, 0.0f, 16.0f)
															[
																SNew(STextBlock)
																	.Font(FCoreStyle::GetDefaultFontStyle("Regular", 10))
																	.Text_Lambda([IsReconnecting]() -> FText
																		{
																			return IsReconnecting()
																				? LOCTEXT("AIAssistantWebConnection_Reconnecting", "Please wait while we attempt to reconnect...")
																				: LOCTEXT("AIAssistantWebConnection_Unavailable", "Something went wrong on our side. Please try again.");
																		})
																	.ColorAndOpacity(FStyleColors::Foreground)
																	.AutoWrapText(true)
																	.Justification(ETextJustify::Center)
															]
														+ SVerticalBox::Slot()
															.AutoHeight()
															.HAlign(HAlign_Fill)
															[
																SNew(SBox)
																	// SWidgetSwitcher sizes to its active child, so the card would resize.
																	.HeightOverride(32.0f)
																	[
																		SNew(SWidgetSwitcher)
																			.WidgetIndex_Lambda([IsReconnecting]() -> int32
																				{
																					return IsReconnecting() ? 1 : 0;
																				})
																			+ SWidgetSwitcher::Slot()
																				[
																					SNew(SButton)
																						.HAlign(HAlign_Center)
																						.VAlign(VAlign_Center)
																						.ContentPadding(FMargin(16.0f, 8.0f))
																						.ButtonStyle(FAppStyle::Get(), "PrimaryButton")
																						.IsEnabled_Lambda([this]() -> bool
																							{
																								return ConnectionState == EConnectionState::Disconnected || (ConnectionState == EConnectionState::Connected && OnRequestConnectionStateFunction && OnRequestConnectionStateFunction() == EConnectionState::Disconnected);
																							})
																						.OnClicked_Lambda([this]() -> FReply
																							{
																								StartReconnecting();

																								return FReply::Handled();
																							})
																						[
																							SNew(STextBlock)
																								.Font(FCoreStyle::GetDefaultFontStyle("Regular", 10))
																								.Text(LOCTEXT("AIAssistantWebConnection_Reconnect", "Reconnect"))
																								.ColorAndOpacity(FStyleColors::White)
																						]
																				]
																			+ SWidgetSwitcher::Slot()
																				.HAlign(HAlign_Center)
																				.VAlign(VAlign_Center)
																				[
																					SNew(SAIAssistantFadingThrobber)
																						.NumPieces(8)
																						.Period(0.9f)
																						.Radius(10.0f)
																				]
																	]
															]
												]
										]
								]
						]
			]
	];
}


SAIAssistantWebConnectionWidget::EConnectionState SAIAssistantWebConnectionWidget::GetConnectionState() const
{
	return ConnectionState;
}


void SAIAssistantWebConnectionWidget::Disconnect()
{
	if (ConnectionState == EConnectionState::Disconnected)
	{
		return;
	}


	StopReconnecting();
	
	ConnectionState = EConnectionState::Disconnected;
	OnDisconnectedDelegate.ExecuteIfBound();
}


void SAIAssistantWebConnectionWidget::StartReconnecting()
{
	// The owner can lose the connection without telling this widget, for example when its web application fails after
	// the page loaded. The owner then shows this widget, so its Reconnect button must work from that Connected state.
	if (ConnectionState == EConnectionState::Connected && OnRequestConnectionStateFunction && OnRequestConnectionStateFunction() == EConnectionState::Disconnected)
	{
		Disconnect();
	}

	if (ConnectionState == EConnectionState::Connected || ConnectionState == EConnectionState::Reconnecting)
	{
		return;	
	}


	LastReconnectAttemptSeconds = FPlatformTime::Seconds();

	if (bUseReconnectingTicker)
	{
		ReconnectingTicker = FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateSP(this, &SAIAssistantWebConnectionWidget::ReceiveReconnectingTickerUpdate),
			ReconnectingTickerCheckPeriodSeconds);
	}
	
	ConnectionState = EConnectionState::Reconnecting;
	OnReconnectDelegate.ExecuteIfBound();
}


void SAIAssistantWebConnectionWidget::StopReconnecting()
{
	if (ConnectionState != EConnectionState::Reconnecting)
	{
		return;
	}

	
	if (ReconnectingTicker.IsValid())
	{
		FTSTicker::RemoveTicker(ReconnectingTicker);
		ReconnectingTicker.Reset();
	}

	// Don't set new state, don't call a delegate.
}


void SAIAssistantWebConnectionWidget::UpdateReconnecting()
{
	if (ConnectionState == EConnectionState::Connected || ConnectionState == EConnectionState::Disconnected)
	{
		return;	
	}
	
	if (const EConnectionState RequestedConnectionState = (OnRequestConnectionStateFunction ? OnRequestConnectionStateFunction() : EConnectionState::Connected);
		RequestedConnectionState == EConnectionState::Connected)
	{
		StopReconnecting();
		
		ConnectionState = EConnectionState::Connected;
		OnConnectedDelegate.ExecuteIfBound();
	}
	else if (RequestedConnectionState == EConnectionState::Disconnected)
	{
		StopReconnecting();
	
		ConnectionState = EConnectionState::Disconnected;
		OnDisconnectedDelegate.ExecuteIfBound();
	}
}


bool SAIAssistantWebConnectionWidget::ReceiveReconnectingTickerUpdate(float DeltaTime)
{
	UpdateReconnecting();

	return (ConnectionState == EConnectionState::Reconnecting);
}


#undef LOCTEXT_NAMESPACE
