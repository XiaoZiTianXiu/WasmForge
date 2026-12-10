// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tests/TestHarnessAdapter.h"
#include "AutoRTFM.h"
#include "Engine/DataTable.h"

#if WITH_DEV_AUTOMATION_TESTS

TEST_CASE_NAMED(FAutoRTFMDataTableTests, "AutoRTFM.UDataTable", "[ClientContext][ServerContext][CommandletContext][EngineFilter][SupportsAutoRTFM]")
{
	UDataTable* Object = NewObject<UDataTable>();
	Object->RowStruct = NewObject<UScriptStruct>();

	Object->EmptyTable();
}

#endif //WITH_DEV_AUTOMATION_TESTS
