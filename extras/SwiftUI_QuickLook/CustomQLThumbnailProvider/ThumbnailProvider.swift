//
//  ThumbnailProvider.swift
//  CustomQLThumbnailProvider
//
//  Created by Itsuki on 2025/09/29.
//

import CoreGraphics
import Foundation
import OSLog
import QuickLookThumbnailing

private let logger = Logger(subsystem: "it.sephiroth.CustomQLThumbnailProvider", category: "Thumbnail")

/// The small photo that Finder shows in place of the icon.
final class ThumbnailProvider: QLThumbnailProvider {

    override func provideThumbnail(for request: QLFileThumbnailRequest,
                                   _ handler: @escaping (QLThumbnailReply?, Error?) -> Void) {
        do {
            let longest = max(request.maximumSize.width, request.maximumSize.height) * request.scale
            let image = try PFR1Decoder.decodeSmall(from: Data(contentsOf: request.fileURL), pixels: longest)
            let scale = min(request.maximumSize.width / CGFloat(image.width), request.maximumSize.height / CGFloat(image.height))
            let size = CGSize(width: max(1, CGFloat(image.width) * scale), height: max(1, CGFloat(image.height) * scale))
            handler(QLThumbnailReply(contextSize: size) { context in
                context.interpolationQuality = .high
                // The context is in pixels, and already turned the way Core Graphics draws.
                context.draw(image, in: CGRect(x: 0, y: 0, width: context.width, height: context.height))
                return true
            }, nil)
        } catch {
            logger.error("Cannot open the photo: \(String(describing: error), privacy: .public)")
            handler(nil, error)
        }
    }
}
