// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_TESTS

#include "TypedElementHandleStore.h"
#include "Misc/AutomationTest.h"

namespace UE::Editor::DataStorage::Tests
{
	BEGIN_DEFINE_SPEC(FTedsHandleStoreSpec, "Editor.DataStorage.HandleStore",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	END_DEFINE_SPEC(FTedsHandleStoreSpec)

	void FTedsHandleStoreSpec::Define()
	{
		Describe("First Emplace", [this]()
		{
			It("must not return a packed-zero handle (would collide with InvalidQueryHandle == 0)", [this]()
			{
				THandleStore<int32> Store;
				const auto Handle = Store.Emplace(42);
				TestNotEqual(
					TEXT("Fresh FGeneration slots must initialize Generation=1 so the first issued packed value is non-zero. "
					"Zero is an invalid query handle."),
					Handle.Packed(),
					uint64{0});
			});
		});
	}
} // namespace UE::Editor::DataStorage::Tests

#endif // WITH_TESTS
