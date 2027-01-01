internal import AppKit
import CoreGraphics
import Foundation
import ImageIO
import UniformTypeIdentifiers
import zlib

// Reader of .pfr1 files, versions 1 and 2. The format is described in docs/PFR_FORMAT.md of the branch feature/rewrite.

/// What is known about a photo in the file. A pair has two of them.
nonisolated struct PFR1Photo {
    let name: String
    let date: DateComponents?
}

nonisolated struct PFR1Header {
    let magic: UInt32
    let version: UInt8
    let headerLen: UInt16
    let width: UInt16
    let height: UInt16
    /// Quarter turns of the frame: pixels are always in the order of the panel.
    let rotation: UInt8
    /// 0 = black and white, 1 = 6 colors
    let colorMode: UInt8
    let payloadLen: UInt32
    let headerCRC32: UInt32
    /// Texts that are already part of the image: 1 = date, 2 = name. Version 1 cannot tell.
    let drawn: UInt8
    let photos: [PFR1Photo]
    /// A small JPEG of the photo.
    let thumbnail: Data?

    /// Size in pixels for who looks at the photo.
    var viewerSize: CGSize {
        rotation % 2 == 0 ? CGSize(width: Int(width), height: Int(height)) : CGSize(width: Int(height), height: Int(width))
    }

    /// The date of the first photo, if it is known.
    var date: Date? {
        photos.first?.date.flatMap { Calendar(identifier: .gregorian).date(from: $0) }
    }
}

enum PFR1DecoderError: LocalizedError {
    case tooSmall
    case badMagic
    case unsupportedVersion(UInt8)
    case badHeader
    case badHeaderCRC
    case payloadTooShort
    case badPayloadCRC
    case cannotDraw

    var errorDescription: String? {
        switch self {
        case .tooSmall, .payloadTooShort: return "The file is incomplete."
        case .badMagic: return "This is not a .pfr1 file."
        case .unsupportedVersion(let version): return "Version \(version) of the .pfr1 format is not supported."
        case .badHeader, .badHeaderCRC, .badPayloadCRC: return "The file is damaged."
        case .cannotDraw: return "The photo cannot be drawn."
        }
    }
}

nonisolated final class PFR1Decoder {
    private static let magic: UInt32 = 0x5046_5231  // 'PFR1' LE

    private typealias Color = (UInt8, UInt8, UInt8)

    /// The inks as they look on a white wall. The frame uses the same colors for its thumbnails and for its web page.
    private static let black: Color = (0x40, 0x29, 0x44)
    private static let white: Color = (0xF7, 0xF7, 0xF7)
    private static let yellow: Color = (0xFF, 0xF7, 0x00)
    private static let red: Color = (0xC6, 0x2C, 0x25)
    private static let blue: Color = (0x4E, 0x74, 0xD2)
    private static let green: Color = (0x47, 0x8A, 0x67)

    /// Version 2 has the codes of the panel, version 1 had a byte for every pixel.
    private static let inks: [(code: Int, old: Int, color: Color)] = [
        (0, 0x00, black), (1, 0xFF, white), (2, 0xFC, yellow), (3, 0xE0, red), (5, 0x03, blue), (6, 0x1C, green),
    ]

    // MARK: - Reading

    static func decodeHeader(from data: Data) throws -> PFR1Header {
        try parse(data).header
    }

    static func decode(from data: Data) throws -> (NSImage, PFR1Header) {
        let (image, header) = try decodeImage(from: data)
        return (NSImage(cgImage: image, size: header.viewerSize), header)
    }

    /// The whole photo, turned upright.
    static func decodeImage(from data: Data) throws -> (CGImage, PFR1Header) {
        let (header, pixels) = try parse(data)
        guard crc(pixels) == data.readUInt32LE(at: pixels.endIndex - data.startIndex) else {
            throw PFR1DecoderError.badPayloadCRC
        }
        guard let stored = storedImage(header, pixels), let upright = turned(stored, header) else {
            throw PFR1DecoderError.cannotDraw
        }
        return (upright, header)
    }

    /// An image for a list: the thumbnail of the file if it has enough pixels, otherwise the whole photo.
    static func decodeSmall(from data: Data, pixels: CGFloat) throws -> CGImage {
        let header = try decodeHeader(from: data)
        if let thumbnail = header.thumbnail, let source = CGImageSourceCreateWithData(thumbnail as CFData, nil) {
            let options: [CFString: Any] = [
                kCGImageSourceCreateThumbnailFromImageAlways: true,
                kCGImageSourceCreateThumbnailWithTransform: true,  // the EXIF orientation turns it upright
                kCGImageSourceThumbnailMaxPixelSize: 4096,
            ]
            if let image = CGImageSourceCreateThumbnailAtIndex(source, 0, options as CFDictionary),
                CGFloat(max(image.width, image.height)) >= pixels {
                return image
            }
        }
        return try decodeImage(from: data).0
    }

    static func png(_ image: CGImage) -> Data? {
        let data = NSMutableData()
        guard let destination = CGImageDestinationCreateWithData(data, UTType.png.identifier as CFString, 1, nil) else {
            return nil
        }
        CGImageDestinationAddImage(destination, image, nil)
        return CGImageDestinationFinalize(destination) ? data as Data : nil
    }

    /// For people: the same text in the window of the app and in the information panel.
    static func describe(_ url: URL) throws -> String {
        let data = try Data(contentsOf: url)
        let header = try decodeHeader(from: data)
        var lines = [
            "File: \(url.lastPathComponent)",
            "Size: \(data.count) bytes",
            "Version: \(header.version)",
            "Pixels: \(Int(header.viewerSize.width)) x \(Int(header.viewerSize.height))",
            "Colors: \(header.colorMode == 1 ? "6" : "black and white")",
            "Rotation: \(Int(header.rotation) * 90)°",
        ]
        for photo in header.photos {
            lines.append("Name: \(photo.name.isEmpty ? "unknown" : photo.name)")
            if let date = photo.date, let year = date.year, let month = date.month, let day = date.day {
                lines.append(String(format: "Date: %04d-%02d-%02d", year, month, day))
            } else {
                lines.append("Date: unknown")
            }
        }
        if header.version >= 2 {
            let drawn = [(1, "date"), (2, "name")].filter { Int(header.drawn) & $0.0 != 0 }.map(\.1)
            lines.append("On the photo: \(drawn.isEmpty ? "nothing" : drawn.joined(separator: ", "))")
            lines.append("Thumbnail: \(header.thumbnail.map { "\($0.count) bytes" } ?? "none")")
        }
        return lines.joined(separator: "\n")
    }

    // MARK: - Format

    private static func parse(_ file: Data) throws -> (header: PFR1Header, pixels: Data) {
        guard file.count >= 21 else { throw PFR1DecoderError.tooSmall }
        guard file.readUInt32LE(at: 0) == magic else { throw PFR1DecoderError.badMagic }
        let version = file.byte(at: 4)
        guard version == 1 || version == 2 else { throw PFR1DecoderError.unsupportedVersion(version) }

        let headerLen = version == 1 ? 21 : 32
        guard file.count >= headerLen else { throw PFR1DecoderError.tooSmall }
        guard Int(file.readUInt16LE(at: 5)) == headerLen else { throw PFR1DecoderError.badHeader }
        let headerCRC = file.readUInt32LE(at: headerLen - 4)
        guard crc(file.part(0, headerLen - 4)) == headerCRC else { throw PFR1DecoderError.badHeaderCRC }

        let width = Int(file.readUInt16LE(at: 7)), height = Int(file.readUInt16LE(at: 9))
        let rotation = file.byte(at: 11), colorMode = file.byte(at: 12)
        let payloadLen = Int(file.readUInt32LE(at: 13))
        let rowLen = version == 1 ? width : colorMode == 1 ? (width + 1) / 2 : (width + 7) / 8
        guard width > 0, height > 0, rotation <= 3, colorMode <= 1, payloadLen == rowLen * height,
            version == 1 || file.byte(at: 17) == colorMode
        else { throw PFR1DecoderError.badHeader }
        guard file.count >= headerLen + payloadLen + 4 else { throw PFR1DecoderError.payloadTooShort }

        // Name, date and thumbnail are optional: if they are damaged the photo is still good.
        var photos: [PFR1Photo] = []
        var thumbnail: Data?
        if version == 2 {
            let detailsLen = Int(file.readUInt16LE(at: 23)), thumbnailLen = Int(file.readUInt16LE(at: 25))
            let details = headerLen + payloadLen + 4
            if detailsLen > 4, file.count >= details + detailsLen {
                photos = readPhotos(file.part(details, detailsLen))
            }
            if thumbnailLen > 0, file.count >= details + detailsLen + thumbnailLen {
                thumbnail = file.part(details + detailsLen, thumbnailLen)
            }
        }
        let header = PFR1Header(
            magic: magic, version: version, headerLen: UInt16(headerLen), width: UInt16(width), height: UInt16(height),
            rotation: rotation, colorMode: colorMode, payloadLen: UInt32(payloadLen), headerCRC32: headerCRC,
            drawn: version == 1 ? 0 : file.byte(at: 18), photos: photos, thumbnail: thumbnail)
        return (header, file.part(headerLen, payloadLen))
    }

    private static func readPhotos(_ block: Data) -> [PFR1Photo] {
        let end = block.count - 4
        guard crc(block.part(0, end)) == block.readUInt32LE(at: end) else { return [] }
        var photos: [PFR1Photo] = []
        var at = 1
        for _ in 0..<block.byte(at: 0) {
            guard at + 5 <= end else { return [] }
            let year = Int(block.readUInt16LE(at: at)), month = Int(block.byte(at: at + 2)), day = Int(block.byte(at: at + 3))
            let length = Int(block.byte(at: at + 4))
            guard at + 5 + length <= end else { return [] }
            let name = String(decoding: block.part(at + 5, length), as: UTF8.self)
            photos.append(PFR1Photo(name: name, date: year == 0 ? nil : DateComponents(year: year, month: month, day: day)))
            at += 5 + length
        }
        return photos
    }

    private static func crc(_ data: Data) -> UInt32 {
        data.withUnsafeBytes { bytes in
            UInt32(crc32(0, bytes.bindMemory(to: UInt8.self).baseAddress, uInt(bytes.count)))
        }
    }

    // MARK: - Drawing

    /// The pixels as they are in the file: an image with a table of colors, without converting anything.
    private static func storedImage(_ header: PFR1Header, _ pixels: Data) -> CGImage? {
        let bits = header.version == 1 ? 8 : header.colorMode == 1 ? 4 : 1
        var table = [UInt8](repeating: 0, count: 3 << bits)
        func set(_ code: Int, _ color: Color) { table.replaceSubrange(code * 3..<code * 3 + 3, with: [color.0, color.1, color.2]) }
        if header.colorMode == 1 {
            inks.forEach { set(header.version == 1 ? $0.old : $0.code, $0.color) }
        } else {
            set((1 << bits) - 1, (255, 255, 255))
        }
        guard let rgb = CGColorSpace(name: CGColorSpace.sRGB),
            let space = CGColorSpace(indexedBaseSpace: rgb, last: (1 << bits) - 1, colorTable: table),
            let provider = CGDataProvider(data: pixels as CFData)
        else { return nil }
        let width = Int(header.width), height = Int(header.height)
        return CGImage(
            width: width, height: height, bitsPerComponent: bits, bitsPerPixel: bits, bytesPerRow: pixels.count / height,
            space: space, bitmapInfo: CGBitmapInfo(rawValue: CGImageAlphaInfo.none.rawValue), provider: provider,
            decode: nil, shouldInterpolate: true, intent: .defaultIntent)
    }

    private static func turned(_ image: CGImage, _ header: PFR1Header) -> CGImage? {
        let size = header.viewerSize
        guard let rgb = CGColorSpace(name: CGColorSpace.sRGB),
            let context = CGContext(
                data: nil, width: Int(size.width), height: Int(size.height), bitsPerComponent: 8, bytesPerRow: 0, space: rgb,
                bitmapInfo: CGImageAlphaInfo.noneSkipLast.rawValue)
        else { return nil }
        // Whole numbers, so that every pixel stays a pixel.
        let cos = [1.0, 0.0, -1.0, 0.0][Int(header.rotation)], sin = [0.0, 1.0, 0.0, -1.0][Int(header.rotation)]
        let width = CGFloat(image.width), height = CGFloat(image.height)
        context.interpolationQuality = .none
        context.concatenate(CGAffineTransform(a: cos, b: sin, c: -sin, d: cos, tx: size.width / 2, ty: size.height / 2))
        context.draw(image, in: CGRect(x: -width / 2, y: -height / 2, width: width, height: height))
        return context.makeImage()
    }
}

nonisolated extension Data {
    fileprivate func byte(at offset: Int) -> UInt8 { self[startIndex + offset] }

    fileprivate func part(_ offset: Int, _ length: Int) -> Data { self[startIndex + offset..<startIndex + offset + length] }

    fileprivate func readUInt16LE(at offset: Int) -> UInt16 {
        UInt16(byte(at: offset)) | UInt16(byte(at: offset + 1)) << 8
    }

    fileprivate func readUInt32LE(at offset: Int) -> UInt32 {
        UInt32(readUInt16LE(at: offset)) | UInt32(readUInt16LE(at: offset + 2)) << 16
    }
}
