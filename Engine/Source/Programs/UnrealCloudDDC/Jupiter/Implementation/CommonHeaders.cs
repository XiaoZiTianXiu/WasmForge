// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace Jupiter.Implementation
{
	public static class CommonHeaders
	{
		public const string HashHeaderSHA1Name = "X-Jupiter-Sha1";
		public const string HashHeaderName = "X-Jupiter-IoHash";

		public const string LastAccessHeaderName = "X-Jupiter-LastAccess";

		public const string InlinePayloadHash = "X-Jupiter-InlinePayloadHash";

		public const string AllowOverwrite = "X-Jupiter-Allow-Overwrite";
		public const string ForceConsistentRead = "X-Jupiter-Force-Consistent-Read";
	}
}
