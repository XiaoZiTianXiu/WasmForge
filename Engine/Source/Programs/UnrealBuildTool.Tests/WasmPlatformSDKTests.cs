// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Reflection;
using EpicGames.Core;
using Microsoft.Extensions.Logging.Abstractions;
using Microsoft.VisualStudio.TestTools.UnitTesting;

namespace UnrealBuildTool.Tests;

/// <summary>
/// The web platform's device software rules (WasmPlatformSDK). Its devices are browsers, which have nothing for Turnkey to
/// update: every version a browser reports, and none, must pass the checks Turnkey's VerifySdk and ListPlatforms make, while
/// the emsdk's own version format stays three-part.
/// </summary>
[TestClass]
public class WasmPlatformSDKTests
{
	/// <summary>
	/// Versions a browser device can report: none (a default browser that cannot be identified), two parts (an x.0 release, such
	/// as "160.0"), three and four parts, and a value that is not a number
	/// </summary>
	static readonly string?[] s_browserVersions = [null, "160.0", "26.1", "159.0.1", "156.0.8078.80", "unknown"];

	/// <summary>
	/// What VerifySdk asks for a device (the software range for its type, then for any type when that gives none) is valid for
	/// every browser version, and converting none of them throws
	/// </summary>
	[TestMethod]
	public void TestBrowserDeviceVersionsAreValidForVerifySdk()
	{
		UEBuildPlatformSDK? sdk = CreateWasmPlatformSDK();
		if (sdk == null)
		{
			Assert.Inconclusive("This UnrealBuildTool has no Wasm platform extension");
			return;
		}

		foreach (string? version in s_browserVersions)
		{
			SDKCollection info = sdk.GetAllSoftwareInfo("Browser", version);
			if (info.Sdks.Count == 0)
			{
				info = sdk.GetAllSoftwareInfo(null, version);
			}
			Assert.IsTrue(info.AreAllManualSDKsValid(), $"VerifySdk would report a browser with version '{version ?? "(none)"}' Invalid");
		}
	}

	/// <summary>
	/// What ListPlatforms and Turnkey's flash matching ask for a reported version is valid for every browser version, none
	/// included: ListPlatforms passes a device's version as it is, null when the device has none, with the device's type or none
	/// </summary>
	[TestMethod]
	public void TestBrowserDeviceVersionsAreValidForListPlatforms()
	{
		UEBuildPlatformSDK? sdk = CreateWasmPlatformSDK();
		if (sdk == null)
		{
			Assert.Inconclusive("This UnrealBuildTool has no Wasm platform extension");
			return;
		}

		// the public IsSoftwareVersionValid(string version, string deviceType) that ListPlatforms calls, invoked as it is called
		// from AutomationTool, whose arguments can be null although the parameters are not annotated nullable
		MethodInfo? isValid = typeof(UEBuildPlatformSDK).GetMethod(nameof(UEBuildPlatformSDK.IsSoftwareVersionValid), [typeof(string), typeof(string)]);
		Assert.IsNotNull(isValid);
		foreach (string? version in s_browserVersions)
		{
			foreach (string? deviceType in (string?[])["Browser", null])
			{
				Assert.AreEqual(true, isValid.Invoke(sdk, [version, deviceType]), $"ListPlatforms would report a browser with version '{version ?? "(none)"}' and type '{deviceType ?? "(none)"}' invalid");
			}
		}
	}

	/// <summary>
	/// The emsdk's version format stays three-part: the device rules do not change how the SDK version is read
	/// </summary>
	[TestMethod]
	public void TestEmsdkVersionFormatIsUnchanged()
	{
		UEBuildPlatformSDK? sdk = CreateWasmPlatformSDK();
		if (sdk == null)
		{
			Assert.Inconclusive("This UnrealBuildTool has no Wasm platform extension");
			return;
		}

		Assert.IsTrue(sdk.TryConvertVersionToInt("6.0.10", out ulong value, null));
		Assert.AreEqual(60010UL, value);
		Assert.IsFalse(sdk.TryConvertVersionToInt("6.0", out _, null));
		Assert.IsFalse(sdk.TryConvertVersionToInt("x", out _, null));
	}

	/// <summary>
	/// Creates the web platform's SDK class, which is internal to UnrealBuildTool
	/// </summary>
	/// <returns>The SDK, or null when this UnrealBuildTool has no Wasm platform extension</returns>
	static UEBuildPlatformSDK? CreateWasmPlatformSDK()
	{
		Type? sdkType = typeof(TargetRules).Assembly.GetType("UnrealBuildTool.WasmPlatformSDK");
		return sdkType == null ? null : Activator.CreateInstance(sdkType, NullLogger.Instance) as UEBuildPlatformSDK;
	}
}
