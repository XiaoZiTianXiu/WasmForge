// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Net.Http;
using System.Net.Http.Headers;
using System.Net.Mime;
using System.Text;
using System.Text.Json.Nodes;
using System.Threading.Tasks;
using EpicGames.AspNet;
using EpicGames.Serialization;
using Jupiter.Implementation;
using Jupiter.Tests.Functional;
using Microsoft.AspNetCore.Hosting;
using Microsoft.AspNetCore.TestHost;
using Microsoft.Extensions.Configuration;
using Microsoft.Extensions.Hosting;
using Microsoft.VisualStudio.TestTools.UnitTesting;
using Serilog;
using StackExchange.Redis;
using Logger = Serilog.Core.Logger;

namespace Jupiter.FunctionalTests.References
{
	[TestClass]
	[DoNotParallelize]
	public class DataStoreReferenceLifetimeTests
	{
		[TestMethod]
		public async Task PutGetReferenceAsync()
		{
			const string ObjectContents = $"This is treated as a opaque blob in {nameof(PutGetReferenceAsync)}";
			RefId key = RefId.FromName("newBlobLifetimeObject");

			string? redisConnectionString;
			// run a submission of references
			{
				IConfigurationRoot configuration = new ConfigurationBuilder()
					// we are not reading the base appSettings here as we want exact control over what runs in the tests
					.AddJsonFile("appsettings.Testing.json", true)
					.AddInMemoryCollection(GetSettings(CbObjectId.NewObjectId()))
					.AddEnvironmentVariables()
					.Build();

				redisConnectionString = configuration["Redis:ConnectionString"];
				Logger logger = new LoggerConfiguration()
					.ReadFrom.Configuration(configuration)
					.CreateLogger();
				using IHost host = new HostBuilder()
					.ConfigureWebHost(webHostBuilder =>
					{
						webHostBuilder.UseTestServer()
							.UseConfiguration(configuration)
							.UseEnvironment("Testing")
							.ConfigureServices(collection => collection.AddSerilog(logger))
							.UseStartup<JupiterStartup>();
					}).Build();

				await host.StartAsync();
				using TestServer server = host.GetTestServer();
				using HttpClient httpClient = server.CreateClient();

				await SubmitReferencesAsync(httpClient, key, ObjectContents);
			}

			{
				Assert.IsNotNull(redisConnectionString);
				IConnectionMultiplexer? redisConnection = await ConnectionMultiplexer.ConnectAsync(redisConnectionString!);
				Assert.IsNotNull(redisConnection);

				// drop all data in the redis db
				await redisConnection.GetServers().First().FlushDatabaseAsync();
			}

			// start a new server, the old is expected to have flushed all state so just verify the same keys can be found
			{
				IConfigurationRoot configuration = new ConfigurationBuilder()
					// we are not reading the base appSettings here as we want exact control over what runs in the tests
					.AddJsonFile("appsettings.Testing.json", true)
					.AddInMemoryCollection(GetSettings(CbObjectId.NewObjectId()))
						.AddEnvironmentVariables()
						.Build();

				Logger logger = new LoggerConfiguration()
					.ReadFrom.Configuration(configuration)
					.CreateLogger();

				using IHost host = new HostBuilder()
					.ConfigureWebHost(webHostBuilder =>
					{
						webHostBuilder.UseTestServer()
							.UseConfiguration(configuration)
							.UseEnvironment("Testing")
							.ConfigureServices(collection => collection.AddSerilog(logger))
							.UseStartup<JupiterStartup>();
					}).Build();

				await host.StartAsync();
				using TestServer server = host.GetTestServer();
				using HttpClient httpClient = server.CreateClient();

				await VerifyReferencesAsync(httpClient, key, ObjectContents);
			}
		}

		private static async Task SubmitReferencesAsync(HttpClient httpClient, RefId key, string objectContents)
		{
			byte[] data = Encoding.ASCII.GetBytes(objectContents);
			BlobId objectHash = BlobId.FromBlob(data);

			using HttpContent requestContent = new ByteArrayContent(data);
			requestContent.Headers.ContentType = new MediaTypeHeaderValue(MediaTypeNames.Application.Octet);
			requestContent.Headers.Add(CommonHeaders.HashHeaderName, objectHash.ToString());

			HttpResponseMessage result = await httpClient!.PutAsync(new Uri($"api/v1/refs/{TestNamespace}/bucket/{key}", UriKind.Relative), requestContent);
			await result.EnsureSuccessStatusCodeWithMessageAsync();

			{
				HttpResponseMessage getResponse = await httpClient.GetAsync(new Uri($"api/v1/refs/{TestNamespace}/bucket/{key}.raw", UriKind.Relative));
				await getResponse.EnsureSuccessStatusCodeWithMessageAsync();
				await using MemoryStream ms = new MemoryStream();
				await getResponse.Content.CopyToAsync(ms);

				byte[] roundTrippedBuffer = ms.ToArray();
				string roundTrippedPayload = Encoding.ASCII.GetString(roundTrippedBuffer);

				Assert.AreEqual(objectContents, roundTrippedPayload);
				CollectionAssert.AreEqual(data, roundTrippedBuffer);
				Assert.AreEqual(objectHash, BlobId.FromBlob(roundTrippedBuffer));
			}

			{
				BlobId attachment;
				{
					HttpResponseMessage getResponse = await httpClient.GetAsync(new Uri($"api/v1/refs/{TestNamespace}/bucket/{key}.uecb", UriKind.Relative));
					await getResponse.EnsureSuccessStatusCodeWithMessageAsync();
					await using MemoryStream ms = new MemoryStream();
					await getResponse.Content.CopyToAsync(ms);

					byte[] roundTrippedBuffer = ms.ToArray();
					CbObject cb = new CbObject(roundTrippedBuffer);
					List<CbField> fields = cb.ToList();

					Assert.AreEqual(2, fields.Count);
					CbField payloadField = fields[0];
					Assert.IsNotNull(payloadField);
					Assert.IsTrue(payloadField.IsBinaryAttachment());
					attachment = BlobId.FromIoHash(payloadField.AsBinaryAttachment());
				}

				{
					HttpResponseMessage getAttachment = await httpClient.GetAsync(new Uri($"api/v1/blobs/{TestNamespace}/{attachment}", UriKind.Relative));
					await getAttachment.EnsureSuccessStatusCodeWithMessageAsync();
					await using MemoryStream ms = new MemoryStream();
					await getAttachment.Content.CopyToAsync(ms);
					byte[] roundTrippedBuffer = ms.ToArray();
					string roundTrippedString = Encoding.ASCII.GetString(roundTrippedBuffer);

					Assert.AreEqual(objectContents, roundTrippedString);
					Assert.AreEqual(objectHash, BlobId.FromBlob(roundTrippedBuffer));
				}
			}

			{
				HttpResponseMessage getResponse = await httpClient.GetAsync(new Uri($"api/v1/refs/{TestNamespace}/bucket/{key}.json", UriKind.Relative));
				await getResponse.EnsureSuccessStatusCodeWithMessageAsync();
				await using MemoryStream ms = new MemoryStream();
				await getResponse.Content.CopyToAsync(ms);

				byte[] roundTrippedBuffer = ms.ToArray();
				string s = Encoding.ASCII.GetString(roundTrippedBuffer);
				JsonNode? jsonNode = JsonNode.Parse(s);
				Assert.IsNotNull(jsonNode);
				Assert.AreEqual(objectHash, new BlobId(jsonNode["RawHash"]!.GetValue<string>()));
			}

			{
				// request the object as a json response using accept instead of the format filter
				using HttpRequestMessage request = new(HttpMethod.Get, new Uri($"api/v1/refs/{TestNamespace}/bucket/{key}", UriKind.Relative));
				request.Headers.Accept.Add(new MediaTypeWithQualityHeaderValue(MediaTypeNames.Application.Json));
				HttpResponseMessage getResponse = await httpClient.SendAsync(request);
				await getResponse.EnsureSuccessStatusCodeWithMessageAsync();
				Assert.AreEqual(MediaTypeNames.Application.Json, getResponse.Content.Headers.ContentType?.MediaType);

				await using MemoryStream ms = new MemoryStream();
				await getResponse.Content.CopyToAsync(ms);

				byte[] roundTrippedBuffer = ms.ToArray();
				string s = Encoding.ASCII.GetString(roundTrippedBuffer);
				JsonNode? node = JsonNode.Parse(s);
				Assert.IsNotNull(node);
				Assert.AreEqual(objectHash, new BlobId(node["RawHash"]!.ToString()));
			}

			{
				// request the object as a jupiter inlined payload
				using HttpRequestMessage request = new(HttpMethod.Get, new Uri($"api/v1/refs/{TestNamespace}/bucket/{key}", UriKind.Relative));
				request.Headers.Accept.Add(new MediaTypeWithQualityHeaderValue(CustomMediaTypeNames.JupiterInlinedPayload));
				HttpResponseMessage getResponse = await httpClient.SendAsync(request);
				await getResponse.EnsureSuccessStatusCodeWithMessageAsync();
				Assert.AreEqual(CustomMediaTypeNames.JupiterInlinedPayload, getResponse.Content.Headers.ContentType?.MediaType);

				await using MemoryStream ms = new MemoryStream();
				await getResponse.Content.CopyToAsync(ms);
				byte[] roundTrippedBuffer = ms.ToArray();

				string roundTrippedString = Encoding.ASCII.GetString(roundTrippedBuffer);

				Assert.AreEqual(objectContents, roundTrippedString);
				Assert.AreEqual(objectHash, BlobId.FromBlob(roundTrippedBuffer));
			}
		}

		private static async Task VerifyReferencesAsync(HttpClient httpClient, RefId key, string objectContents)
		{
			byte[] data = Encoding.ASCII.GetBytes(objectContents);
			BlobId objectHash = BlobId.FromBlob(data);

			{
				HttpResponseMessage getResponse = await httpClient.GetAsync(new Uri($"api/v1/refs/{TestNamespace}/bucket/{key}.json", UriKind.Relative));
				await getResponse.EnsureSuccessStatusCodeWithMessageAsync();
				await using MemoryStream ms = new MemoryStream();
				await getResponse.Content.CopyToAsync(ms);

				byte[] roundTrippedBuffer = ms.ToArray();
				string s = Encoding.ASCII.GetString(roundTrippedBuffer);
				JsonNode? jsonNode = JsonNode.Parse(s);
				Assert.IsNotNull(jsonNode);
				Assert.AreEqual(objectHash, new BlobId(jsonNode["RawHash"]!.GetValue<string>()));
			}

			{
				// request the object as a json response using accept instead of the format filter
				using HttpRequestMessage request = new(HttpMethod.Get, new Uri($"api/v1/refs/{TestNamespace}/bucket/{key}", UriKind.Relative));
				request.Headers.Accept.Add(new MediaTypeWithQualityHeaderValue(MediaTypeNames.Application.Json));
				HttpResponseMessage getResponse = await httpClient.SendAsync(request);
				await getResponse.EnsureSuccessStatusCodeWithMessageAsync();
				Assert.AreEqual(MediaTypeNames.Application.Json, getResponse.Content.Headers.ContentType?.MediaType);

				await using MemoryStream ms = new MemoryStream();
				await getResponse.Content.CopyToAsync(ms);

				byte[] roundTrippedBuffer = ms.ToArray();
				string s = Encoding.ASCII.GetString(roundTrippedBuffer);
				JsonNode? node = JsonNode.Parse(s);
				Assert.IsNotNull(node);
				Assert.AreEqual(objectHash, new BlobId(node["RawHash"]!.ToString()));
			}

			{
				// request the object as a jupiter inlined payload
				using HttpRequestMessage request = new(HttpMethod.Get, new Uri($"api/v1/refs/{TestNamespace}/bucket/{key}", UriKind.Relative));
				request.Headers.Accept.Add(new MediaTypeWithQualityHeaderValue(CustomMediaTypeNames.JupiterInlinedPayload));
				HttpResponseMessage getResponse = await httpClient.SendAsync(request);
				await getResponse.EnsureSuccessStatusCodeWithMessageAsync();
				Assert.AreEqual(CustomMediaTypeNames.JupiterInlinedPayload, getResponse.Content.Headers.ContentType?.MediaType);

				await using MemoryStream ms = new MemoryStream();
				await getResponse.Content.CopyToAsync(ms);
				byte[] roundTrippedBuffer = ms.ToArray();

				string roundTrippedString = Encoding.ASCII.GetString(roundTrippedBuffer);

				Assert.AreEqual(objectContents, roundTrippedString);
				Assert.AreEqual(objectHash, BlobId.FromBlob(roundTrippedBuffer));
			}
		}

		private const string TestNamespace = "test-datastore-redis-lifetime";

		private static IEnumerable<KeyValuePair<string, string?>> GetSettings(CbObjectId storeStateFolderId)
		{
			return new[]
			{
				new KeyValuePair<string, string?>("UnrealCloudDDC:ReferencesDbImplementation", UnrealCloudDDCSettings.ReferencesDbImplementations.DataStore.ToString()),
				new KeyValuePair<string, string?>("UnrealCloudDDC:ContentIdStoreImplementation", UnrealCloudDDCSettings.ContentIdStoreImplementations.DataStore.ToString()),
				new KeyValuePair<string, string?>("UnrealCloudDDC:BlobIndexImplementation", UnrealCloudDDCSettings.BlobIndexImplementations.DataStore.ToString()),
				new KeyValuePair<string, string?>("UnrealCloudDDC:ReplicationLogWriterImplementation", UnrealCloudDDCSettings.ReplicationLogWriterImplementations.Memory.ToString()),
				new KeyValuePair<string, string?>("UnrealCloudDDC:StorageImplementations:0", UnrealCloudDDCSettings.StorageBackendImplementations.S3.ToString()),
				new KeyValuePair<string, string?>("DataStore:RootDir", $"$(ExecutableLocation)/DataStore/{storeStateFolderId}"),
				new KeyValuePair<string, string?>("DataStore:Enabled", bool.TrueString),
				new KeyValuePair<string, string?>("S3:BucketName", $"tests-{TestNamespace}"),
				new KeyValuePair<string, string?>("S3:SiteBucketsPerStoragePool:default:test", $"tests-{TestNamespace}"),
				new KeyValuePair<string, string?>("CacheRef:Enabled", bool.FalseString), // we do not want memory caching with datastore backends
				new KeyValuePair<string, string?>("UnrealCloudDDC:DataStoreImplementation", UnrealCloudDDCSettings.DataStoreImplementations.Redis.ToString()),
				new KeyValuePair<string, string?>("UnrealCloudDDC:EventImplementation", UnrealCloudDDCSettings.EventImplementations.Redis.ToString()),
				new KeyValuePair<string, string?>("Redis:Enabled", bool.TrueString),
			};
		}
	}
}
