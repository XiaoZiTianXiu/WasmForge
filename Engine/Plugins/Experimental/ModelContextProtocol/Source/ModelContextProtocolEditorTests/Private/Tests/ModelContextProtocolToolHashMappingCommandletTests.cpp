// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModelContextProtocolAnalytics.h"
#include "ModelContextProtocolToolHashMappingCommandlet.h"

#include "Containers/Set.h"
#include "Containers/SortedMap.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FModelContextProtocolToolHashMappingCommandletTests, "AIAssistant.ModelContextProtocol.ToolHashMappingCommandlet", EAutomationTestFlags::ProductFilter | EAutomationTestFlags_ApplicationContextMask)
END_DEFINE_SPEC(FModelContextProtocolToolHashMappingCommandletTests)

void FModelContextProtocolToolHashMappingCommandletTests::Define()
{
	using namespace UE::ModelContextProtocol::Analytics;

	Describe("BuildHashMaps", [this]()
	{
		It("should hash every tool name under its blake3 identifier", [this]()
		{
			const TSet<FString> Names = { TEXT("Alpha.One"), TEXT("Alpha.Two"), TEXT("Beta.Nested.Three") };

			TSortedMap<FString, FString> Tools;
			TSortedMap<FString, FString> Toolsets;
			UModelContextProtocolToolHashMappingCommandlet::BuildHashMaps(Names, Tools, Toolsets);

			TestEqual(TEXT("tool count"), Tools.Num(), 3);
			for (const FString& Name : Names)
			{
				const FString* Found = Tools.Find(HashToolIdentifier(Name));
				if (TestNotNull(TEXT("tool hash key present"), Found))
				{
					TestEqual(TEXT("tool hash maps to name"), *Found, Name);
				}
			}
		});

		It("should split toolset prefixes at the last dot", [this]()
		{
			// Matches FToolDescriptor::FromString (and ParseToolsetName in ModelContextProtocolAnalytics.cpp): 'Beta.Nested.Three' -> 'Beta.Nested'.
			const TSet<FString> Names = { TEXT("Alpha.One"), TEXT("Beta.Nested.Three") };

			TSortedMap<FString, FString> Tools;
			TSortedMap<FString, FString> Toolsets;
			UModelContextProtocolToolHashMappingCommandlet::BuildHashMaps(Names, Tools, Toolsets);

			const FString* AlphaEntry = Toolsets.Find(HashToolIdentifier(TEXT("Alpha")));
			if (TestNotNull(TEXT("Alpha toolset present"), AlphaEntry))
			{
				TestEqual(TEXT("Alpha toolset prefix"), *AlphaEntry, TEXT("Alpha"));
			}

			const FString* BetaNestedEntry = Toolsets.Find(HashToolIdentifier(TEXT("Beta.Nested")));
			if (TestNotNull(TEXT("Beta.Nested toolset present"), BetaNestedEntry))
			{
				TestEqual(TEXT("Beta.Nested toolset prefix"), *BetaNestedEntry, TEXT("Beta.Nested"));
			}
		});

		It("should emit an empty-prefix toolset entry when any top-level tool is present", [this]()
		{
			const TSet<FString> Names = { TEXT("top_level_tool"), TEXT("Alpha.One") };

			TSortedMap<FString, FString> Tools;
			TSortedMap<FString, FString> Toolsets;
			UModelContextProtocolToolHashMappingCommandlet::BuildHashMaps(Names, Tools, Toolsets);

			const FString* EmptyEntry = Toolsets.Find(HashToolIdentifier(FString()));
			if (TestNotNull(TEXT("empty-prefix toolset present"), EmptyEntry))
			{
				TestEqual(TEXT("empty-prefix value is the empty string"), *EmptyEntry, FString());
			}
		});

		It("should not emit the empty-prefix entry when every tool is dotted", [this]()
		{
			const TSet<FString> Names = { TEXT("Alpha.One"), TEXT("Beta.Two") };

			TSortedMap<FString, FString> Tools;
			TSortedMap<FString, FString> Toolsets;
			UModelContextProtocolToolHashMappingCommandlet::BuildHashMaps(Names, Tools, Toolsets);

			TestNull(TEXT("empty-prefix toolset absent"), Toolsets.Find(HashToolIdentifier(FString())));
		});

		It("should dedupe the toolset map when multiple tools share a prefix", [this]()
		{
			const TSet<FString> Names = { TEXT("Alpha.One"), TEXT("Alpha.Two"), TEXT("Alpha.Three") };

			TSortedMap<FString, FString> Tools;
			TSortedMap<FString, FString> Toolsets;
			UModelContextProtocolToolHashMappingCommandlet::BuildHashMaps(Names, Tools, Toolsets);

			TestEqual(TEXT("single Alpha toolset entry"), Toolsets.Num(), 1);
		});

		It("should handle an empty input set without producing any entries", [this]()
		{
			const TSet<FString> Names;

			TSortedMap<FString, FString> Tools;
			TSortedMap<FString, FString> Toolsets;
			UModelContextProtocolToolHashMappingCommandlet::BuildHashMaps(Names, Tools, Toolsets);

			TestEqual(TEXT("no tools"), Tools.Num(), 0);
			TestEqual(TEXT("no toolsets"), Toolsets.Num(), 0);
		});

		It("should preserve pre-populated entries when building over an existing mapping", [this]()
		{
			TSortedMap<FString, FString> Tools;
			TSortedMap<FString, FString> Toolsets;
			Tools.Add(TEXT("legacy_tool_hash"), TEXT("Legacy.Renamed"));
			Toolsets.Add(TEXT("legacy_toolset_hash"), TEXT("Legacy"));

			const TSet<FString> Names = { TEXT("New.Tool") };
			UModelContextProtocolToolHashMappingCommandlet::BuildHashMaps(Names, Tools, Toolsets);

			TestEqual(TEXT("legacy tool retained"), Tools.FindRef(TEXT("legacy_tool_hash")), TEXT("Legacy.Renamed"));
			TestEqual(TEXT("legacy toolset retained"), Toolsets.FindRef(TEXT("legacy_toolset_hash")), TEXT("Legacy"));
			TestEqual(TEXT("new tool inserted"), Tools.FindRef(HashToolIdentifier(TEXT("New.Tool"))), TEXT("New.Tool"));
			TestEqual(TEXT("new toolset inserted"), Toolsets.FindRef(HashToolIdentifier(TEXT("New"))), TEXT("New"));
		});
	});

	Describe("ParseHashMapsFromJson", [this]()
	{
		It("should populate the tool and toolset maps from a previously serialized mapping", [this]()
		{
			const FString Json = TEXT("{\"description\":\"test\",\"toolCount\":1,\"toolsetCount\":1,\"tools\":{\"abc\":{\"fullName\":\"Foo.Bar\"}},\"toolsets\":{\"def\":{\"toolsetName\":\"Foo\"}}}");

			TSortedMap<FString, FString> Tools;
			TSortedMap<FString, FString> Toolsets;
			const bool bOk = UModelContextProtocolToolHashMappingCommandlet::ParseHashMapsFromJson(Json, Tools, Toolsets);

			TestTrue(TEXT("parse succeeds"), bOk);
			TestEqual(TEXT("tool entry parsed"), Tools.FindRef(TEXT("abc")), TEXT("Foo.Bar"));
			TestEqual(TEXT("toolset entry parsed"), Toolsets.FindRef(TEXT("def")), TEXT("Foo"));
		});

		It("should merge into pre-populated maps without dropping existing entries", [this]()
		{
			TSortedMap<FString, FString> Tools;
			TSortedMap<FString, FString> Toolsets;
			Tools.Add(TEXT("existing_tool_hash"), TEXT("Existing.Tool"));
			Toolsets.Add(TEXT("existing_toolset_hash"), TEXT("Existing"));

			const FString Json = TEXT("{\"tools\":{\"new_tool_hash\":{\"fullName\":\"New.Tool\"}},\"toolsets\":{\"new_toolset_hash\":{\"toolsetName\":\"New\"}}}");

			const bool bOk = UModelContextProtocolToolHashMappingCommandlet::ParseHashMapsFromJson(Json, Tools, Toolsets);

			TestTrue(TEXT("parse succeeds"), bOk);
			TestEqual(TEXT("existing tool retained"), Tools.FindRef(TEXT("existing_tool_hash")), TEXT("Existing.Tool"));
			TestEqual(TEXT("new tool added"), Tools.FindRef(TEXT("new_tool_hash")), TEXT("New.Tool"));
			TestEqual(TEXT("existing toolset retained"), Toolsets.FindRef(TEXT("existing_toolset_hash")), TEXT("Existing"));
			TestEqual(TEXT("new toolset added"), Toolsets.FindRef(TEXT("new_toolset_hash")), TEXT("New"));
		});

		It("should report failure on malformed JSON", [this]()
		{
			TSortedMap<FString, FString> Tools;
			TSortedMap<FString, FString> Toolsets;

			const bool bOk = UModelContextProtocolToolHashMappingCommandlet::ParseHashMapsFromJson(TEXT("{not valid json"), Tools, Toolsets);

			TestFalse(TEXT("parse fails"), bOk);
		});

		It("should tolerate missing tools or toolsets sections", [this]()
		{
			TSortedMap<FString, FString> Tools;
			TSortedMap<FString, FString> Toolsets;

			const bool bOk = UModelContextProtocolToolHashMappingCommandlet::ParseHashMapsFromJson(TEXT("{\"description\":\"empty\"}"), Tools, Toolsets);

			TestTrue(TEXT("parse succeeds"), bOk);
			TestEqual(TEXT("no tools loaded"), Tools.Num(), 0);
			TestEqual(TEXT("no toolsets loaded"), Toolsets.Num(), 0);
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
