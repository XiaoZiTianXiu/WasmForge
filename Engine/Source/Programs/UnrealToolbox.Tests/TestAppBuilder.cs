// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using Avalonia;
using Avalonia.Headless;

[assembly: AvaloniaTestApplication(typeof(UnrealToolbox.Tests.TestAppBuilder))]

namespace UnrealToolbox.Tests
{
	/// <summary>
	/// Headless Avalonia application bootstrap for xUnit tests.
	/// <para>
	/// Production <see cref="UnrealToolbox.App"/> builds a full DI container in its constructor
	/// (Horde client, marketplaces, plugins, file watchers). That cost is unwanted per fixture, so
	/// the Headless test platform spins up a minimal <see cref="HeadlessTestApp"/> instead.
	/// Tests that need to render a specific Toolbox <c>Window</c> can instantiate it directly with
	/// any required dependencies hand-injected.
	/// </para>
	/// </summary>
	public static class TestAppBuilder
	{
		public static AppBuilder BuildAvaloniaApp() =>
			AppBuilder.Configure<HeadlessTestApp>()
				.UseHeadless(new AvaloniaHeadlessPlatformOptions
				{
					UseHeadlessDrawing = true,
				});
	}

	public sealed class HeadlessTestApp : Application
	{
	}
}
