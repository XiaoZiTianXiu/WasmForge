// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "BlueprintDslTestFixture.h"
#include "BlueprintDslShared.h"

#include "GameplayTagContainer.h"
#include "GameplayTagsManager.h"
#include "GraphDsl/DslFormatter.h"

// Unity builds concatenate files; scoping keeps these using-directives out of later files.
namespace BlueprintDslGameplayTagTestScope
{

using namespace UE::GraphDsl;
using namespace UE::GraphDsl::BlueprintDsl;

BEGIN_DEFINE_SPEC(FBlueprintDslGameplayTagSpec, "GraphDsl.Blueprint.Shared.GameplayTag", BlueprintDslTest::SpecFlags)
	// Reads a stored pin default and writes the form back, as raising and lowering a pin do.
	FString RoundTrip(const UScriptStruct& Struct, const FString& Stored, FString& OutForm)
	{
		FBpPinFacts Facts;
		Facts.Category = EBpPinCategory::Struct;
		Facts.Struct = &Struct;
		FString Error;
		const FDslForm Form = PinDefaultForm(Stored, Struct.GetName(), Facts, &Error);
		OutForm = FDslFormatter::FormatInline(Form);
		FString Text;
		if (!PinValueFormText(Form, Facts, Struct.GetName(), Text, Error))
		{
			AddError(FString::Printf(TEXT("%s does not write back: %s"), *OutForm, *Error));
		}
		return Text;
	}
END_DEFINE_SPEC(FBlueprintDslGameplayTagSpec)

void FBlueprintDslGameplayTagSpec::Define()
{
	Describe(TEXT("PinDefaults"), [this]()
	{
		It(TEXT("round-trips a tag and a tag container default"), [this]()
		{
			const FGameplayTag First = UGameplayTagsManager::Get().AddNativeGameplayTag(FName(TEXT("BlueprintDsl.Test.CodecTagA")));
			const FGameplayTag Second = UGameplayTagsManager::Get().AddNativeGameplayTag(FName(TEXT("BlueprintDsl.Test.CodecTagB")));

			FString Stored;
			FGameplayTag::StaticStruct()->ExportText(Stored, &First, nullptr, nullptr, PPF_None, nullptr);
			FString Form;
			TestEqualSensitive(TEXT("tag text survives"), RoundTrip(*FGameplayTag::StaticStruct(), Stored, Form), Stored);
			TestTrue(FString::Printf(TEXT("tag form %s names the tag"), *Form), Form.Contains(First.GetTagName().ToString()));

			FGameplayTagContainer Container;
			Container.AddTag(First);
			Container.AddTag(Second);
			Stored.Reset();
			FGameplayTagContainer::StaticStruct()->ExportText(Stored, &Container, nullptr, nullptr, PPF_None, nullptr);
			TestEqualSensitive(TEXT("container text survives"), RoundTrip(*FGameplayTagContainer::StaticStruct(), Stored, Form), Stored);
			TestTrue(FString::Printf(TEXT("container form %s names both tags"), *Form),
				Form.Contains(First.GetTagName().ToString()) && Form.Contains(Second.GetTagName().ToString()));
		});
	});
}

} // namespace BlueprintDslGameplayTagTestScope

#endif // WITH_DEV_AUTOMATION_TESTS
