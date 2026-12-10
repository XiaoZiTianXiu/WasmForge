// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_LOW_LEVEL_TESTS

#include "TestHarness.h"
#include "TestCommon/Expectations.h"

#include "Logic/Validators/CoreRedirectsValidator.h"
#include "Logic/Services/SubmitToolServiceProvider.h"
#include "Parameters/SubmitToolParameters.h"

class FCoreRedirectsValidatorTestHelper : public FCoreRedirectsValidator
{
public:
	FCoreRedirectsValidatorTestHelper()
		: FCoreRedirectsValidator(
			FName(TEXT("TestCoreRedirects")),
			FSubmitToolParameters{},
			MakeShared<FSubmitToolServiceProvider>(),
			FString{})
	{}

	void TestPopulateSetFromStringViewOfFile(FAnsiStringView InFile, TSet<FAnsiStringView>& OutSet)
	{
		PopulateSetFromStringViewOfFile(InFile, OutSet);
	}

	bool TestContainsModifiedRedirects(const TSet<FAnsiStringView>& DepotContents, const TArray<FString>& WorkspaceContents)
	{
		return ContainsModifiedRedirects(DepotContents, WorkspaceContents);
	}

	bool TestContainsAnyRedirects(const TArray<FString>& FileContents)
	{
		return ContainsAnyRedirects(FileContents);
	}
};


GROUP_TEST_CASE("CoreRedirectsValidatorTest", "SubmitTool::Logic::Validators::FCoreRedirectsValidator::PopulateSetFromStringViewOfFile::EmptyInput", "[SubmitTool][Logic][Validators][FCoreRedirectsValidator]")
{
	FCoreRedirectsValidatorTestHelper Helper;
	TSet<FAnsiStringView> OutSet;
	Helper.TestPopulateSetFromStringViewOfFile(FAnsiStringView(), OutSet);

	CHECK_EQUALS(TEXT("Empty input produces empty set"), OutSet.Num(), 0);
}

GROUP_TEST_CASE("CoreRedirectsValidatorTest", "SubmitTool::Logic::Validators::FCoreRedirectsValidator::PopulateSetFromStringViewOfFile::SingleLine", "[SubmitTool][Logic][Validators][FCoreRedirectsValidator]")
{
	FCoreRedirectsValidatorTestHelper Helper;
	const char* Data = "OnlyLine";
	TSet<FAnsiStringView> OutSet;
	Helper.TestPopulateSetFromStringViewOfFile(FAnsiStringView(Data, FCStringAnsi::Strlen(Data)), OutSet);

	CHECK_EQUALS(TEXT("Single line produces one entry"), OutSet.Num(), 1);
	CHECK_EQUALS(TEXT("Entry matches the line"), OutSet.Contains(FAnsiStringView("OnlyLine", 8)), true);
}

GROUP_TEST_CASE("CoreRedirectsValidatorTest", "SubmitTool::Logic::Validators::FCoreRedirectsValidator::PopulateSetFromStringViewOfFile::MultipleLines", "[SubmitTool][Logic][Validators][FCoreRedirectsValidator]")
{
	FCoreRedirectsValidatorTestHelper Helper;
	const char* Data = "LineOne\nLineTwo\nLineThree";
	TSet<FAnsiStringView> OutSet;
	Helper.TestPopulateSetFromStringViewOfFile(FAnsiStringView(Data, FCStringAnsi::Strlen(Data)), OutSet);

	CHECK_EQUALS(TEXT("Three lines produce three entries"), OutSet.Num(), 3);
	CHECK_EQUALS(TEXT("First line present"), OutSet.Contains(FAnsiStringView("LineOne", 7)), true);
	CHECK_EQUALS(TEXT("Second line present"), OutSet.Contains(FAnsiStringView("LineTwo", 7)), true);
	CHECK_EQUALS(TEXT("Third line present"), OutSet.Contains(FAnsiStringView("LineThree", 9)), true);
}

GROUP_TEST_CASE("CoreRedirectsValidatorTest", "SubmitTool::Logic::Validators::FCoreRedirectsValidator::PopulateSetFromStringViewOfFile::TrailingNewline", "[SubmitTool][Logic][Validators][FCoreRedirectsValidator]")
{
	FCoreRedirectsValidatorTestHelper Helper;
	const char* Data = "LineOne\nLineTwo\n";
	TSet<FAnsiStringView> OutSet;
	Helper.TestPopulateSetFromStringViewOfFile(FAnsiStringView(Data, FCStringAnsi::Strlen(Data)), OutSet);

	CHECK_EQUALS(TEXT("Trailing newline does not add empty entry"), OutSet.Num(), 2);
	CHECK_EQUALS(TEXT("First line present"), OutSet.Contains(FAnsiStringView("LineOne", 7)), true);
	CHECK_EQUALS(TEXT("Second line present"), OutSet.Contains(FAnsiStringView("LineTwo", 7)), true);
}

GROUP_TEST_CASE("CoreRedirectsValidatorTest", "SubmitTool::Logic::Validators::FCoreRedirectsValidator::ContainsAnyRedirects::EmptyContent", "[SubmitTool][Logic][Validators][FCoreRedirectsValidator]")
{
	FCoreRedirectsValidatorTestHelper Helper;
	TArray<FString> FileContents;
	CHECK_EQUALS(TEXT("Empty content has no redirects"), Helper.TestContainsAnyRedirects(FileContents), false);
}

GROUP_TEST_CASE("CoreRedirectsValidatorTest", "SubmitTool::Logic::Validators::FCoreRedirectsValidator::ContainsAnyRedirects::NoRedirectLines", "[SubmitTool][Logic][Validators][FCoreRedirectsValidator]")
{
	FCoreRedirectsValidatorTestHelper Helper;
	TArray<FString> FileContents = {
		TEXT("[/Script/Engine.Engine]"),
		TEXT("bSmoothFrameRate=True"),
		TEXT("; This is a comment")
	};
	CHECK_EQUALS(TEXT("No redirect lines returns false"), Helper.TestContainsAnyRedirects(FileContents), false);
}

GROUP_TEST_CASE("CoreRedirectsValidatorTest", "SubmitTool::Logic::Validators::FCoreRedirectsValidator::ContainsAnyRedirects::ContainsRedirectLine", "[SubmitTool][Logic][Validators][FCoreRedirectsValidator]")
{
	FCoreRedirectsValidatorTestHelper Helper;
	TArray<FString> FileContents = {
		TEXT("[/Script/Engine.Engine]"),
		TEXT("+PackageRedirects=(OldName=\"/Game/OldPath\",NewName=\"/Game/NewPath\")")
	};
	CHECK_EQUALS(TEXT("File with PackageRedirects line returns true"), Helper.TestContainsAnyRedirects(FileContents), true);
}

GROUP_TEST_CASE("CoreRedirectsValidatorTest", "SubmitTool::Logic::Validators::FCoreRedirectsValidator::ContainsAnyRedirects::RedirectLineWithLeadingWhitespace", "[SubmitTool][Logic][Validators][FCoreRedirectsValidator]")
{
	FCoreRedirectsValidatorTestHelper Helper;
	TArray<FString> FileContents = {
		TEXT("   +PackageRedirects=(OldName=\"/Game/OldPath\",NewName=\"/Game/NewPath\")")
	};
	CHECK_EQUALS(TEXT("Redirect line with leading whitespace returns true"), Helper.TestContainsAnyRedirects(FileContents), true);
}

GROUP_TEST_CASE("CoreRedirectsValidatorTest", "SubmitTool::Logic::Validators::FCoreRedirectsValidator::ContainsAnyRedirects::RedirectLineNotAtStart", "[SubmitTool][Logic][Validators][FCoreRedirectsValidator]")
{
	FCoreRedirectsValidatorTestHelper Helper;
	TArray<FString> FileContents = {
		TEXT("SomeKey=+PackageRedirects")
	};
	CHECK_EQUALS(TEXT("Redirect text mid-line is not detected"), Helper.TestContainsAnyRedirects(FileContents), false);
}

GROUP_TEST_CASE("CoreRedirectsValidatorTest", "SubmitTool::Logic::Validators::FCoreRedirectsValidator::ContainsModifiedRedirects::EmptyWorkspace", "[SubmitTool][Logic][Validators][FCoreRedirectsValidator]")
{
	FCoreRedirectsValidatorTestHelper Helper;
	TSet<FAnsiStringView> DepotContents;
	TArray<FString> WorkspaceContents;
	CHECK_EQUALS(TEXT("Empty workspace has no modified redirects"), Helper.TestContainsModifiedRedirects(DepotContents, WorkspaceContents), false);
}

GROUP_TEST_CASE("CoreRedirectsValidatorTest", "SubmitTool::Logic::Validators::FCoreRedirectsValidator::ContainsModifiedRedirects::AllLinesInDepot", "[SubmitTool][Logic][Validators][FCoreRedirectsValidator]")
{
	FCoreRedirectsValidatorTestHelper Helper;
	const char* LineA = "[/Script/Engine.Engine]";
	const char* LineB = "bSmoothFrameRate=True";

	TSet<FAnsiStringView> DepotContents;
	DepotContents.Add(FAnsiStringView(LineA, FCStringAnsi::Strlen(LineA)));
	DepotContents.Add(FAnsiStringView(LineB, FCStringAnsi::Strlen(LineB)));

	TArray<FString> WorkspaceContents = {
		TEXT("[/Script/Engine.Engine]"),
		TEXT("bSmoothFrameRate=True")
	};

	CHECK_EQUALS(TEXT("Identical content has no modified redirects"), Helper.TestContainsModifiedRedirects(DepotContents, WorkspaceContents), false);
}

GROUP_TEST_CASE("CoreRedirectsValidatorTest", "SubmitTool::Logic::Validators::FCoreRedirectsValidator::ContainsModifiedRedirects::NewNonRedirectLine", "[SubmitTool][Logic][Validators][FCoreRedirectsValidator]")
{
	FCoreRedirectsValidatorTestHelper Helper;
	const char* ExistingLine = "[/Script/Engine.Engine]";

	TSet<FAnsiStringView> DepotContents;
	DepotContents.Add(FAnsiStringView(ExistingLine, FCStringAnsi::Strlen(ExistingLine)));

	TArray<FString> WorkspaceContents = {
		TEXT("[/Script/Engine.Engine]"),
		TEXT("bSomeNewSetting=True")
	};

	CHECK_EQUALS(TEXT("New non-redirect line does not trigger"), Helper.TestContainsModifiedRedirects(DepotContents, WorkspaceContents), false);
}

GROUP_TEST_CASE("CoreRedirectsValidatorTest", "SubmitTool::Logic::Validators::FCoreRedirectsValidator::ContainsModifiedRedirects::NewRedirectLine", "[SubmitTool][Logic][Validators][FCoreRedirectsValidator]")
{
	FCoreRedirectsValidatorTestHelper Helper;
	const char* ExistingLine = "[/Script/Engine.Engine]";

	TSet<FAnsiStringView> DepotContents;
	DepotContents.Add(FAnsiStringView(ExistingLine, FCStringAnsi::Strlen(ExistingLine)));

	TArray<FString> WorkspaceContents = {
		TEXT("[/Script/Engine.Engine]"),
		TEXT("+PackageRedirects=(OldName=\"/Game/OldPath\",NewName=\"/Game/NewPath\")")
	};

	CHECK_EQUALS(TEXT("New PackageRedirects line is detected"), Helper.TestContainsModifiedRedirects(DepotContents, WorkspaceContents), true);
}

GROUP_TEST_CASE("CoreRedirectsValidatorTest", "SubmitTool::Logic::Validators::FCoreRedirectsValidator::ContainsModifiedRedirects::NewRedirectLineWithLeadingWhitespace", "[SubmitTool][Logic][Validators][FCoreRedirectsValidator]")
{
	FCoreRedirectsValidatorTestHelper Helper;
	const char* ExistingLine = "[/Script/Engine.Engine]";

	TSet<FAnsiStringView> DepotContents;
	DepotContents.Add(FAnsiStringView(ExistingLine, FCStringAnsi::Strlen(ExistingLine)));

	TArray<FString> WorkspaceContents = {
		TEXT("[/Script/Engine.Engine]"),
		TEXT("   +PackageRedirects=(OldName=\"/Game/OldPath\",NewName=\"/Game/NewPath\")")
	};

	CHECK_EQUALS(TEXT("New redirect with leading whitespace is detected"), Helper.TestContainsModifiedRedirects(DepotContents, WorkspaceContents), true);
}

GROUP_TEST_CASE("CoreRedirectsValidatorTest", "SubmitTool::Logic::Validators::FCoreRedirectsValidator::ContainsModifiedRedirects::ExistingRedirectLineUnchanged", "[SubmitTool][Logic][Validators][FCoreRedirectsValidator]")
{
	FCoreRedirectsValidatorTestHelper Helper;
	const char* ExistingLine = "[/Script/Engine.Engine]";
	const char* RedirectLine = "+PackageRedirects=(OldName=\"/Game/OldPath\",NewName=\"/Game/NewPath\")";

	TSet<FAnsiStringView> DepotContents;
	DepotContents.Add(FAnsiStringView(ExistingLine, FCStringAnsi::Strlen(ExistingLine)));
	DepotContents.Add(FAnsiStringView(RedirectLine, FCStringAnsi::Strlen(RedirectLine)));

	TArray<FString> WorkspaceContents = {
		TEXT("[/Script/Engine.Engine]"),
		TEXT("+PackageRedirects=(OldName=\"/Game/OldPath\",NewName=\"/Game/NewPath\")")
	};

	CHECK_EQUALS(TEXT("Unchanged redirect line is not detected as modified"), Helper.TestContainsModifiedRedirects(DepotContents, WorkspaceContents), false);
}

#endif
