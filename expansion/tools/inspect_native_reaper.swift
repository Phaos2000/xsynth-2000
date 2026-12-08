// GPL-2.0-or-later. Inspect only the hosted REAPER process during first launch.
import AppKit
import ApplicationServices
import Vision

let pid = Int32(CommandLine.arguments[1])!
let approve = ProcessInfo.processInfo.environment["XSYNTH_REAPER_EVAL_ACCEPTED"] == "1"
let authorized = AXIsProcessTrusted()
print("AX trusted=\(authorized) screenRead=\(CGPreflightScreenCaptureAccess())")
let app = AXUIElementCreateApplication(pid)
func attribute(_ element: AXUIElement, _ name: String) -> CFTypeRef? {
    var result: CFTypeRef?
    return AXUIElementCopyAttributeValue(element, name as CFString, &result) == .success ? result : nil
}
var visited = 0
var accepted = false
func inspect(_ element: AXUIElement, _ depth: Int) {
    guard depth < 9, visited < 160 else { return }
    visited += 1
    let role = attribute(element, "AXRole") as? String ?? ""
    let title = attribute(element, "AXTitle") as? String ?? ""
    let detail = attribute(element, "AXDescription") as? String ?? ""
    print("AX \(role) \(title) \(detail)")
    if approve && !accepted && role == "AXButton" && [title, detail].contains(where: { $0.lowercased() == "still evaluating" }) {
        let result = AXUIElementPerformAction(element, kAXPressAction as CFString)
        print("evaluation button press result=\(result.rawValue)")
        accepted = result == .success
    }
    for child in attribute(element, "AXChildren") as? [AXUIElement] ?? [] { inspect(child, depth + 1) }
}
if authorized {
    for window in attribute(app, "AXWindows") as? [AXUIElement] ?? [] { inspect(window, 0) }
}
let windows = CGWindowListCopyWindowInfo([.optionOnScreenOnly, .excludeDesktopElements], kCGNullWindowID) as? [[String: Any]] ?? []
for window in windows {
    let owner = window[kCGWindowOwnerName as String] as? String ?? ""
    let pidHere = (window[kCGWindowOwnerPID as String] as? NSNumber)?.int32Value ?? 0
    let title = window[kCGWindowName as String] as? String ?? ""
    print("Window \(pidHere) \(owner): \(title)")
    // A sampled REAPER startup stack must identify its own optional ReWire
    // installer. Decline that request; this test only needs native VST3.
    if owner == "SecurityAgent" && CommandLine.arguments.contains("--decline-optional-rewire")
        && (windows.first?[kCGWindowOwnerPID as String] as? NSNumber)?.int32Value == pidHere {
        // SecurityAgent is a UI agent; the frontmost *application* may stay REAPER.
        // Confirm that its actual window is first in the onscreen window order.
        let agent = AXUIElementCreateApplication(pidHere)
        var canceled = false
        for sheet in attribute(agent, "AXWindows") as? [AXUIElement] ?? [] {
            if let button = attribute(sheet, "AXCancelButton"),
               CFGetTypeID(button) == AXUIElementGetTypeID() {
                let status = AXUIElementPerformAction(button as! AXUIElement, kAXPressAction as CFString)
                print("ReWire sheet Cancel action=\(status.rawValue)")
                if status == .success { canceled = true; break }
            }
        }
        if !canceled && CGPreflightPostEventAccess() {
            let key = CGKeyCode(53) // Escape only, to decline the optional installer.
            CGEvent(keyboardEventSource: nil, virtualKey: key, keyDown: true)?.post(tap: .cghidEventTap)
            CGEvent(keyboardEventSource: nil, virtualKey: key, keyDown: false)?.post(tap: .cghidEventTap)
            print("sent Cancel to frontmost optional ReWire sheet")
        }
    }
    guard pidHere == pid, !accepted, let number = window[kCGWindowNumber as String] as? NSNumber else { continue }
    // Some SWELL controls do not expose AX roles. Read window-local labels without retaining an image.
    let path = URL(fileURLWithPath: NSTemporaryDirectory()).appendingPathComponent("xs-reaper-\(number).png")
    defer { try? FileManager.default.removeItem(at: path) }
    let capture = Process()
    capture.executableURL = URL(fileURLWithPath: "/usr/sbin/screencapture")
    capture.arguments = ["-x", "-o", "-l", number.stringValue, path.path]
    try? capture.run()
    capture.waitUntilExit()
    guard capture.terminationStatus == 0 else { continue }
    let request = VNRecognizeTextRequest()
    request.recognitionLevel = .accurate
    try? VNImageRequestHandler(url: path).perform([request])
    let bounds = window[kCGWindowBounds as String] as? [String: NSNumber] ?? [:]
    for result in request.results ?? [] {
        guard let label = result.topCandidates(1).first else { continue }
        print("REAPER label \(label.string)")
        guard approve, !accepted, label.confidence > 0.75, label.string.lowercased() == "still evaluating",
              CGPreflightPostEventAccess(),
              let x = bounds["X"], let y = bounds["Y"], let w = bounds["Width"], let h = bounds["Height"] else { continue }
        let box = result.boundingBox
        let point = CGPoint(x: x.doubleValue + box.midX * w.doubleValue, y: y.doubleValue + (1-box.midY) * h.doubleValue)
        NSRunningApplication(processIdentifier: pid)?.activate(options: [])
        for event in [CGEventType.leftMouseDown, .leftMouseUp] {
            CGEvent(mouseEventSource: nil, mouseType: event, mouseCursorPosition: point, mouseButton: .left)?.postToPid(pid)
        }
        print("pressed recognized evaluation button")
        accepted = true
    }
}
