// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;
using Microsoft.AspNetCore.ResponseCompression;

namespace HordeServer.Utilities
{
	/// <summary>
	/// Compression provider for zstd responses
	/// </summary>
	class ZstdCompressionProvider : ICompressionProvider
	{
		/// <inheritdoc/>
		public string EncodingName => "zstd";

		/// <inheritdoc/>
		public bool SupportsFlush => true;

		/// <inheritdoc/>
		public Stream CreateStream(Stream outputStream)
		{
			return new ZstdSharp.CompressionStream(outputStream, leaveOpen: false);
		}
	}
}
