// One overview picture of the PPM files of run.sh: swift sheet.swift <dir> <out.png> [columns] [scale] [prefix...]
import AppKit
let a = CommandLine.arguments
let dir = a[1], cols = a.count > 3 ? Int(a[3])! : 3, k = a.count > 4 ? Int(a[4])! : 2
let want = Array(a.dropFirst(5))
let files = try! FileManager.default.contentsOfDirectory(atPath: dir).filter { f in f.hasSuffix(".ppm") && (want.isEmpty || want.contains { f.hasPrefix($0) }) }.sorted()
let W = 320, H = 170, gap = 10, cap = 14
let rows = (files.count + cols - 1) / cols
let w = cols * (W * k + gap) + gap, h = rows * (H * k + gap + cap) + gap
let rep = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: w, pixelsHigh: h, bitsPerSample: 8, samplesPerPixel: 4, hasAlpha: true, isPlanar: false, colorSpaceName: .deviceRGB, bytesPerRow: w * 4, bitsPerPixel: 32)!
let d = rep.bitmapData!
for i in 0..<w * h { d[4*i] = 60; d[4*i+1] = 60; d[4*i+2] = 62; d[4*i+3] = 255 }
for (n, f) in files.enumerated() {
    let p = [UInt8](try! Data(contentsOf: URL(fileURLWithPath: dir + "/" + f))); let o = p.count - W * H * 3
    let x0 = gap + (n % cols) * (W * k + gap), y0 = gap + cap + (n / cols) * (H * k + gap + cap)
    for y in 0..<H * k { for x in 0..<W * k { let s = o + ((y / k) * W + x / k) * 3, t = ((y0 + y) * w + x0 + x) * 4; d[t] = p[s]; d[t+1] = p[s+1]; d[t+2] = p[s+2] } }
}
NSGraphicsContext.saveGraphicsState()
NSGraphicsContext.current = NSGraphicsContext(bitmapImageRep: rep)
for (n, f) in files.enumerated() {
    let x0 = gap + (n % cols) * (W * k + gap), y0 = gap + (n / cols) * (H * k + gap + cap)
    (f.replacingOccurrences(of: ".ppm", with: "") as NSString).draw(at: NSPoint(x: x0, y: h - y0 - cap), withAttributes: [.font: NSFont.systemFont(ofSize: 10), .foregroundColor: NSColor.white])
}
NSGraphicsContext.restoreGraphicsState()
try! rep.representation(using: .png, properties: [:])!.write(to: URL(fileURLWithPath: a[2]))
