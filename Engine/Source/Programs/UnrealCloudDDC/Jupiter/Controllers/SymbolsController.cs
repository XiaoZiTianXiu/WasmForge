// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.ComponentModel.DataAnnotations;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Net;
using System.Net.Http;
using System.Net.Mime;
using System.Text;
using System.Threading.Tasks;
using EpicGames.AspNet;
using EpicGames.Core;
using EpicGames.Serialization;
using Jupiter.Common;
using Jupiter.Common.Implementation;
using Jupiter.Implementation;
using Jupiter.Utils;
using Microsoft.AspNetCore.Authorization;
using Microsoft.AspNetCore.Http;
using Microsoft.AspNetCore.Mvc;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.Extensions.Logging;
using Microsoft.Extensions.Options;
using Microsoft.Extensions.Primitives;
using OpenTelemetry.Trace;
using Serilog;
using BinaryReader = System.IO.BinaryReader;
using ContentHash = Jupiter.Implementation.ContentHash;
using ILogger = Serilog.ILogger;

namespace Jupiter.Controllers
{
	[ApiController]
	[Produces(MediaTypeNames.Application.Json, MediaTypeNames.Application.Octet, CustomMediaTypeNames.UnrealCompactBinary)]
	[Route("api/v1/symbols")]
	[Authorize]
	public class SymbolsController : ControllerBase
	{
		private readonly IRefService _refService;
		private readonly IBlobService _blobStore;
		private readonly IDiagnosticContext _diagnosticContext;
		private readonly BufferedPayloadFactory _bufferedPayloadFactory;
		private readonly FormatResolver _formatResolver;
		private readonly NginxRedirectHelper _nginxRedirectHelper;
		private readonly IRequestHelper _requestHelper;
		private readonly INamespacePolicyResolver _namespacePolicyResolver;
		private readonly Tracer _tracer;
		private readonly ILogger<SymbolsController> _logger;
		private readonly ILogger? _auditLogger;

		public SymbolsController(IRefService refService, IBlobService blobStore, IDiagnosticContext diagnosticContext, BufferedPayloadFactory bufferedPayloadFactory, FormatResolver formatResolver, NginxRedirectHelper nginxRedirectHelper, IRequestHelper requestHelper, INamespacePolicyResolver namespacePolicyResolver, Tracer tracer, ILogger<SymbolsController> logger, IOptionsMonitor<SymbolsSettings> symbolSettings)
		{
			_refService = refService;
			_blobStore = blobStore;
			_diagnosticContext = diagnosticContext;
			_bufferedPayloadFactory = bufferedPayloadFactory;
			_formatResolver = formatResolver;
			_nginxRedirectHelper = nginxRedirectHelper;
			_requestHelper = requestHelper;
			_namespacePolicyResolver = namespacePolicyResolver;
			_tracer = tracer;
			_logger = logger;
			_auditLogger = symbolSettings.CurrentValue.EnableAuditLog ? Serilog.Log.ForContext("LogType", "Audit") : null;
		}

		/// <summary>
		///  Fetch a symbol file
		/// </summary>
		/// <param name="ns">Namespace. Each namespace is completely separated from each other. Use for different types of data that is never expected to be similar (between two different games for instance). Example: `uc4.ddc`</param>
		/// <param name="moduleName">The name of the module, so Foo.pdb for instance</param>
		/// <param name="identifier">The pdb identifier and age</param>
		/// <param name="fileName">The specific file to fetch, either pdb or ptrs</param>
		[HttpGet("{ns}/{moduleName}/{identifier}/{fileName}", Order = 500)]
		[Produces(CustomMediaTypeNames.UnrealCompactBinary, MediaTypeNames.Application.Octet)]
		[ProducesDefaultResponseType]
		public async Task<IActionResult> GetAsync(
			[FromRoute][Required] NamespaceId ns,
			[FromRoute][Required] string moduleName,
			[FromRoute][Required] string identifier,
			[FromRoute][Required] string fileName)
		{
			BucketId bucket = new BucketId(moduleName);
			ActionResult? accessResult = await _requestHelper.HasAccessToScopeAsync(User, Request, new AccessScope(ns, bucket), new[] { JupiterAclAction.ReadObject });
			if (accessResult != null)
			{
				return accessResult;
			}

			LogAuditEntry(HttpMethod.Get, ns, moduleName, identifier, fileName);

			try
			{
				(RefRecord symbolRecord, BlobContents? maybeBlob) = await _refService.GetAsync(ns, bucket, RefId.FromName($"{moduleName}.{identifier}.{fileName}"), Array.Empty<string>());
				
				if (maybeBlob == null)
				{
					throw new InvalidOperationException($"Blob was null when attempting to fetch {ns} {bucket} {moduleName} {identifier} {fileName}");
				}

				await using BlobContents blob = maybeBlob;
				
				Response.Headers[CommonHeaders.HashHeaderName] = symbolRecord.BlobIdentifier.ToString();
				Response.Headers[CommonHeaders.LastAccessHeaderName] = symbolRecord.LastAccess.ToString(CultureInfo.InvariantCulture);
				
				const int BufferSize = 64 * 1024;
				
				IServerTiming? serverTiming = Request.HttpContext.RequestServices.GetService<IServerTiming>();
				using ServerTimingMetricScoped? serverTimingScope =
					serverTiming?.CreateServerTimingMetricScope("body.write", "Time spent writing body");

				string responseType = _formatResolver.GetResponseType(Request, null, CustomMediaTypeNames.UnrealCompactBinary);
				Tracer.CurrentSpan.SetAttribute("response-type", responseType);
				
				using TelemetrySpan scope = _tracer.StartActiveSpan("body.write").SetAttribute("operation.name", "body.write");

				switch (responseType)
				{
					case CustomMediaTypeNames.UnrealCompactBinary:
						{
							long contentLength = blob.Length;
							scope.SetAttribute("content-length", contentLength);
							
							Response.ContentLength = contentLength;
							Response.ContentType = responseType;
							Response.StatusCode = StatusCodes.Status200OK;

							await blob.Stream.CopyToAsync(Response.Body, BufferSize, HttpContext.RequestAborted);
							break;
						}
					case MediaTypeNames.Application.Octet:
						{
							byte[] blobContents = await blob.Stream.ToByteArrayAsync(HttpContext.RequestAborted);
							CbObject cb = new CbObject(blobContents);

							long contentLength = cb["pdbSize"].AsInt64();
							scope.SetAttribute("content-length", contentLength);
							
							Response.ContentLength = contentLength;
							Response.ContentType = responseType;
							Response.StatusCode = StatusCodes.Status200OK;

							CbArray chunks = cb["pdbChunks"].AsArray();
					
							foreach (CbField chunk in chunks)
							{
								ContentId contentId = ContentId.FromIoHash(chunk.AsBinaryAttachment().Hash);

								try
								{
									(BlobContents contents, string mimeType, BlobId? _) = await _blobStore.GetCompressedObjectAsync(ns, contentId, HttpContext.RequestServices, cancellationToken: HttpContext.RequestAborted);
									
									Stream streamToCopy;

									switch (mimeType)
									{
										case CustomMediaTypeNames.UnrealCompressedBuffer:
											CompressedBufferUtils bufferUtils = new CompressedBufferUtils(_tracer, _bufferedPayloadFactory);
											(IBufferedPayload decompressedPayload, IoHash _) = await bufferUtils.DecompressContentAsync(contents.Stream, (ulong)contents.Length, cancellationToken: HttpContext.RequestAborted);
											streamToCopy = decompressedPayload.GetStream();
											break;
										case MediaTypeNames.Application.Octet:
											streamToCopy = contents.Stream;
											break;
										default:
											throw new NotImplementedException($"Unknown chunk mime type {mimeType}");
									}
									
									await streamToCopy.CopyToAsync(Response.Body, BufferSize, HttpContext.RequestAborted);
								}
								catch (BlobNotFoundException)
								{
									return NotFound("Symbol contains missing chunks");
								}
							}
							break;
						}
					default:
						throw new NotImplementedException($"Unknown expected response type {responseType}");
				}
			}
			catch (RefNotFoundException)
			{
				return NotFound("Symbol not found");
			}
			catch (OperationCanceledException)
			{
				// do not raise exceptions for canceled writes
				// as we have already started writing a response we can not change the status code
				// so we just drop a warning and proceed
				_logger.LogWarning("The operation was canceled while writing the body");
			}
			catch (RemoteServiceException e)
			{
				return Problem(e.Message, null, (int)HttpStatusCode.ServiceUnavailable);
			}

			// content was written above
			return new EmptyResult();
		}

		[HttpPut("{ns}/{moduleName}", Order = 500)]
		[DisableRequestSizeLimit]
		[RequiredContentType(CustomMediaTypeNames.UnrealCompactBinary, MediaTypeNames.Application.Octet)]
		public async Task<IActionResult> PutSymbolsAsync(
			[FromRoute][Required] NamespaceId ns,
			[FromRoute][Required] string moduleName)
		{
			BucketId bucket = new BucketId(moduleName);
			ActionResult? accessResult = await _requestHelper.HasAccessToScopeAsync(User, Request, new AccessScope(ns, bucket), new[] { JupiterAclAction.WriteObject });
			if (accessResult != null)
			{
				return accessResult;
			}

			_diagnosticContext.Set("Content-Length", Request.ContentLength ?? -1);

			using IBufferedPayload payload = await _bufferedPayloadFactory.CreateFromRequestAsync(Request, "put-symbols", HttpContext.RequestAborted);

			CbObject payloadObject;
			BlobId payloadHash;
			string fileName = moduleName;
			string pdbIdentifier;
			int pdbAge;
			
			try
			{
				await using Stream payloadStream = payload.GetStream();
				
				switch (Request.ContentType)
				{
					case CustomMediaTypeNames.UnrealCompactBinary:
						{
							await using MemoryStream ms = new MemoryStream();
							await payloadStream.CopyToAsync(ms);
							payloadObject = new CbObject(ms.ToArray());
							payloadHash = BlobId.FromBlob(payloadObject.GetView().ToArray());
							pdbIdentifier = payloadObject["pdbIdentifier"].AsString();
							pdbAge = payloadObject["pdbAge"].AsInt32();
							break;
						}
					case MediaTypeNames.Application.Octet:
						{
							BlobId attachmentHash = await BlobId.FromStreamAsync(payloadStream, HttpContext.RequestAborted);
							IoHash attachmentIoHash = attachmentHash.AsIoHash();

							(pdbIdentifier, pdbAge) = ExtractModuleInformation(moduleName, payload);

							byte[] blob = CreateCompactBinaryForSymbol(attachmentIoHash, moduleName, pdbIdentifier, pdbAge, payload.Length);
							payloadObject = new CbObject(blob);
							payloadHash = BlobId.FromBlob(blob);
							
							bool? bypassCache = _namespacePolicyResolver.GetPoliciesForNs(ns).BypassCacheOnWrite;
							await _blobStore.PutObjectKnownHashAsync(ns, payload, attachmentHash, bucket, bypassCache: bypassCache, cancellationToken: HttpContext.RequestAborted);
							break;
						}
					default:
						throw new Exception($"Unknown request type {Request.ContentType}");
				}
			}
			catch (ClientSendSlowException e)
			{
				return Problem(e.Message, null, (int)HttpStatusCode.RequestTimeout);
			}

			LogAuditEntry(HttpMethod.Put, ns, moduleName, pdbIdentifier, fileName);

			try
			{
				List<ContentHash> missingHashes = await PutSymbolsRefAsync(ns, bucket, moduleName, pdbIdentifier, pdbAge, fileName, payloadObject, payloadHash);
				return Ok(new PutObjectResponse(missingHashes.ToArray()));
			}
			catch (RefAlreadyExistsException)
			{
				return Problem($"Symbol already exists {ns} {moduleName} {pdbIdentifier} {fileName}", statusCode: (int)HttpStatusCode.Conflict);
			}
			catch (RemoteServiceException e)
			{
				return Problem(e.Message, null, (int)HttpStatusCode.ServiceUnavailable);
			}
		}

		private async Task<List<ContentHash>> PutSymbolsRefAsync(NamespaceId ns, BucketId bucket, string moduleName, string identifier, int age, string fileName, CbObject payloadObject, BlobId payloadHash)
		{
			RefId refId = RefId.FromName($"{moduleName}.{identifier}{age}.{fileName}");
			{
				using TelemetrySpan scope = _tracer.StartActiveSpan("ref.put").SetAttribute("operation.name", "ref.put").SetAttribute("resource.name", refId.ToString());

				(ContentId[] missingReferences, BlobId[] missingBlobs) = await _refService.PutAsync(ns, bucket, refId, payloadHash, payloadObject, cancellationToken: HttpContext.RequestAborted);

				List<ContentHash> missingHashes = new List<ContentHash>(missingReferences);
				missingHashes.AddRange(missingBlobs);
				ContentHash[] missingArray = missingHashes.ToArray();
				scope.SetAttribute("NeedsCount", missingArray.Length);

				return missingHashes;
			}
		}

		private static byte[] CreateCompactBinaryForSymbol(IoHash attachmentIoHash, string moduleName, string pdbIdentifier, int pdbAge, long pdbSize)
		{
			CbWriter writer = new CbWriter();
			writer.BeginObject();
							
			writer.BeginArray("pdbChunks");
			writer.WriteBinaryAttachmentValue(attachmentIoHash);
			writer.EndArray();
			
			writer.WriteString("moduleName", moduleName);
			writer.WriteString("pdbIdentifier", pdbIdentifier);
			writer.WriteInteger("pdbAge", pdbAge);
			writer.WriteInteger("pdbSize", pdbSize);
							
			writer.EndObject();

			return writer.ToByteArray();
		}

		#region Blob endpoints

		[HttpGet("{ns}/{moduleName}/blobs/{id}")]
		[ProducesResponseType(type: typeof(byte[]), 200)]
		[ProducesResponseType(type: typeof(ValidationProblemDetails), 400)]
		[Produces(CustomMediaTypeNames.UnrealCompressedBuffer, MediaTypeNames.Application.Octet)]
		public async Task<IActionResult> GetBlobAsync(
			[FromRoute][Required] NamespaceId ns,
			[FromRoute][Required] string moduleName,
			[Required] ContentId id,
			[FromQuery] bool supportsRedirect = false)
		{
			BucketId bucket = new BucketId(moduleName);
			ActionResult? result = await _requestHelper.HasAccessToScopeAsync(User, Request, new AccessScope(ns, bucket), new[] { JupiterAclAction.ReadObject });
			if (result != null)
			{
				return result;
			}

			try
			{
				(BlobContents blobContents, string mediaType, BlobId? contentHash) = await _blobStore.GetCompressedObjectAsync(ns, id, HttpContext.RequestServices, supportsRedirectUri: supportsRedirect);

				StringValues acceptHeader = Request.Headers["Accept"];
				if (!acceptHeader.Contains("*/*") && acceptHeader.Count != 0 && !acceptHeader.Contains(mediaType))
				{
					return new UnsupportedMediaTypeResult();
				}

				if (contentHash != null && Request.Headers.Range.Count == 0)
				{
					// send the hash of the object is we are fetching the full blob
					Response.Headers[CommonHeaders.HashHeaderName] = contentHash.ToString();
				}

				if (blobContents.RedirectUri != null)
				{
					return Redirect(blobContents.RedirectUri.ToString());
				}

				if (_nginxRedirectHelper.CanRedirect(Request, blobContents))
				{
					return _nginxRedirectHelper.CreateActionResult(blobContents, mediaType);
				}

				return File(blobContents.Stream, mediaType, enableRangeProcessing: true);
			}
			catch (BlobNotFoundException e)
			{
				return NotFound(new ValidationProblemDetails { Title = $"Blob {e.Blob} not found" });
			}
			catch (ContentIdResolveException e)
			{
				return NotFound(new ValidationProblemDetails { Title = $"Content Id {e.ContentId} not found" });
			}
			catch (RemoteServiceException e)
			{
				return Problem(e.Message, null, (int)HttpStatusCode.ServiceUnavailable);
			}
		}

		[HttpPut("{ns}/{moduleName}/blobs/{id}", Order = 500)]
		[DisableRequestSizeLimit]
		[RequiredContentType(CustomMediaTypeNames.UnrealCompressedBuffer, MediaTypeNames.Application.Octet)]
		public async Task<IActionResult> PutBlobAsync(
			[FromRoute][Required] NamespaceId ns,
			[FromRoute][Required] string moduleName,
			[Required] BlobId id)
		{
			BucketId bucket = new BucketId(moduleName);
			ActionResult? result = await _requestHelper.HasAccessToScopeAsync(User, Request, new AccessScope(ns, bucket), new[] { JupiterAclAction.WriteObject });
			if (result != null)
			{
				return result;
			}

			_diagnosticContext.Set("Content-Length", Request.ContentLength ?? -1);

			try
			{
				bool? bypassCache = _namespacePolicyResolver.GetPoliciesForNs(ns).BypassCacheOnWrite;
				
				using IBufferedPayload payload = await _bufferedPayloadFactory.CreateFromRequestAsync(Request, "put-symbol-blob", HttpContext.RequestAborted);
				if (Request.ContentType == CustomMediaTypeNames.UnrealCompressedBuffer)
				{
					ContentId cid = ContentId.FromBlobIdentifier(id);

					ContentId identifier = await _blobStore.PutCompressedObjectAsync(ns, payload, cid, HttpContext.RequestServices, bucketHint: bucket, bypassCache: bypassCache, cancellationToken: HttpContext.RequestAborted);

					return Ok(new BlobUploadResponse(identifier.AsBlobIdentifier()));
				}
				else if (Request.ContentType == MediaTypeNames.Application.Octet)
				{
					Uri? uri = await _blobStore.MaybePutObjectWithRedirectAsync(ns, id, bucketHint: bucket, cancellationToken: HttpContext.RequestAborted);
					if (uri != null)
					{
						return Ok(new BlobUploadUriResponse(id, uri));
					}

					BlobId identifier = await _blobStore.PutObjectAsync(ns, payload, id, bucketHint: bucket, bypassCache: bypassCache, cancellationToken: HttpContext.RequestAborted);
					return Ok(new BlobUploadResponse(identifier));
				}
				else
				{
					throw new NotImplementedException("Unsupported mediatype: " + Request.ContentType);
				}
			}
			catch (HashMismatchException e)
			{
				return BadRequest(new ProblemDetails
				{
					Title = $"Incorrect hash, got hash \"{e.SuppliedHash}\" but hash of content was determined to be \"{e.ContentHash}\"",
					Type = ProblemTypes.HashMismatchError
				});
			}
			catch (ResourceHasToManyRequestsException)
			{
				return StatusCode(StatusCodes.Status429TooManyRequests);
			}
			catch (ClientSendSlowException e)
			{
				return Problem(e.Message, null, (int)HttpStatusCode.RequestTimeout);
			}
			catch (TaskCanceledException)
			{
				return StatusCode(StatusCodes.Status408RequestTimeout, "Request cancelled");
			}
			catch (RemoteServiceException e)
			{
				return Problem(e.Message, null, (int)HttpStatusCode.ServiceUnavailable);
			}
		}
		#endregion

		private void LogAuditEntry(HttpMethod method, NamespaceId ns, string moduleName, string identifier, string fileName)
		{
			_auditLogger?.Information("{HttpMethod} '{Namespace}'/'{ModuleName}:{Identifier}' {FileName} IP:{IP} User:{Username} UserAgent:\"{Useragent}\"", method,ns, moduleName, identifier, fileName, Request.HttpContext.Connection.RemoteIpAddress, User?.Identity?.Name ?? "Unknown-user", string.Join(' ', Request.Headers.UserAgent.ToArray()));
		}

		private static (string, int) ExtractModuleInformation(string moduleName, IBufferedPayload decompressedContent)
		{
			using Stream s = decompressedContent.GetStream();
			string extension = Path.GetExtension(moduleName);
			switch (extension)
			{
				case ".pdb":
					return ExtractModuleInformationPdb(s);
				default:
					throw new NotImplementedException($"Unhandled extension type: {extension}");
			}
		}

		private static int GetBlockCountForLength(int length, int blockSize)
		{
			// Ceiling without floating-point imprecision
			return (length + blockSize - 1) / blockSize;
		}

		private static (string pdbGuid, int pdbAge) ExtractModuleInformationPdb(Stream stream)
		{
			// the pdb format is somewhat documented here: 
			// https://llvm.org/docs/PDB/MsfFile.html
			// as well as here
			// https://github.com/microsoft/microsoft-pdb

			stream.Seek(0, SeekOrigin.Begin);
			using BinaryReader reader = new BinaryReader(stream, Encoding.ASCII);
			
			// extract magic
			const string MagicHeader = "Microsoft C/C++ MSF 7.00\r\n\u001aDS\0\0\0";
			byte[] magicBytes = reader.ReadBytes(MagicHeader.Length);
			string magicString = Encoding.ASCII.GetString(magicBytes);
			if (!string.Equals(magicString, MagicHeader, StringComparison.OrdinalIgnoreCase))
			{
				throw new Exception("Failed to find expected magic for pdb header");
			}

			// parse the super block
			int blockSize = reader.ReadInt32();
			int freeBlockMapIndex = reader.ReadInt32();
			int blockCount = reader.ReadInt32();
			int directoryStreamLength = reader.ReadInt32();
			int _ = reader.ReadInt32();
			int hintBlock = reader.ReadInt32();

			switch (blockSize)
			{
				case 512:
				case 1024:
				case 2048:
				case 4096:
				case 8192:
					break;
				default:
					throw new Exception($"Unsupported block size: {blockSize}");
			}

			if (freeBlockMapIndex != 1 && freeBlockMapIndex != 2)
			{
				throw new Exception("Unexpected free block map index");
			}

			if (blockCount * (long)blockSize != reader.BaseStream.Length)
			{
				throw new Exception("Unexpected pdb stream length");
			}

			// build the stream directory
			long streamDirectoryOffset = (long)blockSize * hintBlock;
			reader.BaseStream.Seek(streamDirectoryOffset, SeekOrigin.Begin);
			
			int directoryStreamBlockCount = GetBlockCountForLength(directoryStreamLength, blockSize);
			int[] directoryBlocks = new int[directoryStreamBlockCount];
			for (int i = 0; i < directoryStreamBlockCount; ++i)
			{
				directoryBlocks[i] = reader.ReadInt32();
			}
			
			byte[] streamDirectory = new byte[directoryStreamBlockCount * blockSize];
			int streamDirectoryBufferOffset = 0;

			foreach (int directoryBlock in directoryBlocks)
			{
				reader.BaseStream.Seek((long)blockSize * directoryBlock, SeekOrigin.Begin);
				streamDirectoryBufferOffset += reader.Read(streamDirectory, streamDirectoryBufferOffset, blockSize);
			}
			
			// Read the stream directory (https://llvm.org/docs/PDB/MsfFile.html#the-stream-directory)
			using Stream streamDirectoryStream = new MemoryStream(streamDirectory);
			using BinaryReader streamDirectoryReader = new BinaryReader(streamDirectoryStream);
			int streamCount = streamDirectoryReader.ReadInt32();

			// PDB info is stored at stream index 1, containing the GUID
			const int PdbStreamIndex = 1;
			
			// Debug info is stored at stream index 3, containing the age
			// WARNING: The age is also located in the PDB info stream, but in some unknown circumstances it does not match what we expect, so we use this one instead.
			const int DbiStreamIndex = 3;
			
			// We only need to read the stream lengths up to the index of the last stream that we care about.
			// The lengths are used to calculate the block count for each stream, which can then be used to iterate over the blocks for each stream.
			const int StreamsLengthsToRead = DbiStreamIndex + 1;

			if (streamCount < StreamsLengthsToRead)
			{
				throw new Exception("Not enough streams to read required information");
			}

			int[] streamLengths = new int[StreamsLengthsToRead];

			for (int i = 0; i < streamLengths.Length; ++i)
			{
				streamLengths[i] = streamDirectoryReader.ReadInt32();
			}
			
			// Skip reading the remaining stream lengths
			streamDirectoryReader.BaseStream.Seek((streamCount - StreamsLengthsToRead) * sizeof(int), SeekOrigin.Current);

			// Stream blocks are represented as a 2-dimensional array containing the non-contiguous block indices for each stream index.
			long streamBlocksStartPosition = streamDirectoryReader.BaseStream.Position;

			Guid pdbGuid;
			int pdbAge;

			// Read PDB info
			{
				int streamBlockCount;
				
				// Skip to the blocks for the PDB stream
				for (int i = 0; i < PdbStreamIndex; ++i)
				{
					streamBlockCount = GetBlockCountForLength(streamLengths[i], blockSize);
					streamDirectoryReader.BaseStream.Seek(streamBlockCount * sizeof(int), SeekOrigin.Current);
				}

				int streamLength = streamLengths[PdbStreamIndex];
				streamBlockCount = GetBlockCountForLength(streamLength, blockSize);

				if (streamBlockCount == 0)
				{
					throw new Exception("No blocks found for stream");
				}
				
				// We only care about the first block of the stream, since we're just reading the header
				int firstStreamBlock = streamDirectoryReader.ReadInt32();
				reader.BaseStream.Seek(firstStreamBlock * (long)blockSize, SeekOrigin.Begin);
			
				// Skip to Guid location
				const int PdbGuidOffset = 12;
				reader.BaseStream.Seek(PdbGuidOffset, SeekOrigin.Current);
				pdbGuid = new Guid(reader.ReadBytes(16));
			}
			
			streamDirectoryReader.BaseStream.Seek(streamBlocksStartPosition, SeekOrigin.Begin);

			// Read Debug info
			{
				int streamBlockCount;
				
				// Skip to the blocks for the Debug stream
				for (int i = 0; i < DbiStreamIndex; ++i)
				{
					streamBlockCount = GetBlockCountForLength(streamLengths[i], blockSize);
					streamDirectoryReader.BaseStream.Seek(streamBlockCount * sizeof(int), SeekOrigin.Current);
				}

				int streamLength = streamLengths[DbiStreamIndex];
				streamBlockCount = GetBlockCountForLength(streamLength, blockSize);

				if (streamBlockCount == 0)
				{
					throw new Exception("No blocks found for stream");
				}
				
				// We only care about the first block of the stream, since we're just reading the header
				int firstStreamBlock = streamDirectoryReader.ReadInt32();
				reader.BaseStream.Seek(firstStreamBlock * (long)blockSize, SeekOrigin.Begin);

				// Skip to Age location
				const int PdbAgeOffset = 8;
				reader.BaseStream.Seek(PdbAgeOffset, SeekOrigin.Current);
				pdbAge = reader.ReadInt32();
			}

			return (pdbGuid.ToString("N").ToUpperInvariant(), pdbAge);
		}
	}

	public class SymbolsSettings
	{
		public bool EnableAuditLog { get; set; }
	}
}
