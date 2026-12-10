// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"

class IElementLocator;


class FAsyncAutomationDriver;
class IAsyncDriverElementCollection;
class IAsyncDriverElement;

class FAsyncDriverElementCollectionFactory
{
public:

	static TSharedRef<IAsyncDriverElementCollection, ESPMode::ThreadSafe> Create(
		const TSharedRef<FAsyncAutomationDriver, ESPMode::ThreadSafe>& AsyncDriver,
		const TSharedRef<IElementLocator, ESPMode::ThreadSafe>& ElementLocator);
};

class FAsyncDriverElementFactory
{
public:

	static TSharedRef<IAsyncDriverElement, ESPMode::ThreadSafe> Create(
		const TSharedRef<FAsyncAutomationDriver, ESPMode::ThreadSafe>& AsyncDriver,
		const TSharedRef<IElementLocator, ESPMode::ThreadSafe>& ElementLocator);
};



class FAutomationDriver;
class IDriverElementCollection;
class IDriverElement;

class FDriverElementCollectionFactory
{
public:

	static TSharedRef<IDriverElementCollection, ESPMode::ThreadSafe> Create(
		const TSharedRef<FAutomationDriver, ESPMode::ThreadSafe>& Driver,
		const TSharedRef<IElementLocator, ESPMode::ThreadSafe>& ElementLocator);
};

class FDriverElementFactory
{
public:

	static TSharedRef<IDriverElement, ESPMode::ThreadSafe> Create(
		const TSharedRef<FAutomationDriver, ESPMode::ThreadSafe>& Driver,
		const TSharedRef<IElementLocator, ESPMode::ThreadSafe>& ElementLocator);
};