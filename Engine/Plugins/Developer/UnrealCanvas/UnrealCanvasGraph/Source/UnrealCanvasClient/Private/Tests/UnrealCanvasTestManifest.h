// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "UnrealCanvasNodeKindManifest.h"

namespace UnrealCanvasTest
{
	/**
	 * Stamp a fixture manifest with the schema version this build accepts.
	 *
	 * Fixture manifests exist to exercise something OTHER than the version gate -- container traits,
	 * run planning, request building -- but the parser rejects a version it does not know, so every
	 * one of them carries a version number as a formality. Written as a literal, that formality is a
	 * landmine: bumping NODE_KIND_MANIFEST_SCHEMA_VERSION on the web side and mirroring it in
	 * SupportedSchemaVersion turns every unrelated fixture into an unparseable document at once, and
	 * the failures land far from the cause (a container-display test reporting that a port is a grid
	 * cell). That is not hypothetical -- the 1 -> 2 bump did exactly this to two test files.
	 *
	 * So the version travels from the constant instead of being typed. The literal in each fixture
	 * stays for readability and is simply overwritten; a fixture that declares none is returned
	 * untouched, since the parser's own rejection is then the correct outcome.
	 *
	 * The version GATE is tested in exactly one place, UnrealCanvasNodeKindManifestTests, which builds its
	 * rejection case by moving away from this same constant.
	 */
	inline FString AtCurrentSchemaVersion(FString Fixture)
	{
		const int32 Key = Fixture.Find(TEXT("\"schemaVersion\""));
		if (Key == INDEX_NONE)
		{
			return Fixture;
		}
		int32 Start = Fixture.Find(TEXT(":"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Key);
		if (Start == INDEX_NONE)
		{
			return Fixture;
		}
		for (++Start; Start < Fixture.Len() && FChar::IsWhitespace(Fixture[Start]); ++Start)
		{
		}
		int32 End = Start;
		while (End < Fixture.Len() && FChar::IsDigit(Fixture[End]))
		{
			++End;
		}
		if (End == Start)
		{
			return Fixture;
		}
		return Fixture.Left(Start)
			+ FString::FromInt(FUnrealCanvasNodeKindManifest::SupportedSchemaVersion)
			+ Fixture.RightChop(End);
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS
