// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "GenericPlatform/GenericApplication.h"
#include "GenericPlatform/ICursor.h"

class GenericApplication;
class FGenericApplicationMessageHandler;
class IPassThroughMessageHandlerFactory;

class FAutomatedApplication
	: public GenericApplication
{
public:

	TSharedRef<FGenericApplicationMessageHandler> GetRealMessageHandler() { return RealMessageHandler.ToSharedRef(); }

	virtual void AllowPlatformMessageHandling() = 0;
	virtual void DisablePlatformMessageHandling() = 0;
	virtual bool IsHandlingMessages() const = 0;
	virtual void SetOverrideRealCursorCoordinates(bool bOverrideRealCursor) = 0;

	virtual void SetFakeModifierKeys(FModifierKeysState Value) = 0;

	FAutomatedApplication(
		const TSharedPtr<ICursor>& InCursor)
		: GenericApplication(InCursor)
	{ }

protected:

	TSharedPtr<FGenericApplicationMessageHandler> RealMessageHandler;

private:

};

class FAutomatedApplicationFactory
{
public:

	static TSharedRef<FAutomatedApplication> Create(
		const TSharedRef<GenericApplication>& PlatformApplication,
		const TSharedRef<IPassThroughMessageHandlerFactory>& PassThroughMessageHandlerFactory);
};