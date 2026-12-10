// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.Net;
using System.Net.Http;
using System.Net.Http.Headers;
using System.Net.Http.Json;
using System.Text;
using System.Threading.Tasks;
using Jupiter.Common;
using Jupiter.Controllers;
using Jupiter.Implementation;
using Jupiter.Tests.Functional;
using Microsoft.AspNetCore.Hosting;
using Microsoft.AspNetCore.TestHost;
using Microsoft.Extensions.Configuration;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.Extensions.Hosting;
using Microsoft.VisualStudio.TestTools.UnitTesting;
using Moq;
using Moq.Contrib.HttpClient;
using Serilog;
using Serilog.Core;

namespace Jupiter.FunctionalTests.Storage
{
	[TestClass]
	public class PeerBlobTest
	{
		protected const string S3FileContent = "Foo bar content that goes into s3";
		protected const string OtherPeerContent = "This content will be faked from another instance";

		protected BlobId S3FileContentHash { get; } = BlobId.FromBlob(Encoding.ASCII.GetBytes(S3FileContent));
		protected BlobId OtherPeerContentHash { get; } = BlobId.FromBlob(Encoding.ASCII.GetBytes(OtherPeerContent));

		protected NamespaceId TestNamespaceName { get; } = new NamespaceId("testbucket");
		protected TestServer? Server { get; set; }

		private HttpClient? _httpClient;
		private Mock<HttpMessageHandler>? _otherPeerMock;

		[TestInitialize]
		public async Task SetupAsync()
		{
			IConfigurationRoot configuration = new ConfigurationBuilder()
				// we are not reading the base appSettings here as we want exact control over what runs in the tests
				.AddJsonFile("appsettings.Testing.json", true)
				.AddInMemoryCollection(GetSettings())
				.AddEnvironmentVariables()
				.Build();

			Logger logger = new LoggerConfiguration()
				.ReadFrom.Configuration(configuration)
				.CreateLogger();

			_otherPeerMock = new Mock<HttpMessageHandler>();

			IHost host = new HostBuilder()
				.ConfigureWebHost(webHostBuilder =>
				{
					webHostBuilder.UseTestServer()
						.UseConfiguration(configuration)
						.UseEnvironment("Testing")
						.ConfigureServices(collection => collection.AddSerilog(logger))
						.UseStartup<JupiterStartup>()
						.ConfigureTestServices(collection =>
						{
							string storageLayerName = nameof(FileSystemStore);
							// configure a faked remote peer instance that can serve this blob
							_otherPeerMock
								.SetupRequest(
									$"http://other-peer-instance.com/api/v1/blobs/{TestNamespaceName}/{S3FileContentHash}?storageLayers={storageLayerName}")
								.ReturnsResponse(HttpStatusCode.OK, S3FileContent).Verifiable();
							_otherPeerMock
								.SetupRequest(
									$"http://other-peer-instance.com/api/v1/blobs/{TestNamespaceName}/{OtherPeerContentHash}?storageLayers={storageLayerName}")
								.ReturnsResponse(HttpStatusCode.OK, OtherPeerContent).Verifiable();

							IHttpClientFactory mockFactory = _otherPeerMock.CreateClientFactory();

							Mock.Get(mockFactory).Setup(x => x.CreateClient("other-peer-instance.com"))
								.Returns(() =>
								{
									HttpClient? client = _otherPeerMock.CreateClient();
									client.BaseAddress = new Uri("http://other-peer-instance.com");
									return client;
								});

							collection.AddSingleton<IHttpClientFactory>(mockFactory);
						});
				}).Build();
			
			await host.StartAsync();
			Server = host.GetTestServer();
			_httpClient = Server.CreateClient();

			await Task.CompletedTask;
		}

		protected IEnumerable<KeyValuePair<string, string?>> GetSettings()
		{
			return new[]
			{
				new KeyValuePair<string, string?>("UnrealCloudDDC:StorageImplementations:0", UnrealCloudDDCSettings.StorageBackendImplementations.Peer.ToString()),
				new KeyValuePair<string, string?>("UnrealCloudDDC:StorageImplementations:1", UnrealCloudDDCSettings.StorageBackendImplementations.S3.ToString()),
				new KeyValuePair<string, string?>("ServiceDiscovery:Peers:0", "other-peer-instance.com"),
				new KeyValuePair<string, string?>("S3:BucketName", $"tests-{TestNamespaceName}")
			};
		}

		[TestMethod]
		public async Task ForceFetchBlobFromS3Async()
		{
			byte[] s3ContentBytes = Encoding.ASCII.GetBytes(S3FileContent);
			using ByteArrayContent requestContent = new ByteArrayContent(s3ContentBytes);
			requestContent.Headers.ContentType = new MediaTypeHeaderValue("application/octet-stream");
			requestContent.Headers.ContentLength = S3FileContent.Length;
			HttpResponseMessage putResponse = await _httpClient!.PutAsync(new Uri($"api/v1/s/{TestNamespaceName}/{S3FileContentHash}", UriKind.Relative), requestContent);
			if (!putResponse.IsSuccessStatusCode)
			{
				Assert.Fail($"Non-success status code ({putResponse.StatusCode}) with body: {await putResponse.Content.ReadAsStringAsync()}");
			}
			await putResponse.EnsureSuccessStatusCodeWithMessageAsync();
			BlobUploadResponse? response = await putResponse.Content.ReadFromJsonAsync<BlobUploadResponse>();
			Assert.IsNotNull(response);
			Assert.AreEqual(S3FileContentHash, response.Identifier);

			HttpResponseMessage getResponse = await _httpClient.GetAsync(new Uri($"api/v1/s/{TestNamespaceName}/{S3FileContentHash}?storageLayers=AmazonS3Store", UriKind.Relative));
			await getResponse.EnsureSuccessStatusCodeWithMessageAsync();
			CollectionAssert.AreEqual(s3ContentBytes, actual: await getResponse.Content.ReadAsByteArrayAsync());

			_otherPeerMock!.VerifyNoOtherCalls();

		}

		[TestMethod]
		public async Task ForceFetchBlobFromNoneExistentLayerAsync()
		{
			byte[] s3ContentBytes = Encoding.ASCII.GetBytes(S3FileContent);
			using ByteArrayContent requestContent = new ByteArrayContent(s3ContentBytes);
			requestContent.Headers.ContentType = new MediaTypeHeaderValue("application/octet-stream");
			requestContent.Headers.ContentLength = S3FileContent.Length;
			HttpResponseMessage putResponse = await _httpClient!.PutAsync(new Uri($"api/v1/s/{TestNamespaceName}/{S3FileContentHash}", UriKind.Relative), requestContent);
			await putResponse.EnsureSuccessStatusCodeWithMessageAsync();
			BlobUploadResponse? response = await putResponse.Content.ReadFromJsonAsync<BlobUploadResponse>();
			Assert.IsNotNull(response);
			Assert.AreEqual(S3FileContentHash, response.Identifier);

			HttpResponseMessage getResponse = await _httpClient.GetAsync(new Uri($"api/v1/s/{TestNamespaceName}/{S3FileContentHash}?storageLayers=ThisImplemenationDoesNotExist", UriKind.Relative));
			Assert.AreEqual(HttpStatusCode.NotFound, getResponse.StatusCode);
		}

		[TestMethod]
		public async Task FetchBlobFromOtherInstanceAsync()
		{
			byte[] payload = Encoding.ASCII.GetBytes(OtherPeerContent);
			using ByteArrayContent requestContent = new ByteArrayContent(payload);
			requestContent.Headers.ContentType = new MediaTypeHeaderValue("application/octet-stream");
			requestContent.Headers.ContentLength = payload.Length;
			HttpResponseMessage putResponse = await _httpClient!.PutAsync(new Uri($"api/v1/s/{TestNamespaceName}/{OtherPeerContentHash}", UriKind.Relative), requestContent);
			await putResponse.EnsureSuccessStatusCodeWithMessageAsync();
			BlobUploadResponse? response = await putResponse.Content.ReadFromJsonAsync<BlobUploadResponse>();
			Assert.IsNotNull(response);
			Assert.AreEqual(OtherPeerContentHash, response.Identifier);

			HttpResponseMessage getResponse = await _httpClient.GetAsync(new Uri($"api/v1/s/{TestNamespaceName}/{OtherPeerContentHash}", UriKind.Relative));
			await getResponse.EnsureSuccessStatusCodeWithMessageAsync();
			CollectionAssert.AreEqual(payload, actual: await getResponse.Content.ReadAsByteArrayAsync());

			string storageLayerName = nameof(FileSystemStore);
			_otherPeerMock!.VerifyRequest(HttpMethod.Get, new Uri($"http://other-peer-instance.com/api/v1/blobs/{TestNamespaceName}/{OtherPeerContentHash}?storageLayers={storageLayerName}"));
			_otherPeerMock!.VerifyNoOtherCalls();
		}
	}
}
