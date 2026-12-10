// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Linq;
using EpicGames.Core;
using Microsoft.VisualStudio.TestTools.UnitTesting;

namespace UnrealBuildTool.Tests;

/// <summary>
/// How the installed Xcode version is mapped to the LLVM version its clang is based on, with the AppleVersionToLLVMVersions
/// table from Engine/Config/Apple/Apple_SDK.json
/// </summary>
[TestClass]
public class AppleToolChainTests
{
	/// <summary>
	/// Xcode reports x.y releases in two parts (CFBundleShortVersionString), the table keys have three: a two-part version that
	/// equals a key maps to that key's LLVM version, not the previous one's
	/// </summary>
	[TestMethod]
	[DataRow("16.3", "19.1.4")]
	[DataRow("16.3.0", "19.1.4")]
	[DataRow("26.3", "19.1.5")]
	[DataRow("26.4", "21.1.6")]
	[DataRow("26.4.1", "21.1.6")]
	public void TestXcodeVersionMapsToLLVMVersion(string xcodeVersion, string expectedLLVMVersion)
	{
		UEBuildPlatformSDK? sdk = UEBuildPlatformSDK.GetSDKForPlatformOrMakeTemp<ApplePlatformSDK>("Apple");
		Assert.IsNotNull(sdk);
		Tuple<Version, Version>[] mapping = [.. sdk.GetVersionNumberRangeArrayFromConfig("AppleVersionToLLVMVersions").
			Select(x => new Tuple<Version, Version>(new Version(x.Min.ToString()), new Version(x.Max.ToString())))];
		Assert.AreNotEqual(0, mapping.Length, "Apple_SDK.json has no AppleVersionToLLVMVersions");

		Version appleVersion = new(ApplePlatformSDK.NormalizeXcodeVersion(xcodeVersion)!);
		Assert.AreEqual(new Version(expectedLLVMVersion), AppleToolChain.MapAppleVersionToLLVMVersion(appleVersion, mapping), $"Xcode {xcodeVersion}");
	}

	/// <summary>
	/// Normalizing adds a missing build part and leaves anything else as it is
	/// </summary>
	[TestMethod]
	public void TestNormalizeXcodeVersion()
	{
		Assert.AreEqual("26.4.0", ApplePlatformSDK.NormalizeXcodeVersion("26.4"));
		Assert.AreEqual("26.4.1", ApplePlatformSDK.NormalizeXcodeVersion("26.4.1"));
		Assert.IsNull(ApplePlatformSDK.NormalizeXcodeVersion(null));
		Assert.AreEqual("unknown", ApplePlatformSDK.NormalizeXcodeVersion("unknown"));
	}
}
