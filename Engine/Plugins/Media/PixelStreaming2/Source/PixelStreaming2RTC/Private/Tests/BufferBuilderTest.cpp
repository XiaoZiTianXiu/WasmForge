// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EpicRtcDataTrack.h"
#include "Misc/AutomationTest.h"
#include "Templates/UnrealTemplate.h"
#include "Tests/AutomationCommon.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::PixelStreaming2
{
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPS2GetByteSizeOfHelpers, "System.Plugins.PixelStreaming2.FPS2GetByteSizeOfHelpers", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	bool FPS2GetByteSizeOfHelpers::RunTest(const FString& Parameters)
	{
		// POD specialization falls through to sizeof(Value).
		TestEqual(TEXT("uint8"), static_cast<int32>(GetByteSizeOf(Forward<uint8>(uint8(7)))), 1);
		TestEqual(TEXT("uint16"), static_cast<int32>(GetByteSizeOf(Forward<uint16>(uint16(0)))), 2);
		TestEqual(TEXT("uint32"), static_cast<int32>(GetByteSizeOf(Forward<uint32>(uint32(0)))), 4);
		TestEqual(TEXT("double"), static_cast<int32>(GetByteSizeOf(Forward<double>(0.0))), 8);

		// FString specialization returns Len * sizeof(TCHAR).
		TestEqual(TEXT("FString(\"ab\")"), static_cast<int32>(GetByteSizeOf(Forward<FString>(FString(TEXT("ab"))))), static_cast<int32>(2 * sizeof(TCHAR)));
		TestEqual(TEXT("empty FString"), static_cast<int32>(GetByteSizeOf(Forward<FString>(FString(TEXT(""))))), 0);

		// TArray<T> specialization returns Num * sizeof(T).
		TArray<uint8> Bytes = { 1, 2, 3, 4, 5 };
		TestEqual(TEXT("TArray<uint8> 5 elements"), static_cast<int32>(GetByteSizeOf(Forward<TArray<uint8>>(MoveTemp(Bytes)))), 5);

		TArray<uint32> Ints = { 10, 20, 30 };
		TestEqual(TEXT("TArray<uint32> 3 elements"), static_cast<int32>(GetByteSizeOf(Forward<TArray<uint32>>(MoveTemp(Ints)))), 12);

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPS2GetDataPointerHelpers, "System.Plugins.PixelStreaming2.FPS2GetDataPointerHelpers", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	bool FPS2GetDataPointerHelpers::RunTest(const FString& Parameters)
	{
		// FString specialization: GetDataPointer returns *Str. Use a live, outer-scoped FString
		// (wrapped in MoveTemp, which is only a cast, not a move) so the storage outlives the call.
		FString S = TEXT("hi");
		const void* ExpectedStrPtr = *S;
		const void* StrPtr = GetDataPointer(Forward<FString>(MoveTemp(S)));
		TestTrue(TEXT("FString data pointer equals *S"), StrPtr == ExpectedStrPtr);

		// TArray specialization: returned pointer equals Value.GetData().
		TArray<uint32> Arr = { 0xDEADBEEF, 0xBAADF00D };
		const void* ExpectedArrPtr = Arr.GetData();
		const void* ArrPtr = GetDataPointer(Forward<TArray<uint32>>(MoveTemp(Arr)));
		TestTrue(TEXT("TArray data pointer equals GetData()"), ArrPtr == ExpectedArrPtr);

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPS2BufferBuilderSerialize, "System.Plugins.PixelStreaming2.FPS2BufferBuilderSerialize", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	bool FPS2BufferBuilderSerialize::RunTest(const FString& Parameters)
	{
		FBufferBuilder Builder(8);
		TestEqual(TEXT("Initial Pos is 0"), static_cast<int32>(Builder.Pos), 0);
		TestEqual(TEXT("Buffer sized to constructor arg"), Builder.Buffer.Num(), 8);

		const uint32 Value = 0x04030201u;
		const size_t Returned = Builder.Serialize(&Value, sizeof(Value));

		TestEqual(TEXT("Serialize returns Pos + DataSize"), static_cast<int32>(Returned), 4);
		TestEqual(TEXT("Serialize does not advance Pos"), static_cast<int32>(Builder.Pos), 0);

		// Bytes written at Pos=0 in platform endianness.
		const uint32 Written = *reinterpret_cast<const uint32*>(Builder.Buffer.GetData());
		TestEqual(TEXT("Bytes at Pos match serialized value"), static_cast<int64>(Written), static_cast<int64>(Value));

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPS2BufferBuilderInsert, "System.Plugins.PixelStreaming2.FPS2BufferBuilderInsert", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	bool FPS2BufferBuilderInsert::RunTest(const FString& Parameters)
	{
		// Chain a uint8, then a uint32, and verify Pos + contents at each step.
		FBufferBuilder Builder(1 + 4);
		Builder.Insert(Forward<uint8>(uint8(0xAB)));
		TestEqual(TEXT("Pos after uint8 insert"), static_cast<int32>(Builder.Pos), 1);
		TestEqual(TEXT("Buffer[0] holds the inserted byte"), Builder.Buffer[0], uint8(0xAB));

		Builder.Insert(Forward<uint32>(uint32(0x04030201)));
		TestEqual(TEXT("Pos after uint32 insert"), static_cast<int32>(Builder.Pos), 5);
		const uint32 ReadBack = *reinterpret_cast<const uint32*>(Builder.Buffer.GetData() + 1);
		TestEqual(TEXT("uint32 bytes at offset 1"), static_cast<int64>(ReadBack), static_cast<int64>(0x04030201));

		// FString insert copies Len * sizeof(TCHAR) bytes.
		FBufferBuilder StrBuilder(2 * sizeof(TCHAR));
		StrBuilder.Insert(Forward<FString>(FString(TEXT("hi"))));
		TestEqual(TEXT("Pos after FString insert"), static_cast<int32>(StrBuilder.Pos), static_cast<int32>(2 * sizeof(TCHAR)));
		const TCHAR* Chars = reinterpret_cast<const TCHAR*>(StrBuilder.Buffer.GetData());
		TestEqual(TEXT("First TCHAR"), Chars[0], TEXT('h'));
		TestEqual(TEXT("Second TCHAR"), Chars[1], TEXT('i'));

		// TArray<uint8> insert copies the raw bytes.
		FBufferBuilder ArrBuilder(3);
		ArrBuilder.Insert(Forward<TArray<uint8>>(TArray<uint8>({ 9, 8, 7 })));
		TestEqual(TEXT("Pos after TArray insert"), static_cast<int32>(ArrBuilder.Pos), 3);
		TestEqual(TEXT("Byte 0"), ArrBuilder.Buffer[0], uint8(9));
		TestEqual(TEXT("Byte 1"), ArrBuilder.Buffer[1], uint8(8));
		TestEqual(TEXT("Byte 2"), ArrBuilder.Buffer[2], uint8(7));

		return true;
	}
} // namespace UE::PixelStreaming2

#endif // WITH_DEV_AUTOMATION_TESTS
