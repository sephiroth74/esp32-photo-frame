//
//  PreviewProvider.swift
//  PFR1QuickLookExtension
//
//  Created by Alessandro Crugnola on 27.01.2026.
//

import Cocoa
import OSLog
import Quartz
import UniformTypeIdentifiers

/// The photo that Finder shows with the space bar, and on the right in the column view.
class PreviewProvider: QLPreviewProvider, QLPreviewingController {

    private let logger = Logger(subsystem: "it.sephiroth.PFR1QuickLookExtension", category: "PreviewProvider")

    func providePreview(
        for request: QLFilePreviewRequest,
        completionHandler: @escaping (QLPreviewReply?, Error?) -> Void
    ) {
        do {
            let (image, header) = try PFR1Decoder.decodeImage(from: Data(contentsOf: request.fileURL))
            guard let png = PFR1Decoder.png(image) else { throw PFR1DecoderError.cannotDraw }
            let reply = QLPreviewReply(dataOfContentType: .png, contentSize: header.viewerSize) { _ in png }
            completionHandler(reply, nil)
        } catch {
            logger.error("Cannot open the photo: \(String(describing: error), privacy: .public)")
            completionHandler(nil, error)
        }
    }
}
