// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_TESTS

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreGlobals.h"
#include "Logging/LogScopedVerbosityOverride.h"
#include "Math/IntPoint.h"
#include "Misc/Variant.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Tests/TestHarnessAdapter.h"
#include "UObject/Class.h"
#include "UObject/TopLevelAssetPath.h"
#include "UObject/UObjectGlobals.h"

namespace UE
{

TEST_CASE_NAMED(FVariantStructTest, "CoreUObject::Variant::Reflection", "[Core][UObject][EngineFilter]")
{
	UScriptStruct* Struct = TBaseStructure<FVariant>::Get();
	REQUIRE(Struct != nullptr);
	CHECK(Struct->GetStructureSize() == static_cast<int32>(sizeof(FVariant)));

	const FVariant Source(FIntPoint(8, 5));

	// Struct ops
	FVariant Copy;
	Struct->CopyScriptStruct(&Copy, &Source);
	// FVariant converts to any type, which defeats the test framework's comparison decomposition.
	const bool bCopyMatches = Copy == Source;
	CHECK(bCopyMatches);
	CHECK(Struct->CompareScriptStruct(&Copy, &Source, PPF_None));
	Copy = FString(TEXT("Other"));
	CHECK_FALSE(Struct->CompareScriptStruct(&Copy, &Source, PPF_None));

	// Serialization goes through FVariant's own serializer, so the value survives a round trip
	TArray<uint8> Bytes;
	{
		FMemoryWriter Writer(Bytes);
		Struct->SerializeItem(Writer, const_cast<FVariant*>(&Source), nullptr);
	}
	FVariant Loaded;
	{
		FMemoryReader Reader(Bytes);
		Struct->SerializeItem(Reader, &Loaded, nullptr);
	}
	const bool bLoadedMatches = Loaded == Source;
	CHECK(bLoadedMatches);
	CHECK(Loaded.GetType() == EVariantTypes::IntPoint);
	CHECK(Loaded.GetValue<FIntPoint>() == FIntPoint(8, 5));

	// Text export and import go through the reflected members, as for copy and paste
	FString Exported;
	Struct->ExportText(Exported, &Source, nullptr, nullptr, PPF_None, nullptr);
	FVariant Imported;
	CHECK(Struct->ImportText(*Exported, &Imported, nullptr, PPF_None, nullptr, TEXT("FVariant")) != nullptr);
	const bool bImportedMatches = Imported == Source;
	CHECK(bImportedMatches);

	// A string that claims more characters than the value has bytes is not read
	{
		// The refused read logs an error, which anything scraping test output would read as a failure
		LOG_SCOPE_VERBOSITY_OVERRIDE(LogCore, ELogVerbosity::NoLogging);
		FVariant Forged;
		CHECK(Struct->ImportText(TEXT("(Type=String,Value=(255,255,255,127))"), &Forged, nullptr, PPF_None, nullptr, TEXT("FVariant")) != nullptr);
		CHECK(Forged.GetType() == EVariantTypes::String);
		CHECK(Forged.GetValue<FString>().IsEmpty());
	}

	// The reflected enum mirrors the C++ values
	const UEnum* VariantTypes = FindObject<UEnum>(FTopLevelAssetPath(TEXT("/Script/CoreUObject"), TEXT("EVariantTypes")));
	REQUIRE(VariantTypes != nullptr);
	CHECK(VariantTypes->GetValueByNameString(TEXT("IntPoint")) == static_cast<int64>(EVariantTypes::IntPoint));
	CHECK(VariantTypes->GetValueByNameString(TEXT("NetworkGUID")) == static_cast<int64>(EVariantTypes::NetworkGUID));
	CHECK(VariantTypes->GetValueByNameString(TEXT("Custom")) == static_cast<int64>(EVariantTypes::Custom));
}

}

#endif // WITH_TESTS
