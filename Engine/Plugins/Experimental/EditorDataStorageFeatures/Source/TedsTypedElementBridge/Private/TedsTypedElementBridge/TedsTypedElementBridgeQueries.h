// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "Elements/Framework/TypedElementHandle.h"
#include "Elements/Interfaces/TypedElementDataStorageInterface.h"
#include "Elements/Interfaces/TypedElementDataStorageFactory.h"
#include "Templates/Tuple.h"
#include "UObject/UObjectGlobals.h"

#include "TedsTypedElementBridgeQueries.generated.h"

class UTypedElementRegistry;

/**
 * This class is responsible for running queries that will ensure Typed Element Handles
 * are cleaned up when TEDS is shut down.
 */
UCLASS(Transient)
class UTypedElementBridgeDataStorageFactory : public UEditorDataStorageFactory
{
	GENERATED_BODY()
public:
	~UTypedElementBridgeDataStorageFactory() override = default;
	virtual uint8 GetOrder() const override;
	virtual void PreRegister(UE::Editor::DataStorage::ICoreProvider& DataStorage) override;
	virtual void PreShutdown(UE::Editor::DataStorage::ICoreProvider& DataStorage) override;
	virtual void RegisterQueries(UE::Editor::DataStorage::ICoreProvider& DataStorage) override;

	static bool IsEnabled();

private:
	void RegisterQuery_NewUObject(UE::Editor::DataStorage::ICoreProvider& DataStorage);
	void UnregisterQuery_NewUObject(UE::Editor::DataStorage::ICoreProvider& DataStorage);
	void CleanupTypedElementColumns(UE::Editor::DataStorage::ICoreProvider& DataStorage);
	void HandleOnEnabled(IConsoleVariable* CVar);

	// Keeps the FTypedElementColumn in sync with element replacement so handles cached don't become stale
	void OnElementReplaced(TArrayView<const TTuple<FTypedElementHandle, FTypedElementHandle>> InReplacedElements);

	UE::Editor::DataStorage::QueryHandle RemoveTypedElementRowHandleQuery = UE::Editor::DataStorage::InvalidQueryHandle;
	FDelegateHandle DebugEnabledDelegateHandle;
	FDelegateHandle ElementReplacedDelegateHandle;
};
