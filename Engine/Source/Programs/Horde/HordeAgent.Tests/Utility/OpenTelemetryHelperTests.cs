// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Collections.Generic;
using EpicGames.Horde.Utilities;
using HordeAgent.Utility;
using Microsoft.VisualStudio.TestTools.UnitTesting;
using OpenTelemetry.Resources;

namespace HordeAgent.Tests.Utility;

[TestClass]
public sealed class OpenTelemetryHelperTests
{
	[TestMethod]
	public void BuildResourceBuilder_NoOverride_UsesSettingsServiceName()
	{
		OpenTelemetrySettings settings = new()
		{
			ServiceName = "horde-agent",
			ServiceNamespace = "Horde",
			ServiceVersion = "1.0.0",
		};

		ResourceBuilder builder = OpenTelemetryHelper.BuildResourceBuilder(settings);
		Resource resource = builder.Build();
		IDictionary<string, object> attrs = new Dictionary<string, object>();
		foreach (KeyValuePair<string, object> attr in resource.Attributes)
		{
			attrs[attr.Key] = attr.Value;
		}

		Assert.AreEqual("horde-agent", attrs["service.name"]);
		Assert.AreEqual("Horde", attrs["service.namespace"]);
		Assert.AreEqual("1.0.0", attrs["service.version"]);
	}

	[TestMethod]
	public void BuildResourceBuilder_WithOverride_OverridesServiceName()
	{
		OpenTelemetrySettings settings = new()
		{
			ServiceName = "horde-agent",
			ServiceNamespace = "Horde",
			ServiceVersion = "1.0.0",
			Attributes = { ["custom.key"] = "custom.value" },
		};

		ResourceBuilder builder = OpenTelemetryHelper.BuildResourceBuilder(settings, serviceNameOverride: "horde-lease");
		Resource resource = builder.Build();
		IDictionary<string, object> attrs = new Dictionary<string, object>();
		foreach (KeyValuePair<string, object> attr in resource.Attributes)
		{
			attrs[attr.Key] = attr.Value;
		}

		Assert.AreEqual("horde-lease", attrs["service.name"]);
		Assert.AreEqual("Horde", attrs["service.namespace"]);
		Assert.AreEqual("custom.value", attrs["custom.key"]);
	}
}
