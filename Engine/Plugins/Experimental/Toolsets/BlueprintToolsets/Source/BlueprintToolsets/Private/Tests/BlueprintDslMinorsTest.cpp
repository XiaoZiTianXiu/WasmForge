// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "BlueprintDslDomain.h"
#include "BlueprintDslTestFixture.h"

#include "Engine/Blueprint.h"
#include "GraphDsl/GraphDslService.h"
#include "Internationalization/StringTableRegistry.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

// Unity builds concatenate files; scoping keeps these using-directives out of later files.
namespace BlueprintDslMinorsTestScope
{

using namespace UE::GraphDsl;
using namespace UE::GraphDsl::BlueprintDsl;

// Small write-path diagnostics that have no larger group of their own.
BEGIN_DEFINE_SPEC(FBlueprintDslMinorsSpec, "GraphDsl.Blueprint.Minors", BlueprintDslTest::SpecFlags)
	// Writes one print of Entry to a fresh Blueprint and returns the write's error, or empty when it succeeded.
	FString WritePrintTextError(const FString& Entry)
	{
		BlueprintDslTest::FTempBlueprints Temps;
		ON_SCOPE_EXIT { Temps.Release(); };
		UBlueprint* Blueprint = Temps.Make(TEXT("DslMinors"), TEXT("LocTable"));
		if (!TestNotNull(TEXT("fixture"), Blueprint))
		{
			return FString();
		}
		const FString Doc = FString::Printf(TEXT("(event `DslText`\n  (`KismetSystemLibrary.PrintText` %s))\n"), *Entry);
		const TValueOrError<FGraphDslResult, FGraphDslError> Write = BlueprintDslTest::WriteDoc(*Blueprint, Doc, BlueprintDslTest::EntryScope(TEXT("DslText")));
		return Write.HasError() ? Write.GetError().FormatForModel() : FString();
	}

	// Writes an event whose body is Body to a fresh Blueprint and returns the write's error, or empty when it succeeded.
	FString WriteEventError(const FString& Body)
	{
		BlueprintDslTest::FTempBlueprints Temps;
		ON_SCOPE_EXIT { Temps.Release(); };
		UBlueprint* Blueprint = Temps.Make(TEXT("DslMinors"), TEXT("LongName"));
		if (!TestNotNull(TEXT("fixture"), Blueprint))
		{
			return FString();
		}
		const FString Doc = FString::Printf(TEXT("(event `DslLong`\n  %s)\n"), *Body);
		const TValueOrError<FGraphDslResult, FGraphDslError> Write = BlueprintDslTest::WriteDoc(*Blueprint, Doc, BlueprintDslTest::EntryScope(TEXT("DslLong")));
		return Write.HasError() ? Write.GetError().FormatForModel() : FString();
	}
END_DEFINE_SPEC(FBlueprintDslMinorsSpec)

void FBlueprintDslMinorsSpec::Define()
{
	BeforeAll([]()
	{
		LOCTABLE_NEW("DslMinorsTable", "DslMinorsTable");
		LOCTABLE_SETSTRING("DslMinorsTable", "Greeting", "Hello");
	});
	AfterAll([]() { FStringTableRegistry::Get().UnregisterStringTable(TEXT("DslMinorsTable")); });

	Describe(TEXT("StringTable"), [this]()
	{
		It(TEXT("names the table and the key when the table has no such key"), [this]()
		{
			const FString Error = WritePrintTextError(TEXT("(loctable \"DslMinorsTable\" \"NoSuchKey\")"));
			TestTrue(FString::Printf(TEXT("the write fails naming the table and the key (%s)"), *Error),
				Error.Contains(TEXT("DslMinorsTable")) && Error.Contains(TEXT("no key \"NoSuchKey\"")));
		});

		It(TEXT("says which part an entry with an empty key or table id is missing"), [this]()
		{
			const FString NoKey = WritePrintTextError(TEXT("(loctable \"DslMinorsTable\" \"\")"));
			TestTrue(FString::Printf(TEXT("an empty key is named as missing (%s)"), *NoKey), NoKey.Contains(TEXT("names no key")));
			const FString NoTable = WritePrintTextError(TEXT("(loctable \"\" \"Greeting\")"));
			TestTrue(FString::Printf(TEXT("an empty table id is named as missing (%s)"), *NoTable), NoTable.Contains(TEXT("names no table id")));
			TestTrue(TEXT("a well-formed entry still writes"), WritePrintTextError(TEXT("(loctable \"DslMinorsTable\" \"Greeting\")")).IsEmpty());
		});
	});

	// Building an FName from a name of NAME_SIZE characters or more is a fatal error, so these are refused first.
	Describe(TEXT("Names too long for an FName"), [this]()
	{
		const FString TooLong = FString::ChrN(1100, TEXT('L'));
		const TCHAR* const NameLimit = TEXT("a name can hold at most 1023");

		It(TEXT("refuses a switch case name too long for a name"), [this, TooLong, NameLimit]()
		{
			const FString Error = WriteEventError(FString::Printf(TEXT(
				"(switch `string` (`KismetSystemLibrary.GetDisplayName` self)\n"
				"    (:`%s` (`KismetSystemLibrary.PrintString` \"a\")))"), *TooLong));
			TestTrue(FString::Printf(TEXT("the write names the limit (%s)"), *Error.Left(300)), Error.Contains(NameLimit));
		});

		It(TEXT("refuses a string table id too long for a name"), [this, TooLong, NameLimit]()
		{
			const FString Error = WritePrintTextError(FString::Printf(TEXT("(loctable \"%s\" \"Greeting\")"), *TooLong));
			TestTrue(FString::Printf(TEXT("the write names the limit (%s)"), *Error.Left(300)), Error.Contains(NameLimit));
		});

		It(TEXT("refuses a Create Event :!event name too long for a name"), [this, TooLong, NameLimit]()
		{
			const FString Error = WriteEventError(FString::Printf(TEXT("(add `self.OnDestroyed` (`|CreateDelegate` :!event `%s`))"), *TooLong));
			TestTrue(FString::Printf(TEXT("the write names the limit (%s)"), *Error.Left(300)), Error.Contains(NameLimit));
		});

		It(TEXT("refuses a struct field name too long for a name"), [this, TooLong]()
		{
			const FString Error = WriteEventError(FString::Printf(TEXT(
				"(`KismetSystemLibrary.IsValidPrimaryAssetId` (struct :`%s` 1))"), *TooLong));
			TestTrue(FString::Printf(TEXT("the write names the limit (%s)"), *Error.Left(300)), Error.Contains(TEXT("at most 1023")));
		});

		It(TEXT("refuses a name field value too long for a name"), [this, TooLong]()
		{
			const FString Error = WriteEventError(FString::Printf(TEXT(
				"(`KismetSystemLibrary.IsValidPrimaryAssetId` (struct :`PrimaryAssetName` \"%s\"))"), *TooLong));
			TestTrue(FString::Printf(TEXT("the write names the limit (%s)"), *Error.Left(300)), Error.Contains(TEXT("at most 1023")));
		});

		It(TEXT("refuses an asset path too long for a name"), [this, TooLong]()
		{
			const TValueOrError<FGraphDslResult, FGraphDslError> Read = FGraphDslService::Get().Read(
				FBlueprintDslDomain::Get(), TEXT("/Game/") + TooLong, FString(), /*bIncludePositions*/ false);
			const FString Error = Read.HasError() ? Read.GetError().FormatForModel() : FString();
			TestTrue(FString::Printf(TEXT("the read names the limit (%s)"), *Error.Left(300)), Error.Contains(TEXT("at most 1023")));
		});
	});
}

} // namespace BlueprintDslMinorsTestScope

#endif // WITH_DEV_AUTOMATION_TESTS
