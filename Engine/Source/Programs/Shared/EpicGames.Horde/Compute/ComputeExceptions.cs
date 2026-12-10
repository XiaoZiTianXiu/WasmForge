// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;

namespace EpicGames.Horde.Compute
{
	/// <summary>
	/// Generic class for compute errors
	/// </summary>
	public class ComputeException : Exception
	{
		/// <inheritdoc/>
		public ComputeException(string message) : base(message)
		{
		}

		/// <inheritdoc/>
		public ComputeException(string? message, Exception? innerException) : base(message, innerException)
		{
		}
	}

	/// <summary>
	/// Exception thrown for internal reasons
	/// </summary>
	public sealed class ComputeInternalException : ComputeException
	{
		/// <summary>
		/// Constructor
		/// </summary>
		/// <param name="message"></param>
		public ComputeInternalException(string message)
			: base(message)
		{
		}
	}

	/// <summary>
	/// Exception thrown on a remote machine
	/// </summary>
	public sealed class ComputeRemoteException : ComputeException
	{
		readonly string _description;

		/// <summary>
		/// Constructor
		/// </summary>
		public ComputeRemoteException(ExceptionMessage message)
			: this("Remote exception: " + message.Message, message.Description)
		{
		}

		/// <summary>
		/// Constructor
		/// </summary>
		public ComputeRemoteException(string message, string description)
			: base(message)
		{
			_description = "From remote machine: " + description;
		}

		/// <inheritdoc/>
		public override string ToString() => _description;
	}
}
