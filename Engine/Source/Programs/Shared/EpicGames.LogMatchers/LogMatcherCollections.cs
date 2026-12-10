// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Collections.Generic;
using EpicGames.Core;

namespace EpicGames.LogMatchers;

/// <summary>
/// Helper class that specifies collections of matchers to use for log parsing.
/// </summary>
public static class LogMatcherCollections
{
	/// <summary>
	/// All matchers originally from the AutomationUtils project, for legacy compatibility.
	/// Not recommended for new usage - choose what matchers you need instead.
	/// </summary>
	public static IEnumerable<ILogEventMatcher> AutomationUtilsMatchers => [
		new ContentEventMatcher(),
		new CrashEventMatcher(),
		new DockerEventMatcher(),
		new ExceptionEventMatcher(),
		new ExitCodeEventMatcher(),
		new GenericEventMatcher(),
		new GradleEventMatcher(),
		new LocalizationEventMatcher(),
		new LogChannelEventMatcher(),
		new MsTestEventMatcher(),
		new SanitizerEventMatcher(),
		new ShaderEventMatcher(),
		new SourceFileLineEventMatcher(),
		new SystemicEventMatcher(),
		new UnsecureHttpMatcher(),
		new VerseBuildEventMatcher(),
		new WorldLeakEventMatcher(),
		new WriteDummyPipeMatcher(),
		new ZenCliEventMatcher(),
	];

	/// <summary>
	/// All matchers originally from the UBT project, for legacy compatibility.
	/// Not recommended for new usage - choose what matchers you need instead.
	/// </summary>
	public static IEnumerable<ILogEventMatcher> UBTMatchers => [
		new CompileEventMatcher(),
		new LinkEventMatcher(),
		new MicrosoftEventMatcher(),
		new XoreaxEventMatcher(),
	];
}
