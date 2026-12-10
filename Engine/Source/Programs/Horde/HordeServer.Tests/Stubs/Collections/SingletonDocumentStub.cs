// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Threading;
using System.Threading.Tasks;
using HordeServer.Utilities;

namespace HordeServer.Tests.Stubs.Collections
{
	class SingletonDocumentStub<T> : ISingletonDocument<T> where T : SingletonBase, new()
	{
		T _document = new T();

		public Task<T> GetAsync(CancellationToken cancellationToken)
		{
			return Task.FromResult(_document);
		}

		public Task<bool> TryUpdateAsync(T value, CancellationToken cancellationToken)
		{
			_document = value;
			return Task.FromResult(true);
		}
	}
}
