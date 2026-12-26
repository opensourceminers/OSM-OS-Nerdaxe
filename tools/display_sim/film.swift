// The pictures of "run.sh <dir> film" as an animated GIF: swift film.swift <dir> <out.gif>
import AppKit
import UniformTypeIdentifiers
let a = CommandLine.arguments, W = 320, H = 170, k = 2
let files = try! FileManager.default.contentsOfDirectory(atPath: a[1]).filter { $0.hasPrefix("f") && $0.hasSuffix(".ppm") }.sorted()
let out = CGImageDestinationCreateWithURL(URL(fileURLWithPath: a[2]) as CFURL, UTType.gif.identifier as CFString, files.count, nil)!
CGImageDestinationSetProperties(out, [kCGImagePropertyGIFDictionary: [kCGImagePropertyGIFLoopCount: 0]] as CFDictionary)
for f in files {
    let p = [UInt8](try! Data(contentsOf: URL(fileURLWithPath: a[1] + "/" + f))), o = p.count - W * H * 3
    var px = [UInt8](repeating: 255, count: W * k * H * k * 4)
    for y in 0..<H * k { for x in 0..<W * k { for c in 0..<3 { px[(y * W * k + x) * 4 + c] = p[o + ((y / k) * W + x / k) * 3 + c] } } }
    let img = CGImage(width: W * k, height: H * k, bitsPerComponent: 8, bitsPerPixel: 32, bytesPerRow: W * k * 4, space: CGColorSpace(name: CGColorSpace.sRGB)!, bitmapInfo: CGBitmapInfo(rawValue: CGImageAlphaInfo.noneSkipLast.rawValue), provider: CGDataProvider(data: Data(px) as CFData)!, decode: nil, shouldInterpolate: false, intent: .defaultIntent)!
    CGImageDestinationAddImage(out, img, [kCGImagePropertyGIFDictionary: [kCGImagePropertyGIFUnclampedDelayTime: 0.06, kCGImagePropertyGIFDelayTime: 0.06]] as CFDictionary)
}
print(CGImageDestinationFinalize(out), files.count)
