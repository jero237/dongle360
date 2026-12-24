import GameController
import SwiftUI
import SystemExtensions

// macOS only installs a driver when an app asks for it. That is all this app does: turn
// the driver on or off and list connected controllers. It doesn't need to stay open.
@main
struct Dongle360App: App {
    var body: some Scene {
        Window("Dongle360", id: "main") { MainView() }
            .windowResizability(.contentSize)
    }
}

struct MainView: View {
    @StateObject private var driver = Driver()
    @State private var controllers: [String] = []

    var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            Text(driver.message).fixedSize(horizontal: false, vertical: true)
            ForEach(Array(controllers.enumerated()), id: \.offset) { _, name in
                Label(name, systemImage: "gamecontroller.fill")
            }
            HStack {
                Button("Turn On") { driver.turnOn() }.keyboardShortcut(.defaultAction)
                Button("Turn Off") { driver.turnOff() }
            }
        }
        .padding(20)
        .frame(width: 360, alignment: .leading)
        .onAppear(perform: refresh)
        .onReceive(NotificationCenter.default.publisher(for: .GCControllerDidConnect)) { _ in refresh() }
        .onReceive(NotificationCenter.default.publisher(for: .GCControllerDidDisconnect)) { _ in refresh() }
    }

    private func refresh() {
        controllers = GCController.controllers().map { $0.vendorName ?? "Controller" }
    }
}

@MainActor
final class Driver: NSObject, ObservableObject, OSSystemExtensionRequestDelegate {
    @Published var message = "Click Turn On to use Xbox 360 wireless controllers on this Mac."

    private let identifier = Bundle.main.bundleIdentifier! + ".driver"
    private var turningOn = true

    func turnOn() {
        turningOn = true
        submit(.activationRequest(forExtensionWithIdentifier: identifier, queue: .main))
    }

    func turnOff() {
        turningOn = false
        submit(.deactivationRequest(forExtensionWithIdentifier: identifier, queue: .main))
    }

    private func submit(_ request: OSSystemExtensionRequest) {
        message = "Working…"
        request.delegate = self
        OSSystemExtensionManager.shared.submitRequest(request)
    }

    nonisolated func request(_ request: OSSystemExtensionRequest,
                             actionForReplacingExtension existing: OSSystemExtensionProperties,
                             withExtension new: OSSystemExtensionProperties)
        -> OSSystemExtensionRequest.ReplacementAction { .replace }

    nonisolated func requestNeedsUserApproval(_ request: OSSystemExtensionRequest) {
        show("Allow Dongle360 in System Settings > General > Login Items & Extensions > Driver Extensions.")
    }

    nonisolated func request(_ request: OSSystemExtensionRequest,
                             didFinishWithResult result: OSSystemExtensionRequest.Result) {
        MainActor.assumeIsolated {
            if result == .willCompleteAfterReboot {
                message = "Restart your Mac to finish."
            } else {
                message = turningOn
                    ? "The driver is on. Unplug the dongle, plug it back in and turn on a controller. You can close this app."
                    : "The driver is off."
            }
        }
    }

    nonisolated func request(_ request: OSSystemExtensionRequest, didFailWithError error: Error) {
        show("That didn't work: \(error.localizedDescription)")
    }

    nonisolated private func show(_ text: String) {
        MainActor.assumeIsolated { message = text }
    }
}
