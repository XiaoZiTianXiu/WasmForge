// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#include "CapabilityMarkdownParser.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::AgentCapability::Tests
{
	const auto TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter | EAutomationTestFlags::CriticalPriority;

BEGIN_DEFINE_SPEC(FCapabilityMarkdownParserSpec, "AIAssistant.Toolsets.AgentPluginToolset.CapabilityMarkdownParser", TestFlags)
END_DEFINE_SPEC(FCapabilityMarkdownParserSpec)

void FCapabilityMarkdownParserSpec::Define()
{
	It("Parses plain, quoted, literal, and folded fields.", [this]()
	{
		UE::AgentCapability::Private::FCapabilityMarkdownFile Parsed;
		TestTrue(TEXT("Plain fields parsed"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\nname: plain-name\ndescription: A plain description.\n---\nBody"), Parsed));
		TestEqual(TEXT("Plain name"), Parsed.Fields.FindRef(TEXT("name")), FString(TEXT("plain-name")));
		TestEqual(TEXT("Plain description"), Parsed.Fields.FindRef(TEXT("description")), FString(TEXT("A plain description.")));
		TestTrue(TEXT("Quoted fields parsed"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\nname: \"quoted-name\"\ndescription: 'A quoted description.'\n---\nBody"), Parsed));
		TestEqual(TEXT("Quoted name"), Parsed.Fields.FindRef(TEXT("name")), FString(TEXT("quoted-name")));
		TestEqual(TEXT("Quoted description"), Parsed.Fields.FindRef(TEXT("description")), FString(TEXT("A quoted description.")));
		TestTrue(TEXT("Literal field parsed"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription: |\n  First line.\n  Second line.\n---\nBody"), Parsed));
		TestEqual(TEXT("Literal description"), Parsed.Fields.FindRef(TEXT("description")), FString(TEXT("First line.\nSecond line.\n")));
		TestTrue(TEXT("Folded field parsed"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription: >\n  First part\n  second part.\n---\nBody"), Parsed));
		TestEqual(TEXT("Folded description"), Parsed.Fields.FindRef(TEXT("description")), FString(TEXT("First part second part.\n")));
		TestTrue(TEXT("More-indented folded field parsed"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription: >\n  First line.\n    Indented detail.\n  Last line.\n---\nBody"), Parsed));
		TestEqual(TEXT("More-indented folded lines preserve breaks"), Parsed.Fields.FindRef(TEXT("description")), FString(TEXT("First line.\n  Indented detail.\nLast line.\n")));
		TestTrue(TEXT("Blank line after more-indented folded text parsed"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription: >\n  First line.\n    Indented detail.\n\n  Last line.\n---\nBody"), Parsed));
		TestEqual(TEXT("Blank line after more-indented text preserves both breaks"), Parsed.Fields.FindRef(TEXT("description")), FString(TEXT("First line.\n  Indented detail.\n\nLast line.\n")));
	});

	It("Parses comments and block chomping indicators.", [this]()
	{
		UE::AgentCapability::Private::FCapabilityMarkdownFile Parsed;
		TestTrue(TEXT("Commented scalar parsed"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\nname: visible # hidden\ndescription: value\n---\nBody"), Parsed));
		TestEqual(TEXT("Plain scalar comment removed"), Parsed.Fields.FindRef(TEXT("name")), FString(TEXT("visible")));
		TestTrue(TEXT("Commented quoted scalars parsed"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\nname: \"quoted\" # hidden\ndescription: 'quoted description' # hidden\n---\nBody"), Parsed));
		TestEqual(TEXT("Double-quoted scalar comment removed"), Parsed.Fields.FindRef(TEXT("name")), FString(TEXT("quoted")));
		TestEqual(TEXT("Single-quoted scalar comment removed"), Parsed.Fields.FindRef(TEXT("description")), FString(TEXT("quoted description")));
		TestTrue(TEXT("Commented continued scalar parsed"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription: first\n  second # hidden\n---\nBody"), Parsed));
		TestEqual(TEXT("Continued scalar comment removed"), Parsed.Fields.FindRef(TEXT("description")), FString(TEXT("first second")));
		TestTrue(TEXT("Comment-only continued scalar parsed"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription: first\n  # hidden\n  second\n---\nBody"), Parsed));
		TestEqual(TEXT("Comment-only continued line removed"), Parsed.Fields.FindRef(TEXT("description")), FString(TEXT("first second")));
		TestTrue(TEXT("Commented continued quoted scalars parsed"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\nname: \"first\n  second # visible\" # hidden\ndescription: 'third\n  fourth # visible' # hidden\n---\nBody"), Parsed));
		TestEqual(TEXT("Double-quoted continued scalar content preserved"), Parsed.Fields.FindRef(TEXT("name")), FString(TEXT("first second # visible")));
		TestEqual(TEXT("Single-quoted continued scalar content preserved"), Parsed.Fields.FindRef(TEXT("description")), FString(TEXT("third fourth # visible")));
		TestTrue(TEXT("Commented block parsed"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription: | # comment-with-hyphen\n  First line.\n---\nBody"), Parsed));
		TestEqual(TEXT("Comment hyphen does not strip"), Parsed.Fields.FindRef(TEXT("description")), FString(TEXT("First line.\n")));
		TestTrue(TEXT("Tab-commented block parsed"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription: |-\t# comment\n  First line.\n---\nBody"), Parsed));
		TestEqual(TEXT("Tab comment recognized"), Parsed.Fields.FindRef(TEXT("description")), FString(TEXT("First line.")));
		TestTrue(TEXT("Keep block parsed"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription: |+\n  First line.\n  \n  \n---\nBody"), Parsed));
		TestEqual(TEXT("Keep preserves trailing line endings"), Parsed.Fields.FindRef(TEXT("description")), FString(TEXT("First line.\n\n\n")));
		TestTrue(TEXT("Folded keep block parsed"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription: >+\n  First line.\n    Indented detail.\n  \n---\nBody"), Parsed));
		TestEqual(TEXT("Folded keep preserves trailing line endings"), Parsed.Fields.FindRef(TEXT("description")), FString(TEXT("First line.\n  Indented detail.\n\n")));
	});

	It("Ignores unsupported fields with indented and indentationless sequences.", [this]()
	{
		const TCHAR* Documents[] =
		{
			TEXT("---\nallowed-tools:\n- Read\n- Write\nname: expected\ndescription: Preserved.\n---\nBody"),
			TEXT("---\nallowed-tools:\n  - Read\n  - Write\nname: expected\ndescription: Preserved.\n---\nBody"),
			TEXT("---\nallowed-tools: # ignored\n- Read\n# list comment\n\n- name: nested\n  description: hidden\n  tools:\n  - Write\n-\n  - nested\nname: expected\ndescription: Preserved.\n---\nBody"),
		};
		for (const TCHAR* Document : Documents)
		{
			UE::AgentCapability::Private::FCapabilityMarkdownFile Parsed;
			if (TestTrue(TEXT("Ignored sequence parsed"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(Document, Parsed)))
			{
				TestEqual(TEXT("Following name preserved"), Parsed.Fields.FindRef(TEXT("name")), FString(TEXT("expected")));
				TestEqual(TEXT("Following description preserved"), Parsed.Fields.FindRef(TEXT("description")), FString(TEXT("Preserved.")));
				TestEqual(TEXT("Body preserved"), Parsed.Body, FString(TEXT("Body")));
				TestEqual(TEXT("Only supported fields retained"), Parsed.Fields.Num(), 2);
			}
		}
		UE::AgentCapability::Private::FCapabilityMarkdownFile Parsed;
		TestFalse(TEXT("Malformed line after ignored list rejected"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\nallowed-tools:\n- Read\nmalformed line\n---\nBody"), Parsed));
		TestFalse(TEXT("Malformed supported value after ignored list rejected"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\nallowed-tools:\n- Read\ndescription: [invalid]\n---\nBody"), Parsed));
	});

	It("Recognizes only exact lowercase metadata keys in either order.", [this]()
	{
		const TCHAR* Documents[] =
		{
			TEXT("---\nName: ignored\nname: expected\nDESCRIPTION: ignored\ndescription: Preserved.\n---\nBody"),
			TEXT("---\nname: expected\nName: ignored\ndescription: Preserved.\nDescription: ignored\n---\nBody"),
		};
		for (const TCHAR* Document : Documents)
		{
			UE::AgentCapability::Private::FCapabilityMarkdownFile Parsed;
			if (TestTrue(TEXT("Mixed-case fields parsed"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(Document, Parsed)))
			{
				TestEqual(TEXT("Exact name retained"), Parsed.Fields.FindRef(TEXT("name")), FString(TEXT("expected")));
				TestEqual(TEXT("Exact description retained"), Parsed.Fields.FindRef(TEXT("description")), FString(TEXT("Preserved.")));
				TestEqual(TEXT("Unsupported spellings not stored"), Parsed.Fields.Num(), 2);
				for (const auto& Field : Parsed.Fields)
				{
					TestTrue(TEXT("Stored key is canonical"), Field.Key.Equals(TEXT("name"), ESearchCase::CaseSensitive) || Field.Key.Equals(TEXT("description"), ESearchCase::CaseSensitive));
				}
			}
		}
		UE::AgentCapability::Private::FCapabilityMarkdownFile Parsed;
		TestTrue(TEXT("Only unsupported spellings ignored"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\nName: ignored\nDescription: ignored\n---\nBody"), Parsed));
		TestTrue(TEXT("No supported fields synthesized"), Parsed.Fields.IsEmpty());
		TestFalse(TEXT("Duplicate exact name rejected"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\nname: first\nname: second\n---\nBody"), Parsed));
	});

	It("Folds plain and quoted scalar continuations by scalar style.", [this]()
	{
		const struct
		{
			const TCHAR* Label;
			const TCHAR* Scalar;
			const TCHAR* Expected;
		} Cases[] =
		{
			{ TEXT("Plain uneven indentation"), TEXT("first\n    second\n  third"), TEXT("first second third") },
			{ TEXT("Single quoted uneven indentation"), TEXT("'first\n    second\n  third'"), TEXT("first second third") },
			{ TEXT("Double quoted uneven indentation"), TEXT("\"first\n    second\n  third\""), TEXT("first second third") },
			{ TEXT("Plain paragraph"), TEXT("first\n\n    second\n  third"), TEXT("first\nsecond third") },
			{ TEXT("Single quoted paragraph"), TEXT("'first\n\n    second\n  third'"), TEXT("first\nsecond third") },
			{ TEXT("Double quoted paragraph"), TEXT("\"first\n\n    second\n  third\""), TEXT("first\nsecond third") },
			{ TEXT("Two blank lines"), TEXT("\"first\n\n\n  second\""), TEXT("first\n\nsecond") },
			{ TEXT("Plain trailing spaces"), TEXT("first   \n    second   \n  third"), TEXT("first second third") },
			{ TEXT("Quoted significant outer spaces"), TEXT("\"  first   \n    second  \""), TEXT("  first second  ") },
			{ TEXT("Quoted hash text"), TEXT("\"first\n  # literal comment\n    third\""), TEXT("first # literal comment third") },
			{ TEXT("Escaped physical break"), TEXT("\"first\\\n    second\""), TEXT("firstsecond") },
			{ TEXT("Spaces before escaped physical break"), TEXT("\"first   \\\n  second\""), TEXT("first   second") },
			{ TEXT("Escaped break then blank"), TEXT("\"first\\\n\n    second\""), TEXT("first\nsecond") },
			{ TEXT("Even backslashes before break"), TEXT("\"first\\\\\n    second\""), TEXT("first\\ second") },
			{ TEXT("Supported escapes"), TEXT("\"first\\n\\t\n    second \\\"quoted\\\" \\\\ \\/\""), TEXT("first\n\t second \"quoted\" \\ /") },
			{ TEXT("Quote starts on next line"), TEXT("\n  \"Use when: X\""), TEXT("Use when: X") },
			{ TEXT("Single quote starts on next line"), TEXT("\n  'Use when: X'"), TEXT("Use when: X") },
			{ TEXT("Comment before continued quote"), TEXT("# ignored\n  \"Use # literal\""), TEXT("Use # literal") },
			{ TEXT("Quoted collection-like text"), TEXT("\"Steps:\n  - one\n  ? question\n  [second]\n  {key: value}\n  &anchor\n  *alias\n  !tag\""), TEXT("Steps: - one ? question [second] {key: value} &anchor *alias !tag") },
			{ TEXT("Single quoted collection-like text"), TEXT("'Steps:\n  - one\n  ? question\n  [second]\n  {key: value}\n  &anchor\n  *alias\n  !tag'"), TEXT("Steps: - one ? question [second] {key: value} &anchor *alias !tag") },
			{ TEXT("Plain continuation indicators"), TEXT("first\n  [second]\n  - third"), TEXT("first [second] - third") },
			{ TEXT("Inline double-quoted mapping text"), TEXT("\"Note: use this\""), TEXT("Note: use this") },
			{ TEXT("Inline single-quoted mapping text"), TEXT("'Note: use this'"), TEXT("Note: use this") },
			{ TEXT("Inline URL"), TEXT("See https://x"), TEXT("See https://x") },
			{ TEXT("Inline time"), TEXT("Runs at 10:30"), TEXT("Runs at 10:30") },
			{ TEXT("URL on first continuation"), TEXT("\n  See https://x"), TEXT("See https://x") },
			{ TEXT("Time on first continuation"), TEXT("\n  Runs at 10:30"), TEXT("Runs at 10:30") },
			{ TEXT("URL on later continuation"), TEXT("\n  See this\n  at https://x"), TEXT("See this at https://x") },
			{ TEXT("Time on later continuation"), TEXT("\n  Runs daily\n  at 10:30"), TEXT("Runs daily at 10:30") },
			{ TEXT("Colon after inline value"), TEXT("Use this\n  at https://x by 10:30"), TEXT("Use this at https://x by 10:30") },
			{ TEXT("Colons after comments and blanks"), TEXT("\n  # ignored: comment\n\n  See https://x\n\n  at 10:30 # hidden: comment"), TEXT("See https://x\nat 10:30") },
			{ TEXT("Multiple plain colons"), TEXT("\n  See https://x:8080/a:b\n  at 10:30:00"), TEXT("See https://x:8080/a:b at 10:30:00") },

		};
		for (const auto& Case : Cases)
		{
			UE::AgentCapability::Private::FCapabilityMarkdownFile Parsed;
			const FString Document = FString::Printf(TEXT("---\ndescription: %s\n---\nBody"), Case.Scalar);
			if (TestTrue(FString::Printf(TEXT("%s parsed"), Case.Label), UE::AgentCapability::Private::TryParseCapabilityMarkdown(Document, Parsed)))
			{
				TestEqual(FString::Printf(TEXT("%s value"), Case.Label), Parsed.Fields.FindRef(TEXT("description")), FString(Case.Expected));
			}
		}
	});

	It("Rejects invalid block scalar headers.", [this]()
	{
		UE::AgentCapability::Private::FCapabilityMarkdownFile Parsed;
		TestFalse(TEXT("Inline content rejected"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription: | inline content\n  Hidden line.\n---\nBody"), Parsed));
		TestFalse(TEXT("Duplicate chomping indicator rejected"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription: |+-\n  Hidden line.\n---\nBody"), Parsed));
		TestFalse(TEXT("Literal indentation indicator rejected"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription: |2\n    Indented line.\n---\nBody"), Parsed));
		TestFalse(TEXT("Folded indentation indicator rejected"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription: >2\n    Indented line.\n---\nBody"), Parsed));
		TestFalse(TEXT("Unsupported double-quoted escape rejected"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription: \"Invalid \\q escape.\"\n---\nBody"), Parsed));
		TestFalse(TEXT("Unsupported escaped space before physical break rejected"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription: \"first\\   \n  second\"\n---\nBody"), Parsed));
		TestFalse(TEXT("Unescaped internal double quote rejected"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription: \"Invalid \"quoted\" text.\"\n---\nBody"), Parsed));
		TestFalse(TEXT("Unescaped internal single quote rejected"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription: 'Invalid 'quoted' text.'\n---\nBody"), Parsed));
		TestFalse(TEXT("Duplicate field rejected"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription: First.\ndescription: Second.\n---\nBody"), Parsed));
		TestFalse(TEXT("Malformed top-level line rejected"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription: Valid description.\nmalformed line\n---\nBody"), Parsed));
	});

	It("Rejects YAML collections, aliases, anchors, and tags.", [this]()
	{
		UE::AgentCapability::Private::FCapabilityMarkdownFile Parsed;
		TestFalse(TEXT("Flow sequence rejected"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription: [first, second]\n---\nBody"), Parsed));
		TestFalse(TEXT("Flow mapping rejected"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription: {name: value}\n---\nBody"), Parsed));
		TestFalse(TEXT("Alias rejected"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription: *shared\n---\nBody"), Parsed));
		TestFalse(TEXT("Anchor rejected"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription: &shared value\n---\nBody"), Parsed));
		TestFalse(TEXT("Tag rejected"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription: !text value\n---\nBody"), Parsed));
		TestFalse(TEXT("Block sequence rejected"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription:\n  - first\n  - second\n---\nBody"), Parsed));
		TestFalse(TEXT("Block mapping rejected"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription:\n  key: value\n---\nBody"), Parsed));
		TestFalse(TEXT("Mapping on later plain continuation rejected"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription:\n  Use this\n  when: X\n---\nBody"), Parsed));
		TestFalse(TEXT("Mapping after plain continuation comment and blank rejected"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription:\n  Use this\n  # comment\n\n  when: X\n---\nBody"), Parsed));
		TestFalse(TEXT("Tab-separated block mapping rejected"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription:\n  key:\tvalue\n---\nBody"), Parsed));
		TestFalse(TEXT("Terminal colon block mapping rejected"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription:\n  key:\n---\nBody"), Parsed));
		TestFalse(TEXT("Tab-separated mapping on later continuation rejected"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription:\n  Use this\n  when:\tX\n---\nBody"), Parsed));
		TestFalse(TEXT("Terminal colon on later continuation rejected"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription:\n  Use this\n  when:\n---\nBody"), Parsed));
		TestFalse(TEXT("Mapping separator after URL colon rejected"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription:\n  https://x: value\n---\nBody"), Parsed));
		TestFalse(TEXT("Later mapping separator after time colon rejected"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription:\n  Use this\n  10:30: value\n---\nBody"), Parsed));
		TestFalse(TEXT("Inline mapping separator rejected"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription: Note: use this\n---\nBody"), Parsed));
		TestFalse(TEXT("Inline tab-separated mapping rejected"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription: when:\tX\n---\nBody"), Parsed));
		TestFalse(TEXT("Inline terminal colon rejected"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription: when:\n---\nBody"), Parsed));
		TestFalse(TEXT("Mapping after inline plain scalar rejected"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription: first\n  when: X\n---\nBody"), Parsed));
		TestFalse(TEXT("Mapping after later inline plain continuation rejected"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription: first\n  second\n  when: X\n---\nBody"), Parsed));
		TestFalse(TEXT("Mapping after inline URL rejected"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription: See https://x\n  when: X\n---\nBody"), Parsed));
		TestFalse(TEXT("Mapping after comment-only inline header rejected"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription: # ignored\n  first\n  when: X\n---\nBody"), Parsed));
		TestTrue(TEXT("Mapping-like text on later double-quoted continuation parsed"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription:\n  \"Use this\n  when: X\"\n---\nBody"), Parsed));
		TestEqual(TEXT("Double-quoted mapping-like continuation preserved"), Parsed.Fields.FindRef(TEXT("description")), FString(TEXT("Use this when: X")));
		TestTrue(TEXT("Mapping-like text on later single-quoted continuation parsed"), UE::AgentCapability::Private::TryParseCapabilityMarkdown(TEXT("---\ndescription:\n  'Use this\n  when: X'\n---\nBody"), Parsed));
		TestEqual(TEXT("Single-quoted mapping-like continuation preserved"), Parsed.Fields.FindRef(TEXT("description")), FString(TEXT("Use this when: X")));
	});
}

}

#endif
