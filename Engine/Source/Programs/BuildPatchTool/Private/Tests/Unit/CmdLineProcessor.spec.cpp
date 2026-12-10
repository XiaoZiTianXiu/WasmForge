// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Common/CmdLineProcessor.h"
#include "Misc/Paths.h"
#include "Tests/TestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FCmdLineProcessorSpec, "BuildPatchTool.Unit", EAutomationTestFlags::ProductFilter | EAutomationTestFlags_ApplicationContextMask)
// Unit factory to simplify test code
FCmdLineProcessor UnitFactory(TArray<const TCHAR*>);
// Data for each test
FString WorkingDirectory = TEXT("spec/working/dir");
#if UE_BUILD_DEBUG && PLATFORM_MAC
const TCHAR* ExpectedEngineFlags = TEXT("-bForceSmokeTests -usehyperthreading -unattended -NOCONSOLE -NODEBUGOUTPUT  -UseNSURLSession");
#elif UE_BUILD_DEBUG
const TCHAR* ExpectedEngineFlags = TEXT("-bForceSmokeTests -usehyperthreading -unattended -NOCONSOLE -NODEBUGOUTPUT");
#elif PLATFORM_MAC
const TCHAR* ExpectedEngineFlags = TEXT("-usehyperthreading -unattended -NOCONSOLE -NODEBUGOUTPUT  -UseNSURLSession");
#else
const TCHAR* ExpectedEngineFlags = TEXT("-usehyperthreading -unattended -NOCONSOLE -NODEBUGOUTPUT");
#endif
FString ArgToUse;
FString TestData;
// Helpers to tidy up test
TArray<const TCHAR*> CreateArgsFromTestData();
TArray<const TCHAR*> CreateTestArgs(const TCHAR*);
TArray<const TCHAR*> CreateTypographicTestArgs(const TCHAR*, bool bMultipleTypographicDashes = false);
FString CreateExpectation(const TCHAR*);
void TestArgsResult(TArray<const TCHAR*>, const FString&);
END_DEFINE_SPEC(FCmdLineProcessorSpec)

void FCmdLineProcessorSpec::Define()
{
	Describe("FCmdLineProcessor", [&]()
	{
		Describe("ProcessDragAndDrop", [&]()
		{
			It("should convert plain file list into full ExtractMetadata args.", [&]()
			{
				TArray<const TCHAR*> DragAndDropArgs = 
				{
					// The first argument is always by the processor since it will always just be the running exe path
					TEXT("some path to exe"),
					TEXT("foo"),
					TEXT("bar"),
				};

				const FString ExpectedCommandLine = FString::Printf(TEXT("%s -mode=ExtractMetadata -outputformat=human -openoutput -inputfile=\"%s\" -outputfile=\"%s\" -inputfile=\"%s\" -outputfile=\"%s\""),
					ExpectedEngineFlags,
					*FPaths::Combine(WorkingDirectory,TEXT("foo")),
					*FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("foo.txt")),
					*FPaths::Combine(WorkingDirectory, TEXT("bar")),
					*FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("bar.txt")));

				TestArgsResult(DragAndDropArgs, ExpectedCommandLine);
			});
		});

		Describe("SanitiseCommandline", [&]()
		{
			It("should replace typographic leading dashes and quotes.", [&]()
			{
				ArgToUse = TEXT("TestParam");
				TestArgsResult(CreateTypographicTestArgs(TEXT("value")), CreateExpectation(TEXT("value")));
			});

			It("should collapse typographic double leading dashes to single.", [&]()
			{
				ArgToUse = TEXT("TestParam");
				TestArgsResult(CreateTypographicTestArgs(TEXT("value"), true), CreateExpectation(TEXT("value")));
			});

			It("should collapse mixed normal and typographic leading dashes to single.", [&]()
			{
				// Normal dash followed by typographic en-dash: -\u2013TestParam="value"
				ArgToUse = TEXT("TestParam");
				TestData = FString::Printf(TEXT("-\u2013%s=\"value\""), *ArgToUse);
				TestArgsResult(CreateArgsFromTestData(), CreateExpectation(TEXT("value")));
			});

			It("should sanitise fully-quoted token with typographic quotes and dashes.", [&]()
			{
				// Fully-quoted with typographic outer quotes, inner quotes, and dash: \u201C\u2013TestParam=\u201Cvalue\u201D\u201D
				ArgToUse = TEXT("TestParam");
				TestData = FString::Printf(TEXT("\u201C\u2013%s=\u201Cvalue\u201D\u201D"), *ArgToUse);
				TestArgsResult(CreateArgsFromTestData(), CreateExpectation(TEXT("value")));
			});

			It("should sanitise inner typographic quotes in fully-quoted token.", [&]()
			{
				// Fully-quoted with normal outer quotes but typographic inner quotes: "-TestParam=\u201Cvalue\u201D"
				ArgToUse = TEXT("TestParam");
				TestData = FString::Printf(TEXT("\"-%s=\u201Cvalue\u201D\""), *ArgToUse);
				TestArgsResult(CreateArgsFromTestData(), CreateExpectation(TEXT("value")));
			});

			It("should sanitise typographic quotes around empty value.", [&]()
			{
				ArgToUse = TEXT("TestParam");
				TestData = FString::Printf(TEXT("\u2013%s=\u201C\u201D"), *ArgToUse);
				TestArgsResult(CreateArgsFromTestData(), CreateExpectation(TEXT("")));
			});

			It("should preserve typographic chars inside values.", [&]()
			{
				ArgToUse = TEXT("TestParam");
				TestArgsResult(CreateTestArgs(TEXT("hello\u2013world")), CreateExpectation(TEXT("hello\u2013world")));
			});

			It("should not modify clean input.", [&]()
			{
				ArgToUse = TEXT("TestParam");
				TestArgsResult(CreateTestArgs(TEXT("clean")), CreateExpectation(TEXT("clean")));
			});

		});

		Describe("ConvertCommandlinePaths", [&]()
		{
			It("should collapse AppLaunch paths.", [&]()
			{
				ArgToUse = TEXT("AppLaunch");
				
				const FString PutLines127Expected = CreateExpectation(TEXT("subDir2/sub1/putLines_1.2.7.txt"));
				const FString FizzExpected = CreateExpectation(TEXT("fizz.txt"));
				
				TestArgsResult(CreateTestArgs(TEXT("subDir2/../subDir2/sub1/putLines_1.2.7.txt")), PutLines127Expected);
				TestArgsResult(CreateTestArgs(TEXT("subDir2/sub1/../sub1/putLines_1.2.7.txt")), PutLines127Expected);
				TestArgsResult(CreateTestArgs(TEXT("subDir2/sub1/../../subDir2/sub1/putLines_1.2.7.txt")), PutLines127Expected);
				TestArgsResult(CreateTestArgs(TEXT("Relative/Path/2/../../../fizz.txt")), FizzExpected);
				TestArgsResult(CreateTestArgs(TEXT("./fizz.txt")), FizzExpected);
				TestArgsResult(CreateTestArgs(TEXT("fizz.txt")), FizzExpected);
				TestArgsResult(CreateTestArgs(TEXT("subDir2/sub1/putLines_1.2.7.txt")), PutLines127Expected);
				TestArgsResult(CreateTestArgs(TEXT("subDir2\\sub1\\putLines_1.2.7.txt")), PutLines127Expected);
				TestArgsResult(CreateTestArgs(TEXT("Relative\\Path\\2\\..\\..\\..\\fizz.txt")), FizzExpected);
			});

			It("should convert BuildRoot to absolute paths.", [&]()
			{
				ArgToUse = TEXT("BuildRoot");

				const FString AbsoluteSub1 = FPaths::Combine(WorkingDirectory, TEXT("subDir2/sub1/"));
				const FString AbsoluteFizz = FPaths::Combine(WorkingDirectory, TEXT("fizz/"));
				
				const FString Sub1Expected = CreateExpectation(*AbsoluteSub1);
				const FString FizzExpected = CreateExpectation(*AbsoluteFizz);
				const FString MultiPathExpected = CreateExpectation(*FString::Join(TArray<FString>{ AbsoluteSub1, AbsoluteFizz }, TEXT(",")));
				
				TestArgsResult(CreateTestArgs(TEXT("subDir2/../subDir2/sub1/")), Sub1Expected);
				TestArgsResult(CreateTestArgs(TEXT("subDir2/sub1/../sub1/")), Sub1Expected);
				TestArgsResult(CreateTestArgs(TEXT("subDir2/sub1/../../subDir2/sub1/")), Sub1Expected);
				TestArgsResult(CreateTestArgs(TEXT("Relative/Path/2/../../../fizz/")), FizzExpected);
				TestArgsResult(CreateTestArgs(TEXT("./fizz/")), FizzExpected);
				TestArgsResult(CreateTestArgs(TEXT("fizz/")), FizzExpected);
				TestArgsResult(CreateTestArgs(TEXT("subDir2/sub1/")), Sub1Expected);
				TestArgsResult(CreateTestArgs(TEXT("subDir2\\sub1\\")), Sub1Expected);
				TestArgsResult(CreateTestArgs(TEXT("Relative\\Path\\2\\..\\..\\..\\fizz/")), FizzExpected);

				TestArgsResult(CreateTestArgs(TEXT("subDir2/sub1/../sub1/,./fizz/")), MultiPathExpected);
			});

			It("should not affect params provided empty or whitespace.", [&]()
			{
				const TCHAR* EmptyString = TEXT("");
				const TCHAR* Whitespace1 = TEXT(" ");
				const TCHAR* Whitespace2 = TEXT("\t");
				const TCHAR* Whitespace3 = TEXT(" \t   \t");
				
				for (const TCHAR* ArgUnderTest : { TEXT("BuildRoot"), TEXT("AppLaunch") })
				{
					ArgToUse = ArgUnderTest;
					TestArgsResult(CreateTestArgs(EmptyString), CreateExpectation(EmptyString));
					TestArgsResult(CreateTestArgs(Whitespace1), CreateExpectation(Whitespace1));
					TestArgsResult(CreateTestArgs(Whitespace2), CreateExpectation(Whitespace2));
					TestArgsResult(CreateTestArgs(Whitespace3), CreateExpectation(Whitespace3));
				}
			});
		});
	});
}

FCmdLineProcessor FCmdLineProcessorSpec::UnitFactory(TArray<const TCHAR*> Args)
{
	return FCmdLineProcessor(Args.Num(), const_cast<TCHAR**>(Args.GetData()), WorkingDirectory, [](const FString&) {});
}

TArray<const TCHAR*> FCmdLineProcessorSpec::CreateArgsFromTestData()
{
	return
	{
		// The first argument is always ignored by the processor since it will always just be the running exe path
		TEXT("some path to exe"),
		TEXT("-mode=UploadBinary"),
		*TestData,
		TEXT("-AppArgs=")
	};
}

TArray<const TCHAR*> FCmdLineProcessorSpec::CreateTestArgs(const TCHAR* Value)
{
	TestData = FString::Printf(TEXT("-%s=\"%s\""), *ArgToUse, Value);
	return CreateArgsFromTestData();
}

TArray<const TCHAR*> FCmdLineProcessorSpec::CreateTypographicTestArgs(const TCHAR* Value, bool bMultipleTypographicDashes)
{
	// Same structure as CreateTestArgs but with typographic dashes and U+201C/U+201D curly quotes
	const TCHAR* DashPrefix = bMultipleTypographicDashes ? TEXT("\u2014\u2012") : TEXT("\u2013");
	TestData = FString::Printf(TEXT("%s%s=\u201C%s\u201D"), DashPrefix, *ArgToUse, Value);
	return CreateArgsFromTestData();
}

FString FCmdLineProcessorSpec::CreateExpectation(const TCHAR* Value)
{
	return FString::Printf(TEXT("%s -mode=UploadBinary -%s=\"%s\" -AppArgs="), ExpectedEngineFlags, *ArgToUse, Value);
}

void FCmdLineProcessorSpec::TestArgsResult(TArray<const TCHAR*> Args, const FString& Expected)
{
	FCmdLineProcessor CmdLineProcessor = UnitFactory(Args);

	CmdLineProcessor.ProcessDragAndDrop();
	TEST_TRUE(CmdLineProcessor.ProcessCommandlineFiles());
	TEST_TRUE(CmdLineProcessor.HandleLegacyCommandline());
	TEST_TRUE(CmdLineProcessor.ConvertCommandlinePaths());
	CmdLineProcessor.AddDesiredEngineFlags();

	const FString& EngineString = CmdLineProcessor.GetEngineString();
	TEST_EQUAL(EngineString, Expected);
}

#endif //WITH_DEV_AUTOMATION_TESTS
