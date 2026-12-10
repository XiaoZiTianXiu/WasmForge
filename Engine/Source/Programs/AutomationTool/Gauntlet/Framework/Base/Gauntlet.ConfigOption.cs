// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.Text;

namespace Gauntlet
{
	/// <summary>
	/// An interface to a set of options that implement the IAppConfig interface
	/// </summary>
	/// <typeparam name="ConfigType"></typeparam>
	public interface IConfigOption<ConfigType>
		where ConfigType : IAppConfig
	{
		void ApplyToConfig(ConfigType AppConfig);
	}
}
