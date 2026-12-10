// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;

namespace Jupiter.Common
{
	public class RemoteServiceException : Exception
	{
		public RemoteServiceException(string message, Exception cause) : base(message, cause)
		{
		}
	}
}
