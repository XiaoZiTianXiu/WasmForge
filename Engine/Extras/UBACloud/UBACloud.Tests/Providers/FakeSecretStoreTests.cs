// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using Microsoft.Extensions.Configuration;
using Microsoft.VisualStudio.TestTools.UnitTesting;
using UBACloud.Providers;
using UBACloud.Providers.Fake;

namespace UBACloud.Tests.Providers
{
	[TestClass]
	public class FakeSecretStoreTests
	{
		static FakeSecretStore Create(params (string Key, string Value)[] settings)
		{
			IConfiguration configuration = new ConfigurationBuilder()
				.AddInMemoryCollection(settings.Select(s => new KeyValuePair<string, string?>(s.Key, s.Value)))
				.Build();
			return new FakeSecretStore(configuration);
		}

		[TestMethod]
		public async Task Seeded_with_defaults_for_install()
		{
			FakeSecretStore store = Create(("UBACloud:Install", "dev"));

			Assert.AreEqual("dev-admin", await store.GetAsync("ubacloud-dev-admin", CancellationToken.None));
			Assert.AreEqual("{}", await store.GetAsync("ubacloud-dev-users", CancellationToken.None));
			// Like a fresh cloud install, the broker creates the signing key on start.
			Assert.IsNull(await store.GetAsync("ubacloud-dev-signing", CancellationToken.None));
			Assert.IsNull(await store.GetAsync("ubacloud-dev-sweep", CancellationToken.None));
		}

		[TestMethod]
		public async Task Get_or_create_writes_once_then_returns_stored()
		{
			ISecretStore store = Create(("UBACloud:Install", "dev"));

			string created = await store.GetOrCreateAsync("ubacloud-dev-signing", () => "first", CancellationToken.None);
			string kept = await store.GetOrCreateAsync("ubacloud-dev-signing", () => "second", CancellationToken.None);
			string seeded = await store.GetOrCreateAsync("ubacloud-dev-admin", () => "other", CancellationToken.None);

			Assert.AreEqual("first", created);
			Assert.AreEqual("first", kept);
			Assert.AreEqual("dev-admin", seeded);
		}

		[TestMethod]
		public async Task Admin_secret_comes_from_configuration()
		{
			FakeSecretStore store = Create(("UBACloud:Install", "dev"), ("UBACloud:Fake:AdminSecret", "s3cret"));

			Assert.AreEqual("s3cret", await store.GetAsync("ubacloud-dev-admin", CancellationToken.None));
		}

		[TestMethod]
		public async Task Put_then_get_returns_value_and_unknown_is_null()
		{
			FakeSecretStore store = Create(("UBACloud:Install", "dev"));

			await store.PutAsync("ubacloud-dev-users", "{\"alice\":{\"version\":2}}", CancellationToken.None);

			Assert.AreEqual("{\"alice\":{\"version\":2}}", await store.GetAsync("ubacloud-dev-users", CancellationToken.None));
			Assert.IsNull(await store.GetAsync("ubacloud-other-admin", CancellationToken.None));
		}
	}
}
