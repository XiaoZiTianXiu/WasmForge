// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.Text;

namespace Gauntlet
{
	/// <summary>
	/// IAppConfig defines an interface that can express the configuration required to install
	/// and run an instance of a given app
	/// </summary>
	public interface IAppConfig
	{
		/// <summary>
		/// Name of the app
		/// </summary>
		string Name { get; }

		/// <summary>
		/// Arguments to execute the app with
		/// </summary>
		string CommandLine { get; }

		/// <summary>
		/// Sandbox that we'd like to install this instance in
		/// </summary>
		string Sandbox { get; }

		/// <summary>
		/// Build that the application uses
		/// </summary>
		IBuild Build { get; }
	}
}
