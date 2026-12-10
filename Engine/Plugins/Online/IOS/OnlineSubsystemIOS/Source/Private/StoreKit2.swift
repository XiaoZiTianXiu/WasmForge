// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import Foundation
import StoreKit

@objcMembers class StoreKit2 : NSObject
{
	static func testRefund(_ transactionId: UInt64, inScene: UIWindowScene)
	{
		Task
		{
#if os(tvOS)
			print("Refund is not supported on tvOS.")
#else
			do
			{
				let status = try await Transaction.beginRefundRequest(for: transactionId, in:inScene)
				print("Refund status: \(status)")
			}
			catch
			{
				print("Refund request failed: \(error)")
			}
#endif
		}
	}

	static func getCountry(_ completionHandler: @escaping (String) -> Void) 
	{
		Task 
		{
			let countryCode: String
        
			if let storefront = await Storefront.current 
			{
				countryCode = storefront.countryCode
			} 
			else 
			{
				countryCode = ""
			}

			DispatchQueue.main.async 
			{
				completionHandler(countryCode)
			}
		}
	}
}

