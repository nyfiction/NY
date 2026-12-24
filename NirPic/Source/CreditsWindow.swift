// NirPic's credits window (2026-12-24): opened by a click on the name at the top left of the main
// window, or NirPic › About NirPic. Name, version, who made it, what it is built with, the licence.
// Esc, the close button or a click anywhere else in the app closes it. Links open in the browser.

import AppKit
import SwiftUI

@MainActor
enum CreditsWindow {
    private static var panel: NSPanel?
    private static var monitor: Any?
    private static var closeObserver: NSObjectProtocol?

    static func open() {
        if let panel { panel.makeKeyAndOrderFront(nil); return }
        let host = NSHostingView(rootView: CreditsView())
        let p = NSPanel(contentRect: NSRect(origin: .zero, size: host.fittingSize),
                        styleMask: [.titled, .closable], backing: .buffered, defer: false)
        p.title = "About NirPic"
        p.contentView = host
        p.isReleasedWhenClosed = false
        p.hidesOnDeactivate = false          // stays while a link is open in the browser
        if let main = NSApp.windows.first(where: { $0.frameAutosaveName == WindowFrameKeeper.name }), main.isVisible {
            p.setFrameOrigin(NSPoint(x: main.frame.midX - p.frame.width / 2, y: main.frame.midY - p.frame.height / 2))
        } else {
            p.center()
        }
        panel = p
        closeObserver = NotificationCenter.default.addObserver(forName: NSWindow.willCloseNotification,
                                                               object: p, queue: .main) { _ in
            MainActor.assumeIsolated { closed() }
        }
        // Esc, or a click in another of the app's windows (that click only closes the credits).
        monitor = NSEvent.addLocalMonitorForEvents(matching: [.keyDown, .leftMouseDown, .rightMouseDown]) { event in
            guard let panel else { return event }
            if event.type == .keyDown {
                guard event.keyCode == 53, event.window === panel else { return event }
            } else {
                guard let w = event.window, w !== panel else { return event }
            }
            panel.close()
            return nil
        }
        p.makeKeyAndOrderFront(nil)
        p.makeFirstResponder(nil)
    }

    private static func closed() {
        if let monitor { NSEvent.removeMonitor(monitor) }
        if let closeObserver { NotificationCenter.default.removeObserver(closeObserver) }
        monitor = nil; closeObserver = nil; panel = nil
        NSApp.windows.first { $0.frameAutosaveName == WindowFrameKeeper.name }?.makeKey()
    }
}

struct CreditsView: View {
    private static let version = Bundle.main.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String ?? ""

    private func open(_ address: String) {
        if let url = URL(string: address) { NSWorkspace.shared.open(url) }
    }

    var body: some View {
        VStack(spacing: 12) {
            Image(nsImage: NSApp.applicationIconImage).resizable().frame(width: 72, height: 72)
            VStack(spacing: 3) {
                Text("NirPic").font(.title.bold())
                Text("Version \(Self.version)").foregroundStyle(.secondary).textSelection(.enabled)
            }
            HStack(spacing: 4) {
                Text("Created by")
                Button { open("https://niryaniv.com/") } label: {
                    Text("Nir Yaniv").underline().foregroundColor(Color(nsColor: .linkColor))
                }
                .buttonStyle(.plain).overlay(HandCursor()).help("niryaniv.com")
            }
            Text("Built with Swift and Apple's own frameworks (SwiftUI, AppKit, ImageIO, Core Graphics). It uses no other libraries.")
                .font(.callout).multilineTextAlignment(.center).fixedSize(horizontal: false, vertical: true)
            ScrollView {
                Text(Self.licence).font(.system(size: 11)).textSelection(.enabled)
                    .frame(maxWidth: .infinity, alignment: .leading).padding(10)
            }
            .frame(height: 170)
            .background(Color(nsColor: .textBackgroundColor))
            .overlay(Rectangle().strokeBorder(Color(nsColor: .separatorColor)))
            HStack(spacing: 5) {
                Text("For more of Nir's apps and plugins, click")
                Button("here") { open("https://niryaniv.com/apps/") }
                    .controlSize(.small).overlay(HandCursor()).help("niryaniv.com/apps")
            }
        }
        .padding(20)
        .frame(width: 440)
    }

    /// The same text as LICENSE at the top of the repository.
    static let licence = """
    MIT License

    Copyright (c) 2026 Nir Yaniv

    Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:

    The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.

    THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
    """
}

/// The hand cursor over a link or button; clicks go through to what is under it.
struct HandCursor: NSViewRepresentable {
    final class CursorView: NSView {
        override func resetCursorRects() { addCursorRect(bounds, cursor: .pointingHand) }
        override func hitTest(_ point: NSPoint) -> NSView? { nil }
    }
    func makeNSView(context: Context) -> CursorView { CursorView() }
    func updateNSView(_ view: CursorView, context: Context) {}
}

/// The main window's title as a button that opens the credits: same place, same look.
struct TitleCreditsButton: NSViewRepresentable {
    final class Probe: NSView {
        override func viewDidMoveToWindow() {
            super.viewDidMoveToWindow()
            guard let window, !window.titlebarAccessoryViewControllers.contains(where: { $0 is NameAccessory }) else { return }
            window.titleVisibility = .hidden         // the window keeps its title for the Window menu
            window.addTitlebarAccessoryViewController(NameAccessory())
        }
    }
    final class NameAccessory: NSTitlebarAccessoryViewController {
        init() {
            super.init(nibName: nil, bundle: nil)
            layoutAttribute = .leading
            let host = NSHostingView(rootView: Name())
            host.frame.size = host.fittingSize
            view = host
        }
        required init?(coder: NSCoder) { fatalError("not used") }
    }
    struct Name: View {
        var body: some View {
            Button { CreditsWindow.open() } label: {
                Text("NirPic").font(.system(size: 13, weight: .bold)).padding(.horizontal, 6)
                    .frame(maxHeight: .infinity).contentShape(Rectangle())
            }
            .buttonStyle(.plain).overlay(HandCursor())
            .help("About NirPic").accessibilityLabel("About NirPic")
        }
    }
    func makeNSView(context: Context) -> Probe { Probe() }
    func updateNSView(_ view: Probe, context: Context) {}
}
