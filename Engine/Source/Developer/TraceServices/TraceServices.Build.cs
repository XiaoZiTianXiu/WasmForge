// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;

public class TraceServices : ModuleRules
{
	public TraceServices(ReadOnlyTargetRules Target) : base(Target)
	{
		CppCompileWarningSettings.UnsafeTypeCastWarningLevel = WarningLevel.Error;

		// The ZenLog analyzer uses libfmt to render fmt-style log messages.
		// Use fmt in header-only mode rather than linking the prebuilt
		// ThirdParty/fmt library: that lib is built with static CRT
		// (bUseStaticCRT=true, see Programs/Unsync/Unsync.Target.cs), which
		// conflicts with the dynamic-CRT editor/Insights targets that link
		// TraceServices. Header-only also sidesteps fmt's prebuilt-lib
		// expectations about exceptions: TraceServices builds with the
		// target's default exception setting (off under UnrealInsights),
		// and fmt auto-detects that and routes format errors through
		// FMT_ASSERT. We rely on zen-emitted templates being well-formed.
		//
		// Public exposure: TraceServices itself is the only consumer today,
		// but the include path and FMT_HEADER_ONLY MUST be exposed together.
		// If a dependent module ever pulled fmt headers via TraceServices'
		// include path without also seeing FMT_HEADER_ONLY, fmt would emit
		// out-of-line references to the prebuilt static-CRT lib and the
		// link would fail. Public-system also gets us -isystem-style warning
		// suppression for fmt's C++20-deprecated whitespace UDL operators.
		PublicDefinitions.Add("FMT_HEADER_ONLY=1");
		PublicSystemIncludePaths.Add(Path.Combine(EngineDirectory, "Source", "ThirdParty", "fmt", "8.1.1", "include"));

		PublicDependencyModuleNames.AddRange(
			new string[] {
				"Cbor",
				"Core",
				"CoreUObject",
				"SymsLib",
				"TraceAnalysis",
			}
		);
	}
}
